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
    require(both.conflicts == 2 && find(both.annotations, id[0])->state == StorageState::conflict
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
        checkInterruptedSave();
        checkTwins();
    } catch (const std::exception& error) {
        std::cerr << "Annotation reconcile test failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "Annotation reconcile: following, local work, interrupted saves and twins passed.\n";
    return 0;
}
