#pragma once

// N6.1 editing engine for one document's annotations, with undo and redo
// (pure C++; no Qt, SQL or engine types). Same shape as BookmarkEditor: a
// command changes the in-memory set at once, so the page redraws immediately,
// and returns the change for the caller to store on a worker thread. Drawing
// never waits for the store, so several changes may be on their way at once: the
// caller writes them in sequence order and calls confirm() for each. If a write
// fails it writes unstored() instead, or loads the document again.
//
// Rules (DATA_AND_SAFETY.md): editing an annotation that is in the PDF makes it
// LocalOverride, and putting it back the way the PDF has it makes it Embedded
// again; deleting it marks it LocallyHidden, so the next save removes it from the
// PDF and undo can bring it back; Atlas's own annotations are removed outright.
// Read-only PDF types can be hidden or deleted, not edited.
// Conflicts must be resolved before an edit. Show/hide never deletes.

#include "core/annotations/Annotation.h"
#include "core/annotations/InkGeometry.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace atlas::annotations {

struct AnnotationChange final {
    std::vector<Annotation> upserts;
    std::vector<std::string> removals; // Atlas-only annotations removed for good
    // IDs among the upserts that this editor removed before. The store may have a
    // tombstone for them, and may bring them back.
    std::vector<std::string> restores;
    std::uint64_t sequence{}; // for confirm(); 0 when there is nothing to store
    [[nodiscard]] bool empty() const { return upserts.empty() && removals.empty(); }
};

enum class EditKind : std::uint8_t {
    add,
    remove,
    restore,
    move,
    resize,
    rotate,
    group,
    ungroup,
    combine,
    review,
    lock,
    style,
    contents,
    hide,
    show,
    erase,
    duplicate,
    paste,
    importFile,
    revert,
};

[[nodiscard]] std::string_view editKindName(EditKind kind);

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
    std::optional<std::uint32_t> fill;          // 0 for none
    std::optional<std::vector<float>> dash;     // empty: unbroken
    std::optional<std::uint32_t> frame;         // 0: the colour of the words
    std::optional<float> cloud;                 // 0 for none
    std::optional<LineEnd> fromEnd;
    std::optional<LineEnd> toEnd;
    std::optional<std::string> icon;            // of a note
};

// New words, box, size or look for typed text.
struct TextEdit final {
    std::string id;
    std::string contents;
    Rect box;
    float fontSize{};
    TextLook look;
};

enum class Align : std::uint8_t { left, center, right, top, middle, bottom, both }; // both: center and middle
enum class SameSize : std::uint8_t { width, height, both };

// A document's annotations as the store has them.
struct StoredAnnotations final {
    std::vector<Annotation> annotations; // in any order: `order` places each on its page
    // The PDF's version, under the same ID, of annotations changed or deleted in
    // Atlas. Embedded ones are their own.
    std::vector<Annotation> pdfVersions;
    std::string sourceRevision; // revision stamp of the PDF they were read from
    std::int64_t revision{};    // the store's revision
};

struct Rejection final {
    std::size_t index{}; // in `annotations`, or in `pdfVersions` when inPdfVersions
    bool inPdfVersions{false};
    std::string id;
    std::string reason; // a validate() reason, "duplicateId", "duplicateOrder", "missingSource", ...
};

struct LoadResult final {
    bool ok{false};
    std::vector<Rejection> rejected;
};

// What a save writes into the PDF, copied so a worker thread can use it while
// editing goes on. Lists are by page, then drawing order.
struct SaveSnapshot final {
    std::string documentId;
    std::int64_t revision{};
    std::string sourceRevision; // the PDF must still be this one
    std::vector<Annotation> creations; // LocalOnly and PendingEmbed
    std::vector<Annotation> overrides;
    std::vector<Annotation> deletions;
    std::vector<Annotation> answered; // unchanged ones of the PDF that a new reply answers or a group is named after
    std::string refusal; // empty when a save may go ahead
};

class AnnotationEditor final {
public:
    static constexpr std::size_t maxHistory = 500;
    static constexpr std::size_t maxContentsBytes = 64 * 1024;
    static constexpr std::size_t maxDetailBytes = 1024; // an author or a subject given in Atlas
    static constexpr std::int64_t maxOrder = std::int64_t{1} << 53; // of a loaded annotation

    explicit AnnotationEditor(std::string documentId) : documentId_{std::move(documentId)} {}

    // Replaces everything and clears history and unstored changes. If anything is
    // wrong it lists every problem and keeps what it had.
    [[nodiscard]] LoadResult load(StoredAnnotations stored);

    [[nodiscard]] const std::string& documentId() const noexcept { return documentId_; }
    [[nodiscard]] std::size_t size() const noexcept { return items_.size(); }
    [[nodiscard]] const Annotation* find(std::string_view id) const;
    // The PDF's own version of an annotation changed or deleted in Atlas, if any.
    [[nodiscard]] const Annotation* pdfVersion(std::string_view id) const;
    // By page, then drawing order; deleted (LocallyHidden) ones are left out unless asked.
    [[nodiscard]] std::vector<const Annotation*> all(bool includeDeleted = false) const;
    [[nodiscard]] std::vector<const Annotation*> onPage(std::uint32_t page) const;
    [[nodiscard]] std::vector<const Annotation*> onPageWithDeleted(std::uint32_t page) const;
    // The topmost visible annotation at a point, if any.
    [[nodiscard]] const Annotation* at(std::uint32_t page, Point point, PageSize size, double slop) const;

    // Timestamp source for `created`/`modified` (ISO 8601 UTC). Empty by default.
    void setClock(std::function<std::string()> clock) { clock_ = std::move(clock); }

    // IDs of new annotations must never have been used in this document.
    EditResult add(Annotation annotation);
    // One more stroke for an ink annotation (strokes drawn close together in time).
    EditResult addStroke(std::string_view id, Stroke stroke);
    EditResult remove(std::span<const std::string> ids); // with every reply to them
    // Brings back annotations of the PDF that wait to be removed from it.
    EditResult restore(std::span<const std::string> ids);
    // Everything as the PDF has it: Atlas's own comments go, the PDF's are as they were. One undo step.
    EditResult revert();
    EditResult translate(std::span<const std::string> ids, double dx, double dy);
    EditResult scale(std::span<const std::string> ids, const Rect& from, const Rect& to);
    // Turned together round the middle of them all, in degrees clockwise, and kept on the page.
    EditResult rotate(std::span<const std::string> ids, double degrees, PageSize page);
    // One point of a line, a polygon, a polyline or a callout (gripsOf).
    EditResult movePoint(std::string_view id, std::size_t index, Point to);
    // Along the edge or the middle of the last one chosen; onPage: along the page's.
    EditResult align(std::span<const std::string> ids, Align how, bool onPage = false);
    // Even gaps between three or more; the outer two stay.
    EditResult distribute(std::span<const std::string> ids, bool down);
    // As large as the last one chosen.
    EditResult matchSize(std::span<const std::string> ids, SameSize what);
    // Several pencil drawings of one page as one, with the look of the lowest and the words of all.
    EditResult combine(std::span<const std::string> ids);
    // Chosen, moved and deleted together from now on; groups among them become one.
    EditResult group(std::span<const std::string> ids);
    EditResult ungroup(std::span<const std::string> ids);
    // Other words for a mark on text, or another way of marking the same ones.
    // `caret`: where the mark for new words goes with them.
    EditResult setQuads(std::string_view id, std::vector<Quad> quads, const std::optional<Rect>& caret = {});
    EditResult setMarkup(std::span<const std::string> ids, Kind kind);
    // Locked ones refuse everything but this, hiding and replies ("locked").
    EditResult setLocked(std::span<const std::string> ids, bool locked);
    EditResult setStyle(std::span<const std::string> ids, const Style& style);
    EditResult setContents(std::string_view id, std::string contents);
    // What a reviewer says of them. For locked and read-only ones too: the comment stays as it is.
    EditResult setStatus(std::span<const std::string> ids, std::string_view status, const std::string& by);
    EditResult setChecked(std::span<const std::string> ids, bool checked, const std::string& by);
    // Who wrote them and what they are about; nothing for what stays.
    EditResult setDetails(std::span<const std::string> ids, const std::optional<std::string>& author, const std::optional<std::string>& subject);
    // Typed text on the page: its words, box and size as one step.
    EditResult setText(std::span<const TextEdit> edits); // one step
    EditResult setHidden(std::span<const std::string> ids, bool hidden);
    // Adds a clipboard's annotations as Atlas's own, in the given drawing order,
    // moved together by (dx, dy). The caller sets their new IDs and page. All or none.
    EditResult paste(std::vector<Annotation> annotations, double dx, double dy);
    // Comments out of a file, as Atlas's own: they keep their place, author and dates,
    // and a reply its comment. `reviews`: what the file says of comments that are here
    // already, by their IDs here. All or none, one undo step.
    EditResult importAll(std::vector<Annotation> annotations, const std::vector<std::pair<std::string, Review>>& reviews = {});
    // Copies with new IDs (given by the caller), moved together by (dx, dy).
    EditResult duplicate(std::span<const std::string> ids, std::span<const std::string> newIds, double dx, double dy);
    // Eraser on one page's ink. partial: cut strokes where the eraser passed;
    // otherwise remove every ink annotation it touched. One undo step.
    EditResult erase(std::uint32_t page, std::span<const Point> path, double radius, PageSize size, bool partial);

    // The same eraser, live. Between beginErase and commitErase or cancelErase the
    // annotations show the result so far, and other commands are refused ("busy").
    // extendErase continues from the last position, so a fast drag leaves no gap;
    // its result lists the annotations to redraw and has nothing to store. One undo
    // step on commit.
    EditResult beginErase(std::uint32_t page, double radius, PageSize size, bool partial);
    EditResult extendErase(std::span<const Point> path);
    EditResult commitErase();
    void cancelErase();
    [[nodiscard]] bool isErasing() const noexcept { return gesture_.has_value(); }

    [[nodiscard]] bool canUndo() const noexcept { return !undo_.empty() && !gesture_; }
    [[nodiscard]] bool canRedo() const noexcept { return !redo_.empty() && !gesture_; }
    [[nodiscard]] std::optional<EditKind> undoKind() const;
    [[nodiscard]] std::optional<EditKind> redoKind() const;
    // When the next step to undo or redo was made (core/EditStamp.h); 0 without one.
    // Makes the steps done after the one with this stamp a single step.
    void joinSteps(std::uint64_t after);
    [[nodiscard]] const std::string& sourceRevision() const { return sourceRevision_; }
    [[nodiscard]] std::uint64_t undoStamp() const noexcept { return canUndo() ? undo_.back().stamp : 0; }
    [[nodiscard]] std::uint64_t redoStamp() const noexcept { return canRedo() ? redo_.back().stamp : 0; }
    // It and the others of its group in drawing order; only itself when it is in none.
    [[nodiscard]] std::vector<std::string> groupOf(std::string_view id) const;
    // Every reply to it, and to those, deleted ones left out.
    [[nodiscard]] std::vector<const Annotation*> repliesTo(std::string_view id) const;
    [[nodiscard]] std::vector<const Annotation*> repliesTo(std::unordered_set<std::string_view> thread) const; // to any of these, without them
    EditResult undo();
    // Undoes the last command and forgets it, so there is nothing to redo: a drag
    // that goes on from where it began, or was given up.
    EditResult takeBack();
    EditResult redo();

    // The store's revision that holds every change up to the last confirmed one.
    [[nodiscard]] std::int64_t revision() const noexcept { return revision_; }
    [[nodiscard]] bool hasUnstored() const noexcept { return !unstored_.empty(); }
    // Every change up to `sequence` is stored, and the store is at `newRevision`.
    // False, and nothing changes, for a sequence that was already confirmed, was
    // never given out or belongs to an earlier load, or for an older revision.
    bool confirm(std::uint64_t sequence, std::int64_t newRevision);
    // Everything not yet confirmed as one change, to write again after a failure.
    [[nodiscard]] AnnotationChange unstored() const;
    // Refusals: "busy" (erasing), "notStored" (changes not confirmed yet),
    // "resolveFirst" (a conflict).
    [[nodiscard]] SaveSnapshot saveSnapshot() const;

private:
    using Key = std::pair<std::uint32_t, std::int64_t>; // page, drawing order
    struct Snapshot final {
        std::optional<Annotation> before; // absent: did not exist
        std::optional<Annotation> after;  // absent: removed for good
    };
    struct Entry final {
        EditKind kind{EditKind::add};
        std::vector<std::pair<std::string, Snapshot>> items;
        std::uint64_t stamp{};
    };

    struct Gesture final {
        std::uint32_t page{};
        double radius{};
        PageSize size{};
        bool partial{};
        std::optional<Point> last;
        std::map<std::string, Annotation> before; // what it touched, as it was
    };

    [[nodiscard]] std::string refusalFor(const Annotation& annotation, bool editing) const;
    // Looks up a selection, each ID once. Returns "" or the refusal reason.
    [[nodiscard]] std::string select(std::span<const std::string> ids, bool editing,
                                     std::vector<const Annotation*>& found) const;
    [[nodiscard]] bool isUsedId(const std::string& id) const;
    void put(Annotation annotation);
    void drop(const std::string& id);
    // Puts an edited version in place, with its new time stamp and storage state.
    void change(const Annotation& current, Annotation changed);
    // Deletes: Atlas's own for good, the PDF's until the next save.
    void takeOut(const Annotation& annotation);
    // A group counts as one, and there must be `least`.
    EditResult place(std::span<const std::string> ids, std::size_t least, const std::function<void(std::vector<Rect>&)>& arrange);
    // Records and changes, unless nothing would be different.
    void edit(Entry& entry, const Annotation& current, Annotation changed);
    EditResult insertNew(EditKind kind, std::vector<Annotation> annotations, double dx, double dy,
                         const std::vector<std::pair<std::string, Review>>& reviews = {});
    // For what is said beside a comment, whatever its kind or lock.
    EditResult setBeside(EditKind kind, std::span<const std::string> ids, const std::function<void(Annotation&)>& change);
    EditResult commit(Entry entry);
    // After some of a group are gone: another gives the group its name, and one alone is in none.
    void mendGroups(Entry& entry);
    EditResult apply(const Entry& entry, bool forward);
    // Numbers a change to these IDs and returns it for the store.
    AnnotationChange record(const std::vector<std::string>& ids);
    [[nodiscard]] AnnotationChange describe(const std::vector<std::string>& ids) const;
    [[nodiscard]] std::string now() const { return clock_ ? clock_() : std::string{}; }

    std::string documentId_;
    std::string sourceRevision_;
    std::map<Key, Annotation> items_;
    std::unordered_map<std::string, Key> keys_;
    std::unordered_map<std::string, Annotation> pdfVersions_;
    std::int64_t nextOrder_{};
    std::vector<Entry> undo_;
    std::vector<Entry> redo_;
    std::vector<Entry> givenUp_; // what could be redone before the last change, for takeBack
    std::optional<Gesture> gesture_;
    std::int64_t revision_{};
    std::uint64_t sequence_{};  // last one given out
    std::uint64_t confirmed_{}; // last one stored
    std::unordered_map<std::string, std::uint64_t> unstored_; // ID -> its last change
    std::unordered_set<std::string> tombstones_; // removed here, and not known to be back in the store
    std::function<std::string()> clock_;
};

// Geometry must be finite and on the page (a little outside is allowed for
// strokes that run off the edge). Returns "" or the refusal reason.
[[nodiscard]] std::string validate(const Annotation& annotation);

} // namespace atlas::annotations
