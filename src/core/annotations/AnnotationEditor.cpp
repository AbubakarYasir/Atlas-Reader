#include "core/annotations/AnnotationEditor.h"

#include "core/EditStamp.h"
#include "core/bookmarks/Utf8.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <unordered_set>

namespace atlas::annotations {
namespace {

bool finite(Point p) { return std::isfinite(p.x) && std::isfinite(p.y); }
bool finite(const Rect& r) { return std::isfinite(r.left) && std::isfinite(r.top) && std::isfinite(r.right) && std::isfinite(r.bottom); }

// Strokes may run a little past the edge (a pen lifted off the page).
constexpr double kMargin = 0.05;
bool onPage(Point p) { return p.x >= -kMargin && p.x <= 1 + kMargin && p.y >= -kMargin && p.y <= 1 + kMargin; }

bool validColor(float value) { return std::isfinite(value) && value >= 0.0f && value <= 1.0f; }

EditResult refuse(std::string reason) { return {false, std::move(reason), {}, {}}; }

} // namespace

std::string validate(const Annotation& annotation) {
    if (annotation.id.empty()) return "missingId";
    if (!bookmarks::isValidUtf8(annotation.contents) || !bookmarks::isValidUtf8(annotation.author)) return "invalidText";
    if (annotation.contents.size() > AnnotationEditor::maxContentsBytes) return "tooLong";
    if (!annotation.replyTo.empty() && (annotation.kind != Kind::note || annotation.replyTo == annotation.id)) return "invalidReply";
    if (!validColor(annotation.opacity) || !std::isfinite(annotation.width) || annotation.width < 0.0f
        || annotation.width > 144.0f || !std::isfinite(annotation.fontSize) || annotation.fontSize < 1.0f
        || annotation.fontSize > 1000.0f) {
        return "invalidStyle";
    }
    if ((annotation.fill != 0 && (!canFill(annotation.kind) || (annotation.fill & 0xFFu) != 0xFFu))
        || (!annotation.dash.empty() && (!canDash(annotation.kind) || !validDash(annotation.dash)))) {
        return "invalidStyle";
    }
    std::size_t points = 0;
    for (const Stroke& stroke : annotation.strokes) {
        if (stroke.points.empty()) return "empty";
        points += stroke.points.size();
        if (points > maxPointsPerAnnotation) return "tooLarge";
    }
    if (annotation.quads.size() > (maxPointsPerAnnotation - points) / 4) return "tooLarge";
    for (const Stroke& stroke : annotation.strokes) {
        if (!stroke.pressure.empty() && stroke.pressure.size() != stroke.points.size()) return "invalidGeometry";
        for (const float pressure : stroke.pressure) {
            if (!validColor(pressure)) return "invalidGeometry";
        }
        for (const Point& p : stroke.points) {
            if (!finite(p) || !onPage(p)) return "invalidGeometry";
        }
    }
    for (const Quad& quad : annotation.quads) {
        for (const Point& corner : {quad.topLeft, quad.topRight, quad.bottomRight, quad.bottomLeft}) {
            if (!finite(corner) || !onPage(corner)) return "invalidGeometry";
        }
    }
    if (!finite(annotation.rect) || !finite(annotation.from) || !finite(annotation.to)) return "invalidGeometry";
    switch (annotation.kind) {
    case Kind::ink:
        if (annotation.strokes.empty()) return "empty";
        break;
    case Kind::highlight:
    case Kind::underline:
    case Kind::strikeout:
    case Kind::squiggly:
        if (annotation.quads.empty()) return "empty";
        break;
    case Kind::line:
    case Kind::arrow:
        if (!onPage(annotation.from) || !onPage(annotation.to)) return "invalidGeometry";
        break;
    case Kind::note:
    case Kind::freeText:
    case Kind::rectangle:
    case Kind::ellipse:
    case Kind::other:
        if (annotation.rect.empty()) return "empty";
        if (!onPage({annotation.rect.left, annotation.rect.top}) || !onPage({annotation.rect.right, annotation.rect.bottom})) {
            return "invalidGeometry";
        }
        break;
    }
    return {};
}

LoadResult AnnotationEditor::load(StoredAnnotations stored) {
    LoadResult result;
    const auto reject = [&result](std::size_t index, bool inPdfVersions, const std::string& id, std::string reason) {
        result.rejected.push_back({index, inPdfVersions, id, std::move(reason)});
    };
    std::unordered_map<std::string, const Annotation*> byId;
    std::set<Key> places;
    for (std::size_t i = 0; i < stored.annotations.size(); ++i) {
        Annotation& a = stored.annotations[i];
        a.editable = a.editable && a.kind != Kind::other;
        const bool local = a.state == StorageState::localOnly || a.state == StorageState::pendingEmbed;
        if (std::string reason = validate(a); !reason.empty()) {
            reject(i, false, a.id, std::move(reason));
        } else if (!byId.emplace(a.id, &a).second) {
            reject(i, false, a.id, "duplicateId");
        } else if (a.order < 0 || a.order >= maxOrder) {
            reject(i, false, a.id, "invalidOrder");
        } else if (!places.emplace(a.page, a.order).second) {
            reject(i, false, a.id, "duplicateOrder");
        } else if (local == isFromPdf(a)) {
            reject(i, false, a.id, local ? "unexpectedSource" : "missingSource");
        }
    }
    std::unordered_map<std::string, Annotation> pdfVersions;
    for (std::size_t i = 0; i < stored.pdfVersions.size(); ++i) {
        Annotation& a = stored.pdfVersions[i];
        a.editable = a.editable && a.kind != Kind::other;
        const auto owner = byId.find(a.id);
        if (std::string reason = validate(a); !reason.empty()) {
            reject(i, true, a.id, std::move(reason));
        } else if (owner == byId.end()) {
            reject(i, true, a.id, "notFound");
        } else if (!isFromPdf(a) || !isFromPdf(*owner->second)) {
            reject(i, true, a.id, "missingSource");
        } else if (owner->second->state == StorageState::embedded && !matchesPdf(*owner->second, a)) {
            reject(i, true, a.id, "falseEmbedded");
        } else if (!pdfVersions.emplace(a.id, a).second) {
            reject(i, true, a.id, "duplicateId");
        }
    }
    if (!result.rejected.empty()) return result;

    items_.clear();
    keys_.clear();
    nextOrder_ = 0;
    for (Annotation& a : stored.annotations) {
        nextOrder_ = std::max(nextOrder_, a.order + 1);
        put(std::move(a));
    }
    pdfVersions_ = std::move(pdfVersions);
    sourceRevision_ = std::move(stored.sourceRevision);
    revision_ = stored.revision;
    undo_.clear();
    redo_.clear();
    gesture_.reset();
    confirmed_ = sequence_; // a late answer for an earlier write no longer counts
    unstored_.clear();
    tombstones_.clear();
    result.ok = true;
    return result;
}

const Annotation* AnnotationEditor::find(std::string_view id) const {
    const auto found = keys_.find(std::string{id});
    return found == keys_.end() ? nullptr : &items_.at(found->second);
}

const Annotation* AnnotationEditor::pdfVersion(std::string_view id) const {
    const auto found = pdfVersions_.find(std::string{id});
    return found == pdfVersions_.end() ? nullptr : &found->second;
}

std::vector<const Annotation*> AnnotationEditor::all(bool includeDeleted) const {
    std::vector<const Annotation*> out;
    for (const auto& [key, a] : items_) {
        if (includeDeleted || a.state != StorageState::locallyHidden) out.push_back(&a);
    }
    return out;
}

std::vector<const Annotation*> AnnotationEditor::onPage(std::uint32_t page) const {
    std::vector<const Annotation*> out;
    for (auto it = items_.lower_bound({page, 0}); it != items_.end() && it->first.first == page; ++it) {
        if (it->second.state != StorageState::locallyHidden) out.push_back(&it->second);
    }
    return out;
}

std::vector<const Annotation*> AnnotationEditor::onPageWithDeleted(std::uint32_t page) const {
    std::vector<const Annotation*> out;
    for (auto it = items_.lower_bound({page, 0}); it != items_.end() && it->first.first == page; ++it) out.push_back(&it->second);
    return out;
}

const Annotation* AnnotationEditor::at(std::uint32_t page, Point point, PageSize size, double slop) const {
    const std::vector<const Annotation*> shown = onPage(page);
    const auto hit = std::find_if(shown.rbegin(), shown.rend(), [&](const Annotation* a) { // topmost first
        return !a->hidden && a->replyTo.empty() && hits(*a, point, size, slop);
    });
    return hit == shown.rend() ? nullptr : *hit;
}

std::vector<const Annotation*> AnnotationEditor::repliesTo(std::string_view id) const {
    std::vector<const Annotation*> out;
    std::unordered_set<std::string_view> thread{id};
    for (bool more = true; more;) { // a reply can stand before what it answers
        more = false;
        for (const auto& [key, a] : items_) {
            if (a.replyTo.empty() || a.state == StorageState::locallyHidden || !thread.contains(a.replyTo)) continue;
            if (!thread.insert(a.id).second) continue;
            out.push_back(&a);
            more = true;
        }
    }
    return out;
}

std::string AnnotationEditor::refusalFor(const Annotation& annotation, bool editing) const {
    if (annotation.state == StorageState::locallyHidden) return "deleted";
    if (!editing) return {};
    if (annotation.state == StorageState::conflict) return "resolveFirst";
    if (!annotation.editable || annotation.kind == Kind::other) return "readOnly";
    return {};
}

std::string AnnotationEditor::select(std::span<const std::string> ids, bool editing,
                                     std::vector<const Annotation*>& found) const {
    if (gesture_) return "busy";
    if (ids.empty()) return "nothingSelected";
    std::unordered_set<std::string_view> seen;
    for (const std::string& id : ids) {
        if (!seen.insert(id).second) continue;
        const Annotation* a = find(id);
        if (!a) return "notFound";
        if (std::string reason = refusalFor(*a, editing); !reason.empty()) return reason;
        found.push_back(a);
    }
    return {};
}

bool AnnotationEditor::isUsedId(const std::string& id) const { return keys_.contains(id) || tombstones_.contains(id); }

void AnnotationEditor::put(Annotation annotation) {
    const Key key{annotation.page, annotation.order};
    keys_.insert_or_assign(annotation.id, key);
    items_.insert_or_assign(key, std::move(annotation));
}

void AnnotationEditor::drop(const std::string& id) {
    const auto found = keys_.find(id);
    if (found == keys_.end()) return;
    items_.erase(found->second);
    keys_.erase(found);
}

void AnnotationEditor::change(const Annotation& current, Annotation changed) {
    if (current.state == StorageState::embedded) {
        pdfVersions_.insert_or_assign(current.id, current);
        if (changed.state == StorageState::embedded) changed.state = StorageState::localOverride;
    }
    changed.modified = now();
    if (changed.state == StorageState::localOverride) {
        const auto pdfVersion = pdfVersions_.find(changed.id);
        if (pdfVersion != pdfVersions_.end() && matchesPdf(changed, pdfVersion->second)) {
            changed.state = StorageState::embedded;
            changed.modified = pdfVersion->second.modified;
        }
    }
    put(std::move(changed));
}

void AnnotationEditor::takeOut(const Annotation& annotation) {
    if (isFromPdf(annotation)) {
        Annotation deleted = annotation;
        deleted.state = StorageState::locallyHidden;
        change(annotation, std::move(deleted));
    } else {
        drop(std::string{annotation.id});
    }
}

void AnnotationEditor::edit(Entry& entry, const Annotation& current, Annotation changed) {
    if (changed == current) return;
    entry.items.emplace_back(current.id, Snapshot{current, std::nullopt});
    change(current, std::move(changed));
}

EditResult AnnotationEditor::commit(Entry entry) {
    if (entry.items.empty()) return refuse("noChange");
    EditResult result;
    result.ok = true;
    for (auto& [id, snapshot] : entry.items) {
        if (const Annotation* current = find(id)) snapshot.after = *current;
        result.ids.push_back(id);
    }
    result.change = record(result.ids);
    entry.stamp = nextEditStamp();
    undo_.push_back(std::move(entry));
    if (undo_.size() > maxHistory) undo_.erase(undo_.begin());
    redo_.clear();
    return result;
}

EditResult AnnotationEditor::apply(const Entry& entry, bool forward) {
    EditResult result;
    result.ok = true;
    for (const auto& [id, snapshot] : entry.items) {
        const std::optional<Annotation>& target = forward ? snapshot.after : snapshot.before;
        if (target) {
            put(*target);
        } else {
            drop(id);
        }
        result.ids.push_back(id);
    }
    result.change = record(result.ids);
    return result;
}

AnnotationChange AnnotationEditor::record(const std::vector<std::string>& ids) {
    ++sequence_;
    for (const std::string& id : ids) {
        unstored_[id] = sequence_;
        if (!keys_.contains(id)) tombstones_.insert(id);
    }
    return describe(ids);
}

AnnotationChange AnnotationEditor::describe(const std::vector<std::string>& ids) const {
    AnnotationChange change;
    change.sequence = sequence_;
    for (const std::string& id : ids) {
        const Annotation* a = find(id);
        if (gesture_) { // an eraser preview is not a change yet
            if (const auto before = gesture_->before.find(id); before != gesture_->before.end()) a = &before->second;
        }
        if (!a) {
            change.removals.push_back(id);
            continue;
        }
        change.upserts.push_back(*a);
        if (tombstones_.contains(id)) change.restores.push_back(id);
    }
    return change;
}

bool AnnotationEditor::confirm(std::uint64_t sequence, std::int64_t newRevision) {
    if (sequence <= confirmed_ || sequence > sequence_ || newRevision <= revision_) return false;
    confirmed_ = sequence;
    revision_ = newRevision;
    std::erase_if(unstored_, [&](const auto& item) {
        if (item.second > sequence) return false;
        // Stored as it is now: back for good if it is here.
        const bool here = keys_.contains(item.first) || (gesture_ && gesture_->before.contains(item.first));
        if (here) tombstones_.erase(item.first);
        return true;
    });
    return true;
}

AnnotationChange AnnotationEditor::unstored() const {
    if (unstored_.empty()) return {};
    std::vector<std::string> ids;
    ids.reserve(unstored_.size());
    for (const auto& [id, sequence] : unstored_) ids.push_back(id);
    std::sort(ids.begin(), ids.end());
    return describe(ids);
}

SaveSnapshot AnnotationEditor::saveSnapshot() const {
    SaveSnapshot snapshot;
    snapshot.documentId = documentId_;
    snapshot.revision = revision_;
    snapshot.sourceRevision = sourceRevision_;
    if (gesture_) {
        snapshot.refusal = "busy";
    } else if (hasUnstored()) {
        snapshot.refusal = "notStored";
    } else if (std::any_of(items_.begin(), items_.end(),
                           [](const auto& item) { return item.second.state == StorageState::conflict; })) {
        snapshot.refusal = "resolveFirst";
    }
    if (!snapshot.refusal.empty()) return snapshot;
    for (const auto& [key, a] : items_) {
        switch (a.state) {
        case StorageState::localOnly:
        case StorageState::pendingEmbed: snapshot.creations.push_back(a); break;
        case StorageState::localOverride: snapshot.overrides.push_back(a); break;
        case StorageState::locallyHidden: snapshot.deletions.push_back(a); break;
        case StorageState::embedded:
        case StorageState::conflict: break;
        }
    }
    for (const Annotation& reply : snapshot.creations) {
        const Annotation* parent = reply.replyTo.empty() ? nullptr : find(reply.replyTo);
        if (parent != nullptr && parent->state == StorageState::embedded) snapshot.answered.push_back(*parent);
    }
    return snapshot;
}

EditResult AnnotationEditor::add(Annotation annotation) {
    if (gesture_) return refuse("busy");
    if (std::string reason = validate(annotation); !reason.empty()) return refuse(std::move(reason));
    if (annotation.kind == Kind::other) return refuse("readOnly");
    if (isUsedId(annotation.id)) return refuse("duplicateId");
    if (annotation.state != StorageState::pendingEmbed) annotation.state = StorageState::localOnly;
    annotation.pdfRef.clear();
    annotation.pdfIndex.reset();
    annotation.editable = true;
    annotation.order = nextOrder_++;
    const std::string stamp = now();
    if (annotation.created.empty()) annotation.created = stamp;
    annotation.modified = stamp;
    Entry entry{EditKind::add, {}};
    entry.items.emplace_back(annotation.id, Snapshot{});
    put(std::move(annotation));
    return commit(std::move(entry));
}

EditResult AnnotationEditor::addStroke(std::string_view id, Stroke stroke) {
    const std::string ids[] = {std::string{id}};
    std::vector<const Annotation*> selected;
    if (std::string reason = select(ids, true, selected); !reason.empty()) return refuse(std::move(reason));
    if (selected.front()->kind != Kind::ink) return refuse("readOnly");
    Annotation changed = *selected.front();
    changed.strokes.push_back(std::move(stroke));
    if (std::string reason = validate(changed); !reason.empty()) return refuse(std::move(reason));
    Entry entry{EditKind::add, {}};
    edit(entry, *selected.front(), std::move(changed));
    return commit(std::move(entry));
}

EditResult AnnotationEditor::insertNew(EditKind kind, std::vector<Annotation> annotations, double dx, double dy) {
    if (!std::isfinite(dx) || !std::isfinite(dy)) return refuse("invalidGeometry");
    std::unordered_set<std::string_view> fresh;
    Rect together{};
    for (const Annotation& a : annotations) {
        if (std::string reason = validate(a); !reason.empty()) return refuse(std::move(reason));
        if (a.kind == Kind::other) return refuse("readOnly");
        if (isUsedId(a.id) || !fresh.insert(a.id).second) return refuse("duplicateId");
        together = unite(together, bounds(a));
    }
    const Point move = limitMove(together, dx, dy);
    const std::string stamp = now();
    Entry entry{kind, {}};
    for (Annotation& a : annotations) {
        a.state = StorageState::localOnly;
        a.pdfRef.clear();
        a.pdfIndex.reset();
        a.pdfName.clear(); // a name belongs to one annotation in the PDF
        a.replyTo.clear();
        a.hiddenInPdf = false;
        a.notDrawn = false;
        a.editable = true;
        a.hidden = false;
        a.order = nextOrder_++;
        a.created = stamp;
        a.modified = stamp;
        static_cast<void>(annotations::translate(a, move.x, move.y));
        entry.items.emplace_back(a.id, Snapshot{});
        put(std::move(a));
    }
    return commit(std::move(entry));
}

EditResult AnnotationEditor::paste(std::vector<Annotation> annotations, double dx, double dy) {
    if (gesture_) return refuse("busy");
    if (annotations.empty()) return refuse("nothingSelected");
    return insertNew(EditKind::paste, std::move(annotations), dx, dy);
}

EditResult AnnotationEditor::duplicate(std::span<const std::string> ids, std::span<const std::string> newIds, double dx,
                                       double dy) {
    std::vector<const Annotation*> selected;
    if (std::string reason = select(ids, true, selected); !reason.empty()) return refuse(std::move(reason));
    if (ids.size() != newIds.size()) return refuse("missingId");
    if (selected.size() != ids.size()) return refuse("duplicateId");
    std::vector<Annotation> copies;
    copies.reserve(selected.size());
    for (std::size_t i = 0; i < selected.size(); ++i) {
        copies.push_back(*selected[i]);
        copies.back().id = newIds[i];
    }
    // The copies lie over each other the way the originals do.
    std::sort(copies.begin(), copies.end(), [](const Annotation& a, const Annotation& b) {
        return Key{a.page, a.order} < Key{b.page, b.order};
    });
    return insertNew(EditKind::duplicate, std::move(copies), dx, dy);
}

EditResult AnnotationEditor::remove(std::span<const std::string> ids) {
    std::vector<const Annotation*> selected;
    if (std::string reason = select(ids, false, selected); !reason.empty()) return refuse(std::move(reason));
    for (std::size_t i = 0; i < selected.size(); ++i) { // grows by the replies
        for (const Annotation* reply : repliesTo(selected[i]->id)) {
            if (std::find(selected.begin(), selected.end(), reply) == selected.end()) selected.push_back(reply);
        }
    }
    for (const Annotation* a : selected) {
        if (a->state == StorageState::conflict) return refuse("resolveFirst");
    }
    Entry entry{EditKind::remove, {}};
    for (const Annotation* a : selected) {
        entry.items.emplace_back(a->id, Snapshot{*a, std::nullopt});
        takeOut(*a);
    }
    return commit(std::move(entry));
}

EditResult AnnotationEditor::restore(std::span<const std::string> ids) {
    if (gesture_) return refuse("busy");
    if (ids.empty()) return refuse("nothingSelected");
    for (const std::string& id : ids) {
        const Annotation* a = find(id);
        if (!a) return refuse("notFound");
        if (a->state != StorageState::locallyHidden) return refuse("notDeleted");
    }
    Entry entry{EditKind::restore, {}};
    for (const std::string& id : ids) {
        const Annotation& a = *find(id);
        if (a.state != StorageState::locallyHidden) continue; // listed twice
        Annotation back = a;
        back.state = StorageState::localOverride; // Embedded again if it equals the PDF's version
        edit(entry, a, std::move(back));
    }
    return commit(std::move(entry));
}

EditResult AnnotationEditor::translate(std::span<const std::string> ids, double dx, double dy) {
    if (!std::isfinite(dx) || !std::isfinite(dy)) return refuse("invalidGeometry");
    std::vector<const Annotation*> selected;
    if (std::string reason = select(ids, true, selected); !reason.empty()) return refuse(std::move(reason));
    // One move for the whole selection, limited so all of it stays on the page.
    Rect together{};
    for (const Annotation* a : selected) together = unite(together, bounds(*a));
    const Point move = limitMove(together, dx, dy);
    Entry entry{EditKind::move, {}};
    for (const Annotation* a : selected) {
        Annotation moved = *a;
        // translate() clamps per annotation; the shared clamp above makes that a no-op.
        static_cast<void>(annotations::translate(moved, move.x, move.y));
        edit(entry, *a, std::move(moved));
    }
    return commit(std::move(entry));
}

EditResult AnnotationEditor::scale(std::span<const std::string> ids, const Rect& from, const Rect& to) {
    if (!finite(from) || !finite(to) || from.width() < 0 || from.height() < 0 || to.width() < 0 || to.height() < 0) {
        return refuse("invalidGeometry");
    }
    std::vector<const Annotation*> selected;
    if (std::string reason = select(ids, true, selected); !reason.empty()) return refuse(std::move(reason));
    if (from.width() == 0 && from.height() == 0) return refuse("noChange"); // a dot has no size to change
    // The new box ends at the page's edge, or where the old one already was past it.
    const double left = std::min(0.0, from.left);
    const double top = std::min(0.0, from.top);
    const double right = std::max(1.0, from.right);
    const double bottom = std::max(1.0, from.bottom);
    const Rect box{std::clamp(to.left, left, right), std::clamp(to.top, top, bottom), std::clamp(to.right, left, right),
                   std::clamp(to.bottom, top, bottom)};
    // A flat line keeps its flat side; any other side must keep some length.
    if ((from.width() > 0 && !(box.width() > 0)) || (from.height() > 0 && !(box.height() > 0))) {
        return refuse("invalidGeometry");
    }
    std::vector<Annotation> resized;
    resized.reserve(selected.size());
    for (const Annotation* a : selected) {
        resized.push_back(*a);
        annotations::scale(resized.back(), from, box);
        if (std::string reason = validate(resized.back()); !reason.empty()) return refuse(std::move(reason));
    }
    Entry entry{EditKind::resize, {}};
    for (std::size_t i = 0; i < selected.size(); ++i) edit(entry, *selected[i], std::move(resized[i]));
    return commit(std::move(entry));
}

EditResult AnnotationEditor::setStyle(std::span<const std::string> ids, const Style& style) {
    if ((style.opacity && !validColor(*style.opacity))
        || (style.width && (!std::isfinite(*style.width) || *style.width < 0.0f || *style.width > 144.0f))
        || (style.fill && *style.fill != 0 && (*style.fill & 0xFFu) != 0xFFu) || (style.dash && !validDash(*style.dash))) {
        return refuse("invalidStyle");
    }
    std::vector<const Annotation*> selected;
    if (std::string reason = select(ids, true, selected); !reason.empty()) return refuse(std::move(reason));
    Entry entry{EditKind::style, {}};
    for (const Annotation* a : selected) {
        Annotation changed = *a;
        if (style.color) changed.color = *style.color;
        if (style.opacity) changed.opacity = *style.opacity;
        // The typewriter's words have no line, and a box keeps its own.
        if (style.width && (a->kind != Kind::freeText || (isTextBox(*a) && *style.width > 0.0f))) changed.width = *style.width;
        if (style.fill && canFill(a->kind)) changed.fill = *style.fill;
        if (style.dash && canDash(a->kind)) changed.dash = *style.dash;
        edit(entry, *a, std::move(changed));
    }
    return commit(std::move(entry));
}

EditResult AnnotationEditor::setContents(std::string_view id, std::string contents) {
    const std::string ids[] = {std::string{id}};
    std::vector<const Annotation*> selected;
    if (std::string reason = select(ids, true, selected); !reason.empty()) return refuse(std::move(reason));
    if (!bookmarks::isValidUtf8(contents)) return refuse("invalidText");
    if (contents.size() > maxContentsBytes) return refuse("tooLong");
    Entry entry{EditKind::contents, {}};
    Annotation changed = *selected.front();
    changed.contents = std::move(contents);
    edit(entry, *selected.front(), std::move(changed));
    return commit(std::move(entry));
}

EditResult AnnotationEditor::setText(std::string_view id, std::string contents, const Rect& box, float fontSize) {
    const std::string ids[] = {std::string{id}};
    std::vector<const Annotation*> selected;
    if (std::string reason = select(ids, true, selected); !reason.empty()) return refuse(std::move(reason));
    if (selected.front()->kind != Kind::freeText) return refuse("notText");
    Annotation changed = *selected.front();
    changed.contents = std::move(contents);
    changed.rect = box;
    changed.fontSize = fontSize;
    if (std::string reason = validate(changed); !reason.empty()) return refuse(std::move(reason));
    Entry entry{EditKind::contents, {}};
    edit(entry, *selected.front(), std::move(changed));
    return commit(std::move(entry));
}

EditResult AnnotationEditor::setHidden(std::span<const std::string> ids, bool hidden) {
    std::vector<const Annotation*> selected;
    if (std::string reason = select(ids, false, selected); !reason.empty()) return refuse(std::move(reason));
    Entry entry{hidden ? EditKind::hide : EditKind::show, {}};
    for (const Annotation* a : selected) {
        if (a->hidden == hidden) continue;
        entry.items.emplace_back(a->id, Snapshot{*a, std::nullopt});
        Annotation changed = *a;
        changed.hidden = hidden;
        put(std::move(changed)); // a view setting: not an edit, and the storage state does not change
    }
    return commit(std::move(entry));
}

EditResult AnnotationEditor::erase(std::uint32_t page, std::span<const Point> path, double radius, PageSize size,
                                   bool partial) {
    if (EditResult begun = beginErase(page, radius, size, partial); !begun.ok) return begun;
    if (EditResult swept = extendErase(path); !swept.ok) {
        cancelErase();
        return swept;
    }
    return commitErase();
}

EditResult AnnotationEditor::beginErase(std::uint32_t page, double radius, PageSize size, bool partial) {
    if (gesture_) return refuse("busy");
    if (!isUsable(size) || !std::isfinite(radius) || !(radius > 0)) return refuse("invalidGeometry");
    gesture_ = Gesture{page, radius, size, partial, std::nullopt, {}};
    return {true, {}, {}, {}};
}

EditResult AnnotationEditor::extendErase(std::span<const Point> path) {
    if (!gesture_) return refuse("notErasing");
    if (path.empty()) return refuse("noChange");
    if (!std::all_of(path.begin(), path.end(), [](Point p) { return finite(p); })) return refuse("invalidGeometry");
    std::vector<Point> sweep;
    if (gesture_->last) sweep.push_back(*gesture_->last);
    sweep.insert(sweep.end(), path.begin(), path.end());

    // Work everything out first, so a refusal leaves the preview as it was.
    std::vector<std::pair<const Annotation*, std::vector<Stroke>>> touched;
    for (const Annotation* a : onPage(gesture_->page)) {
        if (a->kind != Kind::ink || a->hidden || !refusalFor(*a, true).empty()) continue;
        if (!touchedBy(a->strokes, a->width, sweep, gesture_->radius, gesture_->size)) continue;
        std::vector<Stroke> kept;
        if (gesture_->partial) {
            auto pieces = eraseAlong(a->strokes, a->width, sweep, gesture_->radius, gesture_->size);
            if (!pieces) return refuse("tooLarge");
            if (*pieces == a->strokes) continue;
            kept = std::move(*pieces);
        }
        touched.emplace_back(a, std::move(kept));
    }
    gesture_->last = path.back();
    if (touched.empty()) return refuse("noChange");

    EditResult result;
    result.ok = true;
    for (auto& [a, kept] : touched) {
        result.ids.push_back(a->id);
        gesture_->before.try_emplace(a->id, *a);
        if (kept.empty()) {
            takeOut(*a);
        } else {
            Annotation cut = *a;
            cut.strokes = std::move(kept);
            change(*a, std::move(cut));
        }
    }
    return result;
}

EditResult AnnotationEditor::commitErase() {
    if (!gesture_) return refuse("notErasing");
    Entry entry{EditKind::erase, {}};
    for (auto& [id, before] : gesture_->before) entry.items.emplace_back(id, Snapshot{std::move(before), std::nullopt});
    gesture_.reset();
    return commit(std::move(entry));
}

void AnnotationEditor::cancelErase() {
    if (!gesture_) return;
    for (auto& [id, before] : gesture_->before) put(std::move(before));
    gesture_.reset();
}

std::optional<EditKind> AnnotationEditor::undoKind() const {
    if (undo_.empty()) return std::nullopt;
    return undo_.back().kind;
}

std::optional<EditKind> AnnotationEditor::redoKind() const {
    if (redo_.empty()) return std::nullopt;
    return redo_.back().kind;
}

EditResult AnnotationEditor::undo() {
    if (gesture_) return refuse("busy");
    if (undo_.empty()) return refuse("nothingToUndo");
    Entry entry = std::move(undo_.back());
    undo_.pop_back();
    EditResult result = apply(entry, false);
    redo_.push_back(std::move(entry));
    return result;
}

EditResult AnnotationEditor::takeBack() {
    EditResult result = undo();
    if (result.ok) redo_.pop_back();
    return result;
}

EditResult AnnotationEditor::redo() {
    if (gesture_) return refuse("busy");
    if (redo_.empty()) return refuse("nothingToRedo");
    Entry entry = std::move(redo_.back());
    redo_.pop_back();
    EditResult result = apply(entry, true);
    undo_.push_back(std::move(entry));
    return result;
}

} // namespace atlas::annotations
