#include "core/annotations/AnnotationEditor.h"

#include "core/bookmarks/Utf8.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace atlas::annotations {
namespace {

bool finite(Point p) { return std::isfinite(p.x) && std::isfinite(p.y); }
bool finite(const Rect& r) { return std::isfinite(r.left) && std::isfinite(r.top) && std::isfinite(r.right) && std::isfinite(r.bottom); }

// Strokes may run a little past the edge (a pen lifted off the page).
constexpr double kMargin = 0.05;
bool onPage(Point p) { return p.x >= -kMargin && p.x <= 1 + kMargin && p.y >= -kMargin && p.y <= 1 + kMargin; }

bool validColor(float value) { return std::isfinite(value) && value >= 0.0f && value <= 1.0f; }

} // namespace

std::string validate(const Annotation& annotation) {
    if (annotation.id.empty()) return "missingId";
    if (!bookmarks::isValidUtf8(annotation.contents) || !bookmarks::isValidUtf8(annotation.author)) return "invalidText";
    if (annotation.contents.size() > AnnotationEditor::maxContentsBytes) return "tooLong";
    if (!validColor(annotation.opacity) || !std::isfinite(annotation.width) || annotation.width < 0.0f
        || annotation.width > 144.0f) {
        return "invalidStyle";
    }
    std::size_t points = 0;
    for (const Stroke& stroke : annotation.strokes) {
        if (!stroke.pressure.empty() && stroke.pressure.size() != stroke.points.size()) return "invalidGeometry";
        for (const float pressure : stroke.pressure) {
            if (!validColor(pressure)) return "invalidGeometry";
        }
        for (const Point& p : stroke.points) {
            if (!finite(p) || !onPage(p)) return "invalidGeometry";
        }
        points += stroke.points.size();
    }
    if (points > AnnotationEditor::maxPointsPerAnnotation) return "tooLarge";
    for (const Rect& quad : annotation.quads) {
        if (!finite(quad) || !onPage({quad.left, quad.top}) || !onPage({quad.right, quad.bottom})) return "invalidGeometry";
    }
    if (!finite(annotation.rect) || !finite(annotation.from) || !finite(annotation.to)) return "invalidGeometry";
    switch (annotation.kind) {
    case Kind::ink:
        if (annotation.strokes.empty() || points == 0) return "empty";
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

AnnotationEditor::AnnotationEditor(std::string documentId, std::vector<Annotation> annotations)
    : documentId_{std::move(documentId)}, items_{std::move(annotations)} {}

const Annotation* AnnotationEditor::find(std::string_view id) const {
    const auto it = std::find_if(items_.begin(), items_.end(), [&](const Annotation& a) { return a.id == id; });
    return it == items_.end() ? nullptr : &*it;
}

Annotation* AnnotationEditor::findMutable(std::string_view id) {
    const auto it = std::find_if(items_.begin(), items_.end(), [&](const Annotation& a) { return a.id == id; });
    return it == items_.end() ? nullptr : &*it;
}

std::vector<const Annotation*> AnnotationEditor::all(bool includeDeleted) const {
    std::vector<const Annotation*> out;
    for (const Annotation& a : items_) {
        if (includeDeleted || a.state != StorageState::locallyHidden) out.push_back(&a);
    }
    return out;
}

std::vector<const Annotation*> AnnotationEditor::onPage(std::uint32_t page) const {
    std::vector<const Annotation*> out;
    for (const Annotation& a : items_) {
        if (a.page == page && a.state != StorageState::locallyHidden) out.push_back(&a);
    }
    return out;
}

const Annotation* AnnotationEditor::at(std::uint32_t page, Point point, PageSize size, double slop) const {
    for (auto it = items_.rbegin(); it != items_.rend(); ++it) { // topmost first
        if (it->page != page || it->hidden || it->state == StorageState::locallyHidden) continue;
        if (hits(*it, point, size, slop)) return &*it;
    }
    return nullptr;
}

std::string AnnotationEditor::refusalFor(const Annotation& annotation, bool editing) const {
    if (annotation.state == StorageState::locallyHidden) return "deleted";
    if (!editing) return {};
    if (annotation.state == StorageState::conflict) return "resolveFirst";
    if (!annotation.editable) return "readOnly";
    return {};
}

void AnnotationEditor::remember(Entry& entry, const Annotation& annotation) const {
    for (const auto& [id, snapshot] : entry.items) {
        if (id == annotation.id) return;
    }
    Snapshot snapshot;
    snapshot.before = annotation;
    snapshot.position = static_cast<std::size_t>(&annotation - items_.data());
    entry.items.emplace_back(annotation.id, std::move(snapshot));
}

void AnnotationEditor::markEdited(Annotation& annotation) const {
    if (annotation.state == StorageState::embedded) annotation.state = StorageState::localOverride;
    annotation.modified = now();
}

EditResult AnnotationEditor::commit(Entry entry) {
    EditResult result;
    result.ok = true;
    for (auto& [id, snapshot] : entry.items) {
        const Annotation* current = find(id);
        if (current) {
            snapshot.after = *current;
            result.change.upserts.push_back(*current);
        } else {
            snapshot.after.reset();
            result.change.removals.push_back(id);
        }
        result.ids.push_back(id);
    }
    undo_.push_back(std::move(entry));
    if (undo_.size() > maxHistory) undo_.erase(undo_.begin());
    redo_.clear();
    return result;
}

EditResult AnnotationEditor::apply(const Entry& entry, bool forward) {
    EditResult result;
    result.ok = true;
    // Restore in reverse order going back so recorded positions stay right.
    const auto visit = [&](const std::pair<std::string, Snapshot>& item) {
        const auto& [id, snapshot] = item;
        const std::optional<Annotation>& target = forward ? snapshot.after : snapshot.before;
        const auto it = std::find_if(items_.begin(), items_.end(), [&](const Annotation& a) { return a.id == id; });
        if (target) {
            if (it != items_.end()) {
                *it = *target;
            } else {
                const std::size_t at = std::min(snapshot.position, items_.size());
                items_.insert(items_.begin() + static_cast<std::ptrdiff_t>(at), *target);
            }
            result.change.upserts.push_back(*target);
        } else {
            if (it != items_.end()) items_.erase(it);
            result.change.removals.push_back(id);
        }
        result.ids.push_back(id);
    };
    if (forward) {
        std::for_each(entry.items.begin(), entry.items.end(), visit);
    } else {
        std::for_each(entry.items.rbegin(), entry.items.rend(), visit);
    }
    return result;
}

EditResult AnnotationEditor::add(Annotation annotation) {
    if (const std::string reason = validate(annotation); !reason.empty()) return {false, reason, {}, {}};
    if (find(annotation.id)) return {false, "duplicateId", {}, {}};
    if (annotation.state != StorageState::pendingEmbed) annotation.state = StorageState::localOnly;
    annotation.pdfRef.clear();
    annotation.editable = annotation.kind != Kind::other;
    const std::string stamp = now();
    if (annotation.created.empty()) annotation.created = stamp;
    annotation.modified = stamp;
    Entry entry{EditKind::add, {}};
    Snapshot snapshot;
    snapshot.position = items_.size();
    entry.items.emplace_back(annotation.id, std::move(snapshot));
    items_.push_back(std::move(annotation));
    return commit(std::move(entry));
}

EditResult AnnotationEditor::remove(std::span<const std::string> ids) {
    Entry entry{EditKind::remove, {}};
    for (const std::string& id : ids) {
        const Annotation* a = find(id);
        if (!a) return {false, "notFound", {}, {}};
        if (const std::string reason = refusalFor(*a, false); !reason.empty()) return {false, reason, {}, {}};
        if (a->state == StorageState::conflict) return {false, "resolveFirst", {}, {}};
    }
    if (ids.empty()) return {false, "nothingSelected", {}, {}};
    for (const std::string& id : ids) {
        Annotation* a = findMutable(id);
        if (!a) continue; // listed twice
        remember(entry, *a);
        if (a->pdfRef.empty()) {
            items_.erase(items_.begin() + (a - items_.data()));
        } else {
            a->state = StorageState::locallyHidden;
            a->modified = now();
        }
    }
    return commit(std::move(entry));
}

EditResult AnnotationEditor::translate(std::span<const std::string> ids, double dx, double dy) {
    if (ids.empty()) return {false, "nothingSelected", {}, {}};
    if (!std::isfinite(dx) || !std::isfinite(dy)) return {false, "invalidGeometry", {}, {}};
    Rect together{};
    for (const std::string& id : ids) {
        const Annotation* a = find(id);
        if (!a) return {false, "notFound", {}, {}};
        if (const std::string reason = refusalFor(*a, true); !reason.empty()) return {false, reason, {}, {}};
        together = unite(together, bounds(*a));
    }
    // One move for the whole selection, limited so all of it stays on the page.
    dx = std::clamp(dx, std::min(0.0, -together.left), std::max(0.0, 1.0 - together.right));
    dy = std::clamp(dy, std::min(0.0, -together.top), std::max(0.0, 1.0 - together.bottom));
    if (dx == 0.0 && dy == 0.0) return {false, "noChange", {}, {}};
    Entry entry{EditKind::move, {}};
    for (const std::string& id : ids) {
        Annotation* a = findMutable(id);
        remember(entry, *a);
        Annotation moved = *a;
        // translate() clamps per annotation; the shared clamp above makes that a no-op.
        static_cast<void>(annotations::translate(moved, dx, dy));
        *a = std::move(moved);
        markEdited(*a);
    }
    return commit(std::move(entry));
}

EditResult AnnotationEditor::scale(std::span<const std::string> ids, const Rect& from, const Rect& to) {
    if (ids.empty()) return {false, "nothingSelected", {}, {}};
    if (from.empty() || to.empty()) return {false, "invalidGeometry", {}, {}};
    for (const std::string& id : ids) {
        const Annotation* a = find(id);
        if (!a) return {false, "notFound", {}, {}};
        if (const std::string reason = refusalFor(*a, true); !reason.empty()) return {false, reason, {}, {}};
    }
    Entry entry{EditKind::resize, {}};
    for (const std::string& id : ids) {
        Annotation* a = findMutable(id);
        remember(entry, *a);
        annotations::scale(*a, from, to);
        markEdited(*a);
    }
    return commit(std::move(entry));
}

EditResult AnnotationEditor::setStyle(std::span<const std::string> ids, const Style& style) {
    if (ids.empty()) return {false, "nothingSelected", {}, {}};
    if ((style.opacity && !validColor(*style.opacity))
        || (style.width && (!std::isfinite(*style.width) || *style.width < 0.0f || *style.width > 144.0f))) {
        return {false, "invalidStyle", {}, {}};
    }
    for (const std::string& id : ids) {
        const Annotation* a = find(id);
        if (!a) return {false, "notFound", {}, {}};
        if (const std::string reason = refusalFor(*a, true); !reason.empty()) return {false, reason, {}, {}};
    }
    Entry entry{EditKind::style, {}};
    for (const std::string& id : ids) {
        Annotation* a = findMutable(id);
        Annotation changed = *a;
        if (style.color) changed.color = *style.color;
        if (style.opacity) changed.opacity = *style.opacity;
        if (style.width) changed.width = *style.width;
        if (changed.color == a->color && changed.opacity == a->opacity && changed.width == a->width) continue;
        remember(entry, *a);
        *a = std::move(changed);
        markEdited(*a);
    }
    if (entry.items.empty()) return {false, "noChange", {}, {}};
    return commit(std::move(entry));
}

EditResult AnnotationEditor::setContents(std::string_view id, std::string contents) {
    Annotation* a = findMutable(id);
    if (!a) return {false, "notFound", {}, {}};
    if (const std::string reason = refusalFor(*a, true); !reason.empty()) return {false, reason, {}, {}};
    if (!bookmarks::isValidUtf8(contents)) return {false, "invalidText", {}, {}};
    if (contents.size() > maxContentsBytes) return {false, "tooLong", {}, {}};
    if (contents == a->contents) return {false, "noChange", {}, {}};
    Entry entry{EditKind::contents, {}};
    remember(entry, *a);
    a->contents = std::move(contents);
    markEdited(*a);
    return commit(std::move(entry));
}

EditResult AnnotationEditor::setHidden(std::span<const std::string> ids, bool hidden) {
    if (ids.empty()) return {false, "nothingSelected", {}, {}};
    for (const std::string& id : ids) {
        const Annotation* a = find(id);
        if (!a) return {false, "notFound", {}, {}};
        if (const std::string reason = refusalFor(*a, false); !reason.empty()) return {false, reason, {}, {}};
    }
    Entry entry{hidden ? EditKind::hide : EditKind::show, {}};
    for (const std::string& id : ids) {
        Annotation* a = findMutable(id);
        if (a->hidden == hidden) continue;
        remember(entry, *a);
        a->hidden = hidden; // a view setting: the storage state does not change
    }
    if (entry.items.empty()) return {false, "noChange", {}, {}};
    return commit(std::move(entry));
}

EditResult AnnotationEditor::duplicate(std::span<const std::string> ids, std::span<const std::string> newIds, double dx,
                                       double dy) {
    if (ids.empty()) return {false, "nothingSelected", {}, {}};
    if (ids.size() != newIds.size()) return {false, "missingId", {}, {}};
    std::unordered_set<std::string> fresh;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const Annotation* a = find(ids[i]);
        if (!a) return {false, "notFound", {}, {}};
        if (const std::string reason = refusalFor(*a, true); !reason.empty()) return {false, reason, {}, {}};
        if (newIds[i].empty() || find(newIds[i]) || !fresh.insert(newIds[i]).second) return {false, "duplicateId", {}, {}};
    }
    Entry entry{EditKind::duplicate, {}};
    const std::string stamp = now();
    for (std::size_t i = 0; i < ids.size(); ++i) {
        Annotation copy = *find(ids[i]);
        copy.id = newIds[i];
        copy.state = StorageState::localOnly;
        copy.pdfRef.clear();
        copy.hidden = false;
        copy.created = stamp;
        copy.modified = stamp;
        static_cast<void>(annotations::translate(copy, dx, dy));
        Snapshot snapshot;
        snapshot.position = items_.size();
        entry.items.emplace_back(copy.id, std::move(snapshot));
        items_.push_back(std::move(copy));
    }
    return commit(std::move(entry));
}

EditResult AnnotationEditor::erase(std::uint32_t page, std::span<const Point> path, double radius, PageSize size,
                                   bool partial) {
    if (path.empty() || !(radius > 0)) return {false, "noChange", {}, {}};
    Entry entry{EditKind::erase, {}};
    std::vector<std::string> gone;
    for (Annotation& a : items_) {
        if (a.page != page || a.kind != Kind::ink || a.hidden || !refusalFor(a, true).empty()) continue;
        if (!touchedBy(a, path, radius, size)) continue;
        if (partial) {
            std::vector<Stroke> kept = eraseAlong(a.strokes, path, radius, size);
            if (kept == a.strokes) continue;
            remember(entry, a);
            if (kept.empty()) {
                gone.push_back(a.id);
            } else {
                a.strokes = std::move(kept);
                markEdited(a);
            }
        } else {
            remember(entry, a);
            gone.push_back(a.id);
        }
    }
    for (const std::string& id : gone) {
        Annotation* a = findMutable(id);
        if (a->pdfRef.empty()) {
            items_.erase(items_.begin() + (a - items_.data()));
        } else {
            a->state = StorageState::locallyHidden;
            a->modified = now();
        }
    }
    if (entry.items.empty()) return {false, "noChange", {}, {}};
    return commit(std::move(entry));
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
    if (undo_.empty()) return {false, "nothingToUndo", {}, {}};
    Entry entry = std::move(undo_.back());
    undo_.pop_back();
    EditResult result = apply(entry, false);
    redo_.push_back(std::move(entry));
    return result;
}

EditResult AnnotationEditor::redo() {
    if (redo_.empty()) return {false, "nothingToRedo", {}, {}};
    Entry entry = std::move(redo_.back());
    redo_.pop_back();
    EditResult result = apply(entry, true);
    undo_.push_back(std::move(entry));
    return result;
}

void AnnotationEditor::reset(std::vector<Annotation> annotations) {
    items_ = std::move(annotations);
    undo_.clear();
    redo_.clear();
}

} // namespace atlas::annotations
