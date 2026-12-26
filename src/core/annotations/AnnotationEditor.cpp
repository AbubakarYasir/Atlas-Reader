#include "core/annotations/AnnotationEditor.h"

#include "core/EditStamp.h"
#include "core/bookmarks/Utf8.h"

#include <algorithm>
#include <cmath>
#include <iterator>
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
    if (!bookmarks::isValidUtf8(annotation.contents) || !bookmarks::isValidUtf8(annotation.author)
        || !bookmarks::isValidUtf8(annotation.subject) || !bookmarks::isValidUtf8(annotation.review.statusBy)
        || !bookmarks::isValidUtf8(annotation.review.checkedBy)) return "invalidText";
    if (!annotation.review.status.empty() && std::ranges::find(reviewStatuses, annotation.review.status) == reviewStatuses.end()) return "invalidStatus";
    if (annotation.contents.size() > AnnotationEditor::maxContentsBytes) return "tooLong";
    if (!annotation.replyTo.empty() && (annotation.kind != Kind::note || annotation.replyTo == annotation.id)) return "invalidReply";
    if (!annotation.group.empty() && !annotation.replyTo.empty()) return "invalidGroup";
    if (!validColor(annotation.opacity) || !std::isfinite(annotation.width) || annotation.width < 0.0f
        || annotation.width > 144.0f || !std::isfinite(annotation.fontSize) || annotation.fontSize < 1.0f
        || annotation.fontSize > 1000.0f) {
        return "invalidStyle";
    }
    if ((annotation.fill != 0 && (!canFill(annotation.kind) || (annotation.fill & 0xFFu) != 0xFFu))
        || (!annotation.dash.empty() && (!canDash(annotation.kind) || !validDash(annotation.dash)))
        || (annotation.frame != 0 && (annotation.kind != Kind::freeText || (annotation.frame & 0xFFu) != 0xFFu))
        || !std::isfinite(annotation.cloud) || annotation.cloud < 0.0f || annotation.cloud > 4.0f
        || (annotation.cloud > 0.0f && !canCloud(annotation.kind)) || annotation.text.family.size() > 100
        || !bookmarks::isValidUtf8(annotation.text.family) || !validSpacing(annotation.text.spacing) || !validIcon(annotation.text.icon)
        || (!annotation.text.icon.empty() && annotation.kind != Kind::note)) {
        return "invalidStyle";
    }
    // A PDF has three decimals of a degree: nearer to upright than this would come back as none.
    if (annotation.turn != 0.0f
        && (!std::isfinite(annotation.turn) || annotation.turn < 0.01f || annotation.turn > 359.99f || !std::isfinite(annotation.aspect)
            || annotation.aspect < 0.001f || annotation.aspect > 1000.0f || !canTurn(annotation)
            || (annotation.kind != Kind::rectangle && annotation.kind != Kind::ellipse && annotation.kind != Kind::freeText))) {
        return "invalidGeometry";
    }
    const bool ends = annotation.fromEnd != LineEnd::none || annotation.toEnd != LineEnd::none;
    if ((ends && !hasEnds(annotation.kind) && !isCallout(annotation)) || (annotation.kind == Kind::line && ends)
        || (annotation.kind == Kind::arrow && !ends)) {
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
    case Kind::polygon:
    case Kind::polyline:
        if (annotation.strokes.size() != 1 || annotation.strokes.front().points.size() < (annotation.kind == Kind::polygon ? 3u : 2u)
            || !annotation.strokes.front().pressure.empty()) {
            return "empty";
        }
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
    case Kind::caret:
    case Kind::other:
        if (annotation.rect.empty()) return "empty";
        // Upright, a turned one could reach over the edge.
        if (const Rect r = annotation.turn != 0.0f ? bounds(annotation) : annotation.rect; !onPage({r.left, r.top}) || !onPage({r.right, r.bottom})) {
            return "invalidGeometry";
        }
        if (annotation.kind == Kind::freeText && !annotation.strokes.empty()
            && (annotation.strokes.size() > 1 || annotation.strokes.front().points.size() < 2 || annotation.strokes.front().points.size() > 3)) {
            return "invalidGeometry";
        }
        break;
    }
    return {};
}

std::string_view editKindName(EditKind kind) {
    switch (kind) {
    case EditKind::add: return "add";
    case EditKind::remove: return "remove";
    case EditKind::restore: return "restore";
    case EditKind::move: return "move";
    case EditKind::resize: return "resize";
    case EditKind::rotate: return "rotate";
    case EditKind::style: return "style";
    case EditKind::contents: return "contents";
    case EditKind::hide: return "hide";
    case EditKind::show: return "show";
    case EditKind::erase: return "erase";
    case EditKind::duplicate: return "duplicate";
    case EditKind::paste: return "paste";
    case EditKind::importFile: return "importFile";
    case EditKind::revert: return "revert";
    case EditKind::group: return "group";
    case EditKind::ungroup: return "ungroup";
    case EditKind::combine: return "combine";
    case EditKind::review: return "review";
    case EditKind::lock: return "lock";
    }
    return "unknown";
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
    givenUp_.clear();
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

std::vector<std::string> AnnotationEditor::groupOf(std::string_view id) const {
    const Annotation* a = find(id);
    if (a == nullptr || a->group.empty()) return {std::string{id}};
    std::vector<std::string> out;
    for (const Annotation* other : onPage(a->page)) if (other->group == a->group) out.push_back(other->id);
    return out;
}

std::vector<const Annotation*> AnnotationEditor::repliesTo(std::string_view id) const { return repliesTo(std::unordered_set<std::string_view>{id}); }

std::vector<const Annotation*> AnnotationEditor::repliesTo(std::unordered_set<std::string_view> thread) const {
    std::vector<const Annotation*> out;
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
    if (annotation.locked) return "locked";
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
    // What a reviewer says of a comment has its own date; the comment is as old as it was.
    const bool onlyReviewed = changed.review != current.review && [&] {
        Annotation apart = changed;
        apart.review = current.review;
        apart.state = current.state;
        return apart == current;
    }();
    if (!onlyReviewed) changed.modified = now();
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
    mendGroups(entry);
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
    givenUp_ = std::exchange(redo_, {});
    return result;
}

void AnnotationEditor::mendGroups(Entry& entry) {
    std::unordered_set<std::string> known;
    std::set<std::pair<std::uint32_t, std::string>> touched; // by page
    for (const auto& [id, snapshot] : entry.items) {
        known.insert(id);
        if (snapshot.before && !snapshot.before->group.empty()) touched.emplace(snapshot.before->page, snapshot.before->group);
    }
    for (const auto& [page, name] : touched) {
        std::vector<const Annotation*> left;
        for (const Annotation* a : onPage(page)) if (a->group == name) left.push_back(a);
        if (left.empty() || (left.size() > 1 && std::ranges::any_of(left, [&name](const Annotation* a) { return a->id == name; }))) continue;
        const std::string other = left.size() > 1 ? left.front()->id : std::string{};
        for (const Annotation* a : left) {
            Annotation changed = *a;
            changed.group = other;
            if (known.contains(a->id)) change(Annotation{*a}, std::move(changed));
            else edit(entry, Annotation{*a}, std::move(changed));
        }
    }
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
    std::unordered_set<std::string_view> named;
    for (const auto* list : {&snapshot.creations, &snapshot.overrides}) {
        for (const Annotation& a : *list) {
            const Annotation* first = a.group.empty() || a.group == a.id ? nullptr : find(a.group);
            if (first != nullptr && first->state == StorageState::embedded && named.insert(first->id).second) snapshot.answered.push_back(*first);
        }
    }
    return snapshot;
}

EditResult AnnotationEditor::add(Annotation annotation) {
    if (gesture_) return refuse("busy");
    if (std::string reason = validate(annotation); !reason.empty()) return refuse(std::move(reason));
    if (annotation.kind == Kind::other) return refuse("readOnly");
    if (isUsedId(annotation.id)) return refuse("duplicateId");
    if (!annotation.replyTo.empty()) {
        const Annotation* parent = find(annotation.replyTo);
        if (parent == nullptr) return refuse("notFound");
        if (parent->state == StorageState::locallyHidden) return refuse("deleted");
    }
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

EditResult AnnotationEditor::insertNew(EditKind kind, std::vector<Annotation> annotations, double dx, double dy,
                                       const std::vector<std::pair<std::string, Review>>& reviews) {
    if (!std::isfinite(dx) || !std::isfinite(dy)) return refuse("invalidGeometry");
    std::unordered_set<std::string> fresh;
    Rect together{};
    for (const Annotation& a : annotations) {
        if (std::string reason = validate(a); !reason.empty()) return refuse(std::move(reason));
        if (a.kind == Kind::other) return refuse("readOnly");
        if (isUsedId(a.id) || !fresh.insert(a.id).second) return refuse("duplicateId");
        together = unite(together, bounds(a));
    }
    const bool imported = kind == EditKind::importFile;
    const Point move = imported ? Point{} : limitMove(together, dx, dy);
    const std::string stamp = now();
    // Copies are a group of their own, when more than one of it was copied.
    std::map<std::pair<std::uint32_t, std::string>, std::vector<Annotation*>> groups;
    for (Annotation& a : annotations) if (!a.group.empty()) groups[{a.page, a.group}].push_back(&a);
    for (const auto& [name, members] : groups) {
        for (Annotation* a : members) a->group = members.size() > 1 ? members.front()->id : std::string{};
    }
    Entry entry{kind, {}};
    for (Annotation& a : annotations) {
        a.state = StorageState::localOnly;
        a.pdfRef.clear();
        a.pdfIndex.reset();
        a.pdfName.clear(); // a name belongs to one annotation in the PDF
        if (!a.replyTo.empty()) { // without what it answers it is a note of its own
            const Annotation* parent = find(a.replyTo);
            if (!imported || (!fresh.contains(a.replyTo) && (parent == nullptr || parent->state == StorageState::locallyHidden))) a.replyTo.clear();
        }
        a.hiddenInPdf = false;
        a.notDrawn = false;
        a.editable = true;
        a.hidden = false;
        a.order = nextOrder_++;
        if (!imported || a.created.empty()) a.created = stamp;
        if (!imported || a.modified.empty()) a.modified = a.created;
        static_cast<void>(annotations::translate(a, move.x, move.y));
        entry.items.emplace_back(a.id, Snapshot{});
        put(std::move(a));
    }
    for (const auto& [id, review] : reviews) {
        const Annotation* a = find(id);
        if (a == nullptr || a->state == StorageState::conflict) continue;
        Annotation reviewed = *a;
        reviewed.review = review;
        if (validate(reviewed).empty()) edit(entry, *a, std::move(reviewed));
    }
    return commit(std::move(entry));
}

EditResult AnnotationEditor::paste(std::vector<Annotation> annotations, double dx, double dy) {
    if (gesture_) return refuse("busy");
    if (annotations.empty()) return refuse("nothingSelected");
    return insertNew(EditKind::paste, std::move(annotations), dx, dy);
}

EditResult AnnotationEditor::importAll(std::vector<Annotation> annotations, const std::vector<std::pair<std::string, Review>>& reviews) {
    if (gesture_) return refuse("busy");
    if (annotations.empty() && reviews.empty()) return refuse("nothingSelected");
    return insertNew(EditKind::importFile, std::move(annotations), 0, 0, reviews);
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
        copies.back().review = {}; // what was said was said of the other one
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
    std::unordered_set<std::string_view> thread;
    for (const Annotation* a : selected) thread.insert(a->id);
    std::ranges::copy(repliesTo(std::move(thread)), std::back_inserter(selected));
    for (const Annotation* a : selected) {
        if (a->state == StorageState::conflict) return refuse("resolveFirst");
        if (a->locked) return refuse("locked");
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
    std::vector<std::string> back{ids.begin(), ids.end()};
    for (std::size_t i = 0; i < back.size(); ++i) { // with what a reply answers
        const Annotation* a = find(back[i]);
        if (a != nullptr && !a->replyTo.empty() && std::ranges::find(back, a->replyTo) == back.end()) back.push_back(a->replyTo);
    }
    for (const std::string& id : back) {
        const Annotation* found = find(id);
        if (found == nullptr || found->state != StorageState::locallyHidden) continue; // there already, or listed twice
        const Annotation& a = *found;
        Annotation again = a;
        again.state = StorageState::localOverride; // Embedded again if it equals the PDF's version
        edit(entry, a, std::move(again));
    }
    return commit(std::move(entry));
}

EditResult AnnotationEditor::revert() {
    if (gesture_) return refuse("busy");
    Entry entry{EditKind::revert, {}};
    for (const auto& [key, a] : items_) {
        if (a.state != StorageState::embedded) entry.items.emplace_back(a.id, Snapshot{a, std::nullopt});
    }
    for (const auto& [id, snapshot] : entry.items) {
        const Annotation* saved = pdfVersion(id);
        if (saved == nullptr) {
            drop(id);
            continue;
        }
        Annotation back = *saved;
        back.state = StorageState::embedded;
        back.order = snapshot.before->order;
        put(std::move(back));
    }
    return commit(std::move(entry));
}

EditResult AnnotationEditor::translate(std::span<const std::string> ids, double dx, double dy) {
    if (!std::isfinite(dx) || !std::isfinite(dy)) return refuse("invalidGeometry");
    std::vector<const Annotation*> selected;
    if (std::string reason = select(ids, true, selected); !reason.empty()) return refuse(std::move(reason));
    if (selected.size() == 1 && isCallout(*selected.front())) { // its box goes, the tip stays
        Annotation moved = *selected.front();
        const Point by = limitMove(moved.rect, dx, dy);
        moveBox(moved, {moved.rect.left + by.x, moved.rect.top + by.y, moved.rect.right + by.x, moved.rect.bottom + by.y});
        Entry one{EditKind::move, {}};
        edit(one, *selected.front(), std::move(moved));
        return commit(std::move(one));
    }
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
        const Annotation& before = *selected.front();
        annotations::scale(resized.back(), from, box);
        if (selected.size() == 1 && before.turn != 0.0f) resized.back().rect = turnedWithin(before.rect, resized.back().rect, before.turn, before.aspect);
        if (selected.size() == 1 && isCallout(before)) { // the tip stays
            static_cast<void>(moveGrip(resized.back(), 0, before.strokes.front().points.front()));
        }
        if (std::string reason = validate(resized.back()); !reason.empty()) return refuse(std::move(reason));
    }
    Entry entry{EditKind::resize, {}};
    for (std::size_t i = 0; i < selected.size(); ++i) edit(entry, *selected[i], std::move(resized[i]));
    return commit(std::move(entry));
}

EditResult AnnotationEditor::rotate(std::span<const std::string> ids, double degrees, PageSize page) {
    if (!std::isfinite(degrees) || !isUsable(page)) return refuse("invalidGeometry");
    std::vector<const Annotation*> selected;
    if (std::string reason = select(ids, true, selected); !reason.empty()) return refuse(std::move(reason));
    if (!std::ranges::all_of(selected, [](const Annotation* a) { return canTurn(*a); })) return refuse("cannotTurn");
    Rect together{};
    for (const Annotation* a : selected) together = unite(together, selected.size() == 1 ? frameOf(*a) : bounds(*a));
    std::vector<Annotation> all;
    Rect after{};
    for (const Annotation* a : selected) {
        all.push_back(*a);
        annotations::rotate(all.back(), middleOf(together), degrees, page);
        after = unite(after, bounds(all.back()));
    }
    const Point back{std::clamp(0.0, -after.left, std::max(-after.left, 1.0 - after.right)),
                     std::clamp(0.0, -after.top, std::max(-after.top, 1.0 - after.bottom))}; // onto the page again
    Entry entry{EditKind::rotate, {}};
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (back.x != 0 || back.y != 0) shift(all[i], back);
        if (std::string reason = validate(all[i]); !reason.empty()) return refuse(std::move(reason));
    }
    for (std::size_t i = 0; i < all.size(); ++i) edit(entry, *selected[i], std::move(all[i]));
    return commit(std::move(entry));
}

EditResult AnnotationEditor::movePoint(std::string_view id, std::size_t index, Point to) {
    const std::string ids[] = {std::string{id}};
    std::vector<const Annotation*> selected;
    if (std::string reason = select(ids, true, selected); !reason.empty()) return refuse(std::move(reason));
    Annotation changed = *selected.front();
    if (!moveGrip(changed, index, to)) return refuse("notFound");
    if (std::string reason = validate(changed); !reason.empty()) return refuse(std::move(reason));
    Entry entry{EditKind::resize, {}};
    edit(entry, *selected.front(), std::move(changed));
    return commit(std::move(entry));
}

// Gives every chosen one a new place, worked out from where they all are.
EditResult AnnotationEditor::place(std::span<const std::string> ids, std::size_t least, const std::function<void(std::vector<Rect>&)>& arrange) {
    std::vector<const Annotation*> selected;
    if (std::string reason = select(ids, true, selected); !reason.empty()) return refuse(std::move(reason));
    std::vector<Rect> boxes;
    std::vector<std::size_t> boxOf;
    std::unordered_map<std::string, std::size_t> groups;
    for (const Annotation* a : selected) {
        const auto known = a->group.empty() ? groups.end() : groups.find(a->group);
        boxOf.push_back(known == groups.end() ? boxes.size() : known->second);
        if (known != groups.end()) boxes[known->second] = unite(boxes[known->second], bounds(*a));
        else {
            if (!a->group.empty()) groups.emplace(a->group, boxes.size());
            boxes.push_back(a->turn != 0.0f || !a->group.empty() ? bounds(*a) : frameOf(*a));
        }
    }
    if (boxes.size() < least) return refuse("nothingSelected");
    const std::vector<Rect> before = boxes;
    arrange(boxes);
    Entry entry{EditKind::move, {}};
    std::vector<Annotation> placed;
    placed.reserve(selected.size());
    for (std::size_t i = 0; i < selected.size(); ++i) {
        placed.push_back(*selected[i]);
        // A mark lies on its words and stays there.
        const std::size_t box = boxOf[i];
        if (followsWords(placed.back().kind) || boxes[box] == before[box]) continue;
        annotations::scale(placed.back(), before[box], boxes[box]);
        if (std::string reason = validate(placed.back()); !reason.empty()) return refuse(std::move(reason));
    }
    for (std::size_t i = 0; i < selected.size(); ++i) edit(entry, *selected[i], std::move(placed[i]));
    return commit(std::move(entry));
}

EditResult AnnotationEditor::align(std::span<const std::string> ids, Align how, bool onPage) {
    return place(ids, onPage ? 1 : 2, [how, onPage](std::vector<Rect>& boxes) {
        const Rect along = onPage ? Rect{0, 0, 1, 1} : boxes.back();
        for (Rect& r : boxes) {
            double dx = 0;
            double dy = 0;
            switch (how) {
            case Align::left: dx = along.left - r.left; break;
            case Align::center: dx = (along.left + along.right - r.left - r.right) / 2; break;
            case Align::right: dx = along.right - r.right; break;
            case Align::top: dy = along.top - r.top; break;
            case Align::middle: dy = (along.top + along.bottom - r.top - r.bottom) / 2; break;
            case Align::bottom: dy = along.bottom - r.bottom; break;
            case Align::both:
                dx = (along.left + along.right - r.left - r.right) / 2;
                dy = (along.top + along.bottom - r.top - r.bottom) / 2;
                break;
            }
            // Something larger than the one it is lined up with stays on the page.
            if (!onPage) {
                const Point back = limitMove(r, dx, dy);
                dx = back.x;
                dy = back.y;
            }
            r = {r.left + dx, r.top + dy, r.right + dx, r.bottom + dy};
        }
    });
}

EditResult AnnotationEditor::distribute(std::span<const std::string> ids, bool down) {
    return place(ids, 3, [down](std::vector<Rect>& boxes) {
        const auto low = [down](const Rect& r) { return down ? r.top : r.left; };
        const auto length = [down](const Rect& r) { return down ? r.height() : r.width(); };
        std::vector<std::size_t> order(boxes.size());
        for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::ranges::sort(order, [&](std::size_t a, std::size_t b) { return low(boxes[a]) + length(boxes[a]) / 2 < low(boxes[b]) + length(boxes[b]) / 2; });
        const Rect& last = boxes[order.back()];
        double room = low(last) + length(last) - low(boxes[order.front()]);
        for (const Rect& r : boxes) room -= length(r);
        const double gap = room / static_cast<double>(boxes.size() - 1);
        double at = low(boxes[order.front()]);
        for (const std::size_t i : order) {
            Rect& r = boxes[i];
            const double by = at - low(r);
            at += length(r) + gap;
            r = down ? Rect{r.left, r.top + by, r.right, r.bottom + by} : Rect{r.left + by, r.top, r.right + by, r.bottom};
        }
    });
}

EditResult AnnotationEditor::matchSize(std::span<const std::string> ids, SameSize what) {
    return place(ids, 2, [what](std::vector<Rect>& boxes) {
        const Rect like = boxes.back();
        for (Rect& r : boxes) {
            if (what != SameSize::height && r.width() > 0 && like.width() > 0) r.right = r.left + like.width();
            if (what != SameSize::width && r.height() > 0 && like.height() > 0) r.bottom = r.top + like.height();
            const Point back = limitMove({0, 0, std::max(1.0, r.right), std::max(1.0, r.bottom)}, 0, 0);
            const double dx = back.x + std::min(0.0, 1.0 - r.right); // stays on the page
            const double dy = back.y + std::min(0.0, 1.0 - r.bottom);
            r = {r.left + dx, r.top + dy, r.right + dx, r.bottom + dy};
        }
    });
}

EditResult AnnotationEditor::combine(std::span<const std::string> ids) {
    std::vector<const Annotation*> selected;
    if (std::string reason = select(ids, true, selected); !reason.empty()) return refuse(std::move(reason));
    if (selected.size() < 2) return refuse("nothingSelected");
    const std::uint32_t page = selected.front()->page;
    if (!std::ranges::all_of(selected, [page](const Annotation* a) { return a->kind == Kind::ink && a->page == page; })) return refuse("notDrawings");
    std::ranges::sort(selected, {}, &Annotation::order);
    // What was answered to one stays with it, so only one of them can have answers.
    std::vector<const Annotation*> answered;
    std::ranges::copy_if(selected, std::back_inserter(answered), [this](const Annotation* a) { return !repliesTo(a->id).empty(); });
    if (answered.size() > 1) return refuse("severalReplies");
    const Annotation* kept = answered.empty() ? selected.front() : answered.front();
    Annotation one = *kept;
    one.strokes.clear();
    one.contents.clear();
    for (const Annotation* a : selected) {
        one.strokes.insert(one.strokes.end(), a->strokes.begin(), a->strokes.end());
        if (a->contents.empty()) continue;
        if (!one.contents.empty()) one.contents += '\n';
        one.contents += a->contents;
    }
    if (std::string reason = validate(one); !reason.empty()) return refuse(std::move(reason));
    Entry entry{EditKind::combine, {}};
    edit(entry, *kept, std::move(one));
    for (const Annotation* a : selected) {
        if (a == kept) continue;
        entry.items.emplace_back(a->id, Snapshot{*a, std::nullopt});
        takeOut(*a);
    }
    return commit(std::move(entry));
}

EditResult AnnotationEditor::group(std::span<const std::string> ids) {
    std::vector<const Annotation*> selected;
    if (std::string reason = select(ids, true, selected); !reason.empty()) return refuse(std::move(reason));
    if (selected.size() < 2) return refuse("nothingSelected");
    const Annotation* first = *std::ranges::min_element(selected, {}, &Annotation::order);
    if (!std::ranges::all_of(selected, [first](const Annotation* a) { return a->page == first->page && a->replyTo.empty(); })) return refuse("severalPages");
    const std::string name = first->id;
    Entry entry{EditKind::group, {}};
    for (const Annotation* a : selected) {
        Annotation changed = *a;
        changed.group = name;
        edit(entry, *a, std::move(changed));
    }
    return commit(std::move(entry));
}

EditResult AnnotationEditor::ungroup(std::span<const std::string> ids) {
    std::vector<const Annotation*> selected;
    if (std::string reason = select(ids, false, selected); !reason.empty()) return refuse(std::move(reason));
    if (std::ranges::any_of(selected, &Annotation::locked)) return refuse("locked");
    if (std::ranges::any_of(selected, [](const Annotation* a) { return a->state == StorageState::conflict; })) return refuse("resolveFirst");
    Entry entry{EditKind::ungroup, {}};
    for (const Annotation* a : selected) {
        Annotation changed = *a;
        changed.group.clear();
        edit(entry, *a, std::move(changed));
    }
    return commit(std::move(entry));
}

EditResult AnnotationEditor::setQuads(std::string_view id, std::vector<Quad> quads, const std::optional<Rect>& caret) {
    const std::string ids[] = {std::string{id}};
    std::vector<const Annotation*> selected;
    if (std::string reason = select(ids, true, selected); !reason.empty()) return refuse(std::move(reason));
    if (selected.front()->quads.empty() || quads.empty()) return refuse("notText");
    Annotation changed = *selected.front();
    changed.quads = std::move(quads);
    if (caret && changed.kind == Kind::caret) changed.rect = *caret;
    if (std::string reason = validate(changed); !reason.empty()) return refuse(std::move(reason));
    Entry entry{EditKind::resize, {}};
    edit(entry, *selected.front(), std::move(changed));
    return commit(std::move(entry));
}

EditResult AnnotationEditor::setMarkup(std::span<const std::string> ids, Kind kind) {
    std::vector<const Annotation*> selected;
    if (std::string reason = select(ids, true, selected); !reason.empty()) return refuse(std::move(reason));
    if (!isTextMarkup(kind) || !std::ranges::all_of(selected, [](const Annotation* a) { return isTextMarkup(a->kind); })) {
        return refuse("notText");
    }
    Entry entry{EditKind::style, {}};
    for (const Annotation* a : selected) {
        Annotation changed = *a;
        changed.kind = kind;
        edit(entry, *a, std::move(changed));
    }
    return commit(std::move(entry));
}

EditResult AnnotationEditor::setBeside(EditKind kind, std::span<const std::string> ids, const std::function<void(Annotation&)>& change) {
    std::vector<const Annotation*> selected;
    if (std::string reason = select(ids, false, selected); !reason.empty()) return refuse(std::move(reason));
    for (const Annotation* a : selected) {
        if (a->state == StorageState::conflict) return refuse("resolveFirst");
    }
    Entry entry{kind, {}};
    for (const Annotation* a : selected) {
        Annotation changed = *a;
        change(changed);
        edit(entry, *a, std::move(changed));
    }
    return commit(std::move(entry));
}

EditResult AnnotationEditor::setLocked(std::span<const std::string> ids, bool locked) {
    return setBeside(EditKind::lock, ids, [locked](Annotation& a) { a.locked = locked; });
}

EditResult AnnotationEditor::setStatus(std::span<const std::string> ids, std::string_view status, const std::string& by) {
    if (!status.empty() && std::ranges::find(reviewStatuses, status) == reviewStatuses.end()) return refuse("invalidStatus");
    if (!bookmarks::isValidUtf8(by)) return refuse("invalidText");
    return setBeside(EditKind::review, ids, [&, at = now()](Annotation& a) {
        if (a.review.status == status) return;
        // Back to what the PDF says is no change to it.
        const auto pdf = pdfVersions_.find(a.id);
        const bool same = pdf != pdfVersions_.end() && pdf->second.review.status == status;
        a.review.status = status;
        a.review.statusBy = same ? pdf->second.review.statusBy : by;
        a.review.statusAt = same ? pdf->second.review.statusAt : at;
    });
}

EditResult AnnotationEditor::setChecked(std::span<const std::string> ids, bool checked, const std::string& by) {
    if (!bookmarks::isValidUtf8(by)) return refuse("invalidText");
    return setBeside(EditKind::review, ids, [&, at = now()](Annotation& a) {
        if (a.review.checked == checked) return;
        const auto pdf = pdfVersions_.find(a.id);
        const bool same = pdf != pdfVersions_.end() && pdf->second.review.checked == checked;
        a.review.checked = checked;
        a.review.checkedBy = same ? pdf->second.review.checkedBy : by;
        a.review.checkedAt = same ? pdf->second.review.checkedAt : at;
    });
}

EditResult AnnotationEditor::setStyle(std::span<const std::string> ids, const Style& style) {
    if ((style.opacity && !validColor(*style.opacity))
        || (style.width && (!std::isfinite(*style.width) || *style.width < 0.0f || *style.width > 144.0f))
        || (style.fill && *style.fill != 0 && (*style.fill & 0xFFu) != 0xFFu) || (style.dash && !validDash(*style.dash))
        || (style.frame && *style.frame != 0 && (*style.frame & 0xFFu) != 0xFFu)
        || (style.cloud && !(*style.cloud >= 0.0f && *style.cloud <= 4.0f)) || (style.icon && !validIcon(*style.icon))) {
        return refuse("invalidStyle");
    }
    std::vector<const Annotation*> selected;
    if (std::string reason = select(ids, true, selected); !reason.empty()) return refuse(std::move(reason));
    Entry entry{EditKind::style, {}};
    for (const Annotation* a : selected) {
        Annotation changed = *a;
        if (style.color) changed.color = *style.color;
        if (style.opacity) changed.opacity = *style.opacity;
        // Notes and marks on words have no line, nor have the typewriter's; a box keeps its own.
        const bool lined = a->kind != Kind::note && !followsWords(a->kind);
        if (style.width && lined && (a->kind != Kind::freeText || (isTextBox(*a) && *style.width > 0.0f))) changed.width = *style.width;
        if (style.fill && canFill(a->kind)) changed.fill = *style.fill;
        if (style.dash && canDash(a->kind)) changed.dash = *style.dash;
        if (style.frame && isTextBox(*a)) changed.frame = *style.frame;
        if (style.cloud && canCloud(a->kind)) changed.cloud = *style.cloud;
        if (style.icon && a->kind == Kind::note) changed.text.icon = *style.icon;
        if (hasEnds(a->kind) || isCallout(*a)) {
            if (style.fromEnd) changed.fromEnd = *style.fromEnd;
            if (style.toEnd && !isCallout(*a)) changed.toEnd = *style.toEnd;
            nameLine(changed);
        }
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

EditResult AnnotationEditor::setDetails(std::span<const std::string> ids, const std::optional<std::string>& author,
                                        const std::optional<std::string>& subject) {
    std::vector<const Annotation*> selected;
    if (std::string reason = select(ids, true, selected); !reason.empty()) return refuse(std::move(reason));
    for (const auto* text : {&author, &subject}) {
        if (!*text) continue;
        if (!bookmarks::isValidUtf8(**text)) return refuse("invalidText");
        if ((*text)->size() > maxDetailBytes) return refuse("tooLong");
    }
    Entry entry{EditKind::contents, {}};
    for (const Annotation* a : selected) {
        Annotation changed = *a;
        if (author) changed.author = *author;
        if (subject) changed.subject = *subject;
        edit(entry, *a, std::move(changed));
    }
    return commit(std::move(entry));
}

EditResult AnnotationEditor::setText(std::span<const TextEdit> edits) {
    std::vector<std::string> ids;
    for (const TextEdit& one : edits) ids.push_back(one.id);
    std::vector<const Annotation*> selected;
    if (std::string reason = select(ids, true, selected); !reason.empty()) return refuse(std::move(reason));
    if (selected.size() != edits.size()) return refuse("duplicateId");
    std::vector<Annotation> all;
    for (std::size_t i = 0; i < edits.size(); ++i) {
        Annotation changed = *selected[i];
        if (changed.kind != Kind::freeText) return refuse("notText");
        changed.contents = edits[i].contents;
        if (isCallout(changed)) moveBox(changed, edits[i].box);
        else changed.rect = changed.turn != 0.0f ? turnedWithin(changed.rect, edits[i].box, changed.turn, changed.aspect) : edits[i].box;
        changed.fontSize = edits[i].fontSize;
        changed.text = edits[i].look;
        if (std::string reason = validate(changed); !reason.empty()) return refuse(std::move(reason));
        all.push_back(std::move(changed));
    }
    Entry entry{EditKind::contents, {}};
    for (std::size_t i = 0; i < all.size(); ++i) edit(entry, *selected[i], std::move(all[i]));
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
        // Nothing left of it: its answers go too, unless one of them may not.
        if (kept.empty() && std::ranges::any_of(repliesTo(a->id), [](const Annotation* reply) { return reply->locked || reply->state == StorageState::conflict; })) continue;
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
    std::unordered_set<std::string_view> gone;
    for (const auto& [id, before] : gesture_->before) {
        const Annotation* left = find(id);
        if (left == nullptr || left->state == StorageState::locallyHidden) gone.insert(id);
    }
    for (const Annotation* reply : repliesTo(std::move(gone))) {
        gesture_->before.try_emplace(reply->id, *reply);
        takeOut(*reply);
    }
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

void AnnotationEditor::joinSteps(std::uint64_t after) {
    const auto first = std::ranges::find_if(undo_, [after](const Entry& entry) { return entry.stamp > after; });
    if (first == undo_.end()) return;
    for (auto next = std::next(first); next != undo_.end(); ++next) {
        for (auto& [id, snapshot] : next->items) {
            const auto known = std::ranges::find(first->items, id, [](const auto& item) -> const std::string& { return item.first; });
            if (known == first->items.end()) first->items.emplace_back(id, std::move(snapshot));
            else known->second.after = std::move(snapshot.after);
        }
        first->stamp = next->stamp;
    }
    undo_.erase(std::next(first), undo_.end());
}

EditResult AnnotationEditor::takeBack() {
    EditResult result = undo();
    if (result.ok) redo_ = std::exchange(givenUp_, {});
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
