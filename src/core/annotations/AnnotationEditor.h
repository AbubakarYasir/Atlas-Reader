#pragma once

// N6.1 editing engine for one document's annotations, with undo and redo
// (pure C++; no Qt, SQL or engine types). Same shape as BookmarkEditor: a
// command changes the in-memory set at once, so the page redraws immediately,
// and returns the change for the caller to store on a worker thread.
//
// Rules (DATA_AND_SAFETY.md): editing an annotation that is in the PDF makes it
// LocalOverride; deleting it marks it LocallyHidden, so the next save removes
// it from the PDF and undo can bring it back; Atlas's own annotations are
// removed outright. Read-only PDF types can be hidden or deleted, not edited.
// Conflicts must be resolved before an edit. Show/hide never deletes.

#include "core/annotations/Annotation.h"
#include "core/annotations/InkGeometry.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace atlas::annotations {

struct AnnotationChange final {
    std::vector<Annotation> upserts;
    std::vector<std::string> removals; // Atlas-only annotations removed for good
    [[nodiscard]] bool empty() const { return upserts.empty() && removals.empty(); }
};

enum class EditKind : std::uint8_t { add, remove, move, resize, style, contents, hide, show, erase, duplicate };

struct EditResult final {
    bool ok{false};
    std::string reason; // stable machine name when refused ("readOnly", "resolveFirst", …)
    AnnotationChange change;
    std::vector<std::string> ids; // the annotations the command created or changed
};

struct Style final {
    std::optional<std::uint32_t> color;
    std::optional<float> opacity;
    std::optional<float> width;
};

class AnnotationEditor final {
public:
    static constexpr std::size_t maxHistory = 500;
    static constexpr std::size_t maxContentsBytes = 64 * 1024;
    static constexpr std::size_t maxPointsPerAnnotation = 100'000;

    AnnotationEditor(std::string documentId, std::vector<Annotation> annotations);

    [[nodiscard]] const std::string& documentId() const noexcept { return documentId_; }
    [[nodiscard]] std::size_t size() const noexcept { return items_.size(); }
    [[nodiscard]] const Annotation* find(std::string_view id) const;
    // In creation order; deleted (LocallyHidden) ones are left out unless asked.
    [[nodiscard]] std::vector<const Annotation*> all(bool includeDeleted = false) const;
    [[nodiscard]] std::vector<const Annotation*> onPage(std::uint32_t page) const;
    // The topmost visible annotation at a point, if any.
    [[nodiscard]] const Annotation* at(std::uint32_t page, Point point, PageSize size, double slop) const;

    // Timestamp source for `created`/`modified` (ISO 8601 UTC). Empty by default.
    void setClock(std::function<std::string()> clock) { clock_ = std::move(clock); }

    EditResult add(Annotation annotation);
    EditResult remove(std::span<const std::string> ids);
    EditResult translate(std::span<const std::string> ids, double dx, double dy);
    EditResult scale(std::span<const std::string> ids, const Rect& from, const Rect& to);
    EditResult setStyle(std::span<const std::string> ids, const Style& style);
    EditResult setContents(std::string_view id, std::string contents);
    EditResult setHidden(std::span<const std::string> ids, bool hidden);
    // Copies with new IDs (given by the caller), moved by (dx, dy).
    EditResult duplicate(std::span<const std::string> ids, std::span<const std::string> newIds, double dx, double dy);
    // Eraser on one page's ink. partial: cut strokes where the eraser passed;
    // otherwise remove every ink annotation it touched. One undo step.
    EditResult erase(std::uint32_t page, std::span<const Point> path, double radius, PageSize size, bool partial);

    [[nodiscard]] bool canUndo() const noexcept { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const noexcept { return !redo_.empty(); }
    [[nodiscard]] std::optional<EditKind> undoKind() const;
    [[nodiscard]] std::optional<EditKind> redoKind() const;
    EditResult undo();
    EditResult redo();
    // Replace everything with a freshly loaded set (clears history).
    void reset(std::vector<Annotation> annotations);

private:
    struct Snapshot final {
        std::optional<Annotation> before; // absent: did not exist
        std::optional<Annotation> after;  // absent: removed for good
        std::size_t position{};           // place in drawing order before the change
    };
    struct Entry final {
        EditKind kind{EditKind::add};
        std::vector<std::pair<std::string, Snapshot>> items;
    };

    [[nodiscard]] Annotation* findMutable(std::string_view id);
    [[nodiscard]] std::string refusalFor(const Annotation& annotation, bool editing) const;
    // Records the item's state before a change (once per command).
    void remember(Entry& entry, const Annotation& annotation) const;
    EditResult commit(Entry entry);
    EditResult apply(const Entry& entry, bool forward);
    void markEdited(Annotation& annotation) const;
    [[nodiscard]] std::string now() const { return clock_ ? clock_() : std::string{}; }

    std::string documentId_;
    std::vector<Annotation> items_;
    std::vector<Entry> undo_;
    std::vector<Entry> redo_;
    std::function<std::string()> clock_;
};

// Geometry must be finite and on the page (a little outside is allowed for
// strokes that run off the edge). Returns "" or the refusal reason.
[[nodiscard]] std::string validate(const Annotation& annotation);

} // namespace atlas::annotations
