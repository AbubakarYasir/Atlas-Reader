// N6.2: the PDF changed outside Atlas. The PDF is followed where the reader did
// nothing; the reader's work is never lost, and never shown as the PDF's.

#include "core/annotations/AnnotationReconcile.h"

#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

using namespace atlas::annotations;

void require(bool condition, std::string_view message) {
    if (!condition) throw std::runtime_error(std::string{message});
}

Annotation inPdf(int number, double top, std::string text = {}) {
    Annotation a;
    a.kind = Kind::highlight;
    a.state = StorageState::embedded;
    a.order = number;
    a.quads = {quadFromRect({0.1, top, 0.6, top + 0.02})};
    a.contents = std::move(text);
    a.pdfRef = std::to_string(number + 10) + " 0 R";
    return a;
}

int ids = 0;
std::string nextId() { return "new-" + std::to_string(++ids); }

const Annotation* find(const std::vector<Annotation>& list, std::string_view id) {
    for (const auto& a : list) {
        if (a.id == id) return &a;
    }
    return nullptr;
}

// Opens the first reading, lets the reader work, and returns what is stored.
template <typename Work> StoredAnnotations after(const std::vector<Annotation>& reading, Work&& work) {
    auto first = reconcile({}, reading, nextId);
    require(first.added == reading.size() && first.conflicts == 0, "A first reading adds everything.");
    AnnotationEditor editor{"doc"};
    require(editor.load({first.annotations, first.pdfVersions, "rev-1", 1}).ok, "A first reading opens.");
    work(editor, first.annotations);
    StoredAnnotations stored;
    for (const auto* a : editor.all(true)) {
        stored.annotations.push_back(*a);
        const auto* original = find(first.annotations, a->id);
        if (original != nullptr && a->state != StorageState::embedded) stored.pdfVersions.push_back(*original);
    }
    return stored;
}

ReconcileResult again(const StoredAnnotations& stored, const std::vector<Annotation>& reading) {
    auto result = reconcile(stored, reading, nextId);
    AnnotationEditor editor{"doc"};
    const auto loaded = editor.load({result.annotations, result.pdfVersions, "rev-2", 2});
    require(loaded.ok, loaded.ok ? "" : "The result does not open: " + loaded.rejected.front().reason);
    return result;
}

const auto nothing = [](AnnotationEditor&, const std::vector<Annotation>&) {};

void checkFollowing() {
    const std::vector<Annotation> first{inPdf(0, 0.1), inPdf(1, 0.2), inPdf(2, 0.3)};
    const auto stored = after(first, nothing);
    const auto same = again(stored, first);
    require(same.matched == 3 && same.added + same.updated + same.removed + same.conflicts == 0, "Nothing changed.");

    // Another program rewrote the file: new object numbers, rounded values, one
    // changed, one removed, one added.
    auto second = first;
    second[0].pdfRef = "90 0 R";
    second[0].quads[0].topLeft.x += 0.00004;
    second[0].color ^= 0x01000000u;
    second[1] = inPdf(1, 0.2, "now with a note");
    second[2] = inPdf(2, 0.8);
    const auto changed = again(stored, second);
    require(changed.matched == 2 && changed.updated == 1 && changed.removed == 1 && changed.added == 1, "The PDF is followed.");
    const auto* kept = find(changed.annotations, stored.annotations[0].id);
    require(kept != nullptr && kept->pdfRef == "90 0 R", "The same annotation keeps its ID and learns its new place.");
    require(changed.pdfVersions.empty(), "Untouched annotations need no second version.");
}

void checkLocalWork() {
    const std::vector<Annotation> first{inPdf(0, 0.1), inPdf(1, 0.2), inPdf(2, 0.3), inPdf(3, 0.4)};
    std::vector<std::string> id;
    const auto stored = after(first, [&](AnnotationEditor& editor, const std::vector<Annotation>& read) {
        for (const auto& a : read) id.push_back(a.id);
        require(editor.setContents(id[0], "mine").ok && editor.remove(std::vector<std::string>{id[1]}).ok, "Edit and delete.");
        require(editor.setContents(id[2], "also mine").ok, "Second edit.");
        Annotation own = inPdf(9, 0.6);
        own.id = "own";
        own.state = StorageState::localOnly;
        own.pdfRef.clear();
        require(editor.add(own).ok, "Atlas's own.");
        require(editor.setHidden(std::vector<std::string>{id[3]}, true).ok, "Hide one.");
    });

    const auto same = again(stored, first);
    require(find(same.annotations, id[0])->state == StorageState::localOverride && find(same.annotations, id[0])->contents == "mine"
                && find(same.annotations, id[1])->state == StorageState::locallyHidden
                && find(same.annotations, "own")->state == StorageState::localOnly && same.pdfVersions.size() == 3,
            "Reading the same PDF again keeps all local work.");
    require(find(same.annotations, id[3])->hidden, "What is hidden stays hidden.");

    auto second = first;
    second[0].contents = "theirs";
    second[1].contents = "edited after I deleted it";
    second.erase(second.begin() + 2); // the one I also changed
    const auto both = again(stored, second);
    require(both.conflicts == 2 && both.left == 1 && find(both.annotations, id[0])->state == StorageState::conflict
                && find(both.annotations, id[0])->contents == "mine",
            "Two different changes are a conflict, and mine is what shows.");
    require(find(both.pdfVersions, id[0])->contents == "theirs", "The PDF's version is kept beside it.");
    require(find(both.annotations, id[2])->state == StorageState::conflict && find(both.pdfVersions, id[2]) == nullptr,
            "My change to something that left the PDF is not lost.");
    require(both.returned == 1 && find(both.annotations, id[1])->state == StorageState::embedded,
            "A deletion never removes someone's later change.");

    auto agreed = first;
    agreed[0].contents = "mine";
    require(find(again(stored, agreed).annotations, id[0])->state == StorageState::embedded, "The same change on both sides is settled.");

    // The conflict stays until it is decided, and settles when the PDF agrees.
    StoredAnnotations open{both.annotations, both.pdfVersions, "rev-2", 2};
    require(again(open, second).conflicts == 2, "An open conflict stays open.");
    second[0].contents = "mine";
    require(again(open, second).conflicts == 1, "It closes when both agree.");
}

void checkInterruptedSave() {
    const auto stored = after({}, [](AnnotationEditor& editor, const std::vector<Annotation>&) {
        Annotation own = inPdf(0, 0.1, "note");
        own.id = "own";
        own.state = StorageState::localOnly;
        own.pdfRef.clear();
        require(editor.add(own).ok, "Atlas's own.");
    });
    Annotation written = inPdf(0, 0.1, "note");
    written.pdfName = "own";
    const auto result = again(stored, {written});
    require(result.annotations.size() == 1 && result.annotations[0].state == StorageState::embedded && result.added == 0,
            "One already written to the PDF is not shown twice.");
}

Annotation saved(Annotation a, std::string id, std::string when = "2026-12-20T10:00:00Z") {
    a.id = id;
    a.pdfName = std::move(id); // as after a save
    a.modified = std::move(when);
    return a;
}

// One save deletes a comment and adds another: the new one can get the object number, or
// the very place and look, of the one that went.
void checkNumberGivenAgain() {
    for (const bool alike : {false, true}) {
        const Annotation theirs = saved(inPdf(0, 0.1, "gone"), "gone");
        std::string gone;
        const auto stored = after({theirs}, [&](AnnotationEditor& editor, const std::vector<Annotation>& read) {
            gone = read[0].id;
            const std::string chosen[] = {gone};
            require(editor.remove(chosen).ok, "Deleted.");
            Annotation mine = alike ? theirs : inPdf(5, 0.6, "mine");
            mine.id = "mine";
            require(editor.add(mine).ok, "Another is added.");
        });
        Annotation written = *find(stored.annotations, "mine");
        written.pdfName = "mine";
        written.pdfRef = theirs.pdfRef;
        written.id.clear();
        written.state = StorageState::embedded;
        const auto result = again(stored, {written});
        require(result.annotations.size() == 1 && result.annotations[0].id == "mine" && result.annotations[0].state == StorageState::embedded,
                "The new comment is there once, in the PDF, and the deleted one is gone.");
        require(result.removed == 1 && result.pdfVersions.empty(), "Nothing of the deleted one is left.");
    }
}

// A sync program put back an older copy: nothing the reader wrote goes without a word.
void checkOlderCopy() {
    const Annotation theirs = inPdf(0, 0.1, "not Atlas's");
    std::vector<Annotation> now{theirs};
    for (int i = 1; i <= 40; ++i) now.push_back(saved(inPdf(i, 0.1 + 0.02 * i, "mine"), "own-" + std::to_string(i)));
    StoredAnnotations stored;
    stored.annotations = now;
    stored.annotations[0].id = "theirs";
    auto old = again(stored, {theirs});
    require(old.left == 40 && old.conflicts == 40 && old.removed == 0 && old.annotations.size() == 41, "Every one is kept and asks.");
    require(again(stored, {now.begin() + 1, now.end()}).removed == 1, "One that another program wrote follows the PDF.");

    StoredAnnotations kept{old.annotations, old.pdfVersions, "rev-2", 2};
    auto one = resolveConflict(kept, "own-1", ConflictChoice::keepAtlas);
    require(one.ok && !one.dropped && find(one.stored.annotations, "own-1")->state == StorageState::localOnly, "Kept: Atlas's own again.");
    require(resolveConflict(kept, "own-1", ConflictChoice::takePdf).dropped, "Or removed.");
    const auto back = again(one.stored, now);
    require(back.conflicts == 0 && back.added == 0 && back.annotations.size() == 41, "The newer copy returns: all is settled.");

    // The older copy has the comment with earlier words.
    StoredAnnotations edited;
    edited.annotations = {saved(inPdf(0, 0.1, "the long version"), "own", "2026-12-21T10:00:00Z")};
    const auto shorter = again(edited, {saved(inPdf(0, 0.1, "short"), "own", "2026-12-20T10:00:00Z")});
    require(shorter.conflicts == 1 && find(shorter.annotations, "own")->contents == "the long version"
                && find(shorter.pdfVersions, "own")->contents == "short", "Older words never replace newer ones.");
    const auto newer = again(edited, {saved(inPdf(0, 0.1, "longer still"), "own", "2026-12-22T10:00:00Z")});
    require(newer.updated == 1 && find(newer.annotations, "own")->contents == "longer still", "A later edit is followed.");

    // A status and a tick leave the comment's own date alone, and are not lost either.
    StoredAnnotations judged;
    judged.annotations = {saved(inPdf(0, 0.1, "words"), "own", "2026-12-20T10:00:00Z")};
    const std::vector<Annotation> before = judged.annotations;
    judged.annotations[0].review = {"accepted", "Omar", "2026-12-21T10:00:00Z", true, "Omar", "2026-12-21T10:00:00Z"};
    const auto unheard = again(judged, before);
    require(unheard.conflicts == 1 && find(unheard.annotations, "own")->review.status == "accepted", "An older copy does not take a status away.");
    std::vector<Annotation> after{judged.annotations};
    after[0].review.status = "rejected";
    after[0].review.statusAt = "2026-12-22T10:00:00Z";
    const auto heard = again(judged, after);
    require(heard.conflicts == 0 && find(heard.annotations, "own")->review.status == "rejected", "A later status is followed.");
}

// Books read before Atlas knew of the pictures of notes: learning them is no change of the PDF.
void checkNamedPictures() {
    Annotation old;
    old.id = "n";
    old.kind = Kind::note;
    old.rect = {0.1, 0.1, 0.13, 0.13};
    Annotation read = old;
    read.text.icon = "Help";
    require(sameLook(old, read), "Not known is not another.");
    old.text.icon = "Key";
    require(!sameLook(old, read), "Another picture is another look.");
}

// Someone deleted the comment I answered.
void checkLostParent() {
    std::string parent;
    const auto stored = after({inPdf(0, 0.1, "question"), inPdf(1, 0.3)}, [&](AnnotationEditor& editor, const std::vector<Annotation>& read) {
        parent = read[0].id;
        Annotation answer;
        answer.id = "answer";
        answer.kind = Kind::note;
        answer.rect = {0.1, 0.1, 0.13, 0.13};
        answer.contents = "my answer";
        answer.replyTo = parent;
        require(editor.add(answer).ok, "Reply.");
    });
    const auto alone = again(stored, {inPdf(1, 0.3)});
    const auto* note = find(alone.annotations, "answer");
    require(note != nullptr && note->replyTo.empty() && note->contents == "my answer" && note->state == StorageState::localOnly,
            "The reply stays, as a note.");
    StoredAnnotations asked = stored;
    for (auto& a : asked.annotations) {
        if (a.id == parent) a.state = StorageState::conflict;
    }
    const auto dropped = resolveConflict(asked, parent, ConflictChoice::takePdf);
    require(dropped.dropped && find(dropped.stored.annotations, "answer")->replyTo.empty(), "The same when the reader lets the comment go.");
}

Annotation onPage(Annotation a, std::uint32_t page) {
    a.page = page;
    return a;
}

// Another program put a page in front, or took one out.
void checkMovedPages() {
    std::vector<Annotation> first;
    for (std::uint32_t page = 0; page < 6; page += 2) first.push_back(onPage(inPdf(static_cast<int>(page), 0.1 + 0.05 * page, "p"), page));
    first[1].pdfName = "named";
    std::string changed, deleted;
    const auto stored = after(first, [&](AnnotationEditor& editor, const std::vector<Annotation>& read) {
        changed = read[1].id;
        deleted = read[2].id;
        require(editor.setContents(changed, "mine").ok && editor.remove(std::vector<std::string>{deleted}).ok, "Change and delete.");
        for (const std::uint32_t page : {2u, 3u, 5u}) {
            Annotation own = onPage(inPdf(20 + static_cast<int>(page), 0.6), page);
            own.id = "own-" + std::to_string(page);
            own.state = StorageState::localOnly;
            own.pdfRef.clear();
            require(editor.add(own).ok, "Atlas's own.");
        }
    });
    auto second = first;
    for (auto& a : second) {
        a.page += 1;
        a.pdfRef = std::to_string(a.order + 50) + " 0 R";
    }
    const auto pages = [&](const std::vector<Annotation>& reading, PageCounts count) {
        auto result = reconcile(stored, reading, nextId, count);
        AnnotationEditor editor{"doc"};
        const auto loaded = editor.load({result.annotations, result.pdfVersions, "rev-2", 2});
        require(loaded.ok, loaded.ok ? "" : "The result does not open: " + loaded.rejected.front().reason);
        return result;
    };
    const auto front = pages(second, {6, 7});
    require(front.added == 0 && front.removed == 0 && front.conflicts == 0 && front.unplaced == 0, "Every comment is found on its new page.");
    require(find(front.annotations, changed)->page == 3 && find(front.annotations, changed)->contents == "mine"
                && find(front.annotations, changed)->state == StorageState::localOverride, "A change goes with it.");
    require(find(front.annotations, deleted)->state == StorageState::locallyHidden, "A deletion is remembered.");
    require(find(front.annotations, "own-2")->page == 3 && find(front.annotations, "own-3")->page == 4 && find(front.annotations, "own-5")->page == 6,
            "Atlas's own move with their page.");

    // One page less, and nothing on the pages says which: say so, and stay inside the book.
    StoredAnnotations bare;
    for (const auto& a : stored.annotations) {
        if (a.state == StorageState::localOnly) bare.annotations.push_back(a);
    }
    const auto unknown = reconcile(bare, {}, nextId, {6, 5});
    require(unknown.unplaced == 3 && find(unknown.annotations, "own-5")->page == 4, "A guess is told, and no comment is left outside the book.");

    // The page count is the same: one comment was taken to another page, the others stay.
    auto carried = first;
    carried[1].page = 4;
    const auto moved = pages(carried, {6, 6});
    require(moved.conflicts == 0 && moved.added == 0 && find(moved.annotations, changed)->page == 4 && find(moved.annotations, "own-2")->page == 2,
            "Only what was moved is moved.");
}

void checkTwins() {
    // Two that look the same and were renumbered: never guess, never lose work.
    const std::vector<Annotation> first{inPdf(0, 0.1), inPdf(1, 0.1)};
    std::string edited;
    const auto stored = after(first, [&](AnnotationEditor& editor, const std::vector<Annotation>& read) {
        edited = read[1].id;
        require(editor.setContents(edited, "mine").ok, "Edit one twin.");
    });
    auto second = first;
    second[0].pdfRef = "70 0 R";
    second[1].pdfRef = "71 0 R";
    const auto result = again(stored, second);
    const auto* mine = find(result.annotations, edited);
    require(mine != nullptr && mine->contents == "mine" && mine->state == StorageState::conflict, "The edited twin asks.");
}

} // namespace

int main() {
    try {
        checkFollowing();
        checkLocalWork();
        checkNamedPictures();
        checkInterruptedSave();
        checkTwins();
        checkNumberGivenAgain();
        checkOlderCopy();
        checkLostParent();
        checkMovedPages();
    } catch (const std::exception& error) {
        std::cerr << "Annotation reconcile test failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "Annotation reconcile: following, local work, interrupted saves and twins passed.\n";
    return 0;
}
