// N6.2: the annotation repository on a real profile database. Exact geometry and
// text, the editor and the store agreeing over a whole editing session, the "no
// false Embedded" and "no lost work" rules, tombstones, two windows, and a crash
// inside a write transaction (this executable runs itself as a child for that).

#include "app/annotations/SqliteAnnotationStore.h"
#include "app/index/SqliteLibraryIndex.h"
#include "core/annotations/GeometryCodec.h"
#include "RandomEdits.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

using namespace atlas::annotations;
namespace fs = std::filesystem;

fs::path selfPath;

void require(bool condition, std::string_view message) {
    if (!condition) throw std::runtime_error(std::string{message});
}

template <typename Action> void requireRefusal(Action&& action, std::string_view reason) {
    try {
        action();
    } catch (const StoreRuleViolation& refused) {
        require(refused.reason() == reason, "Expected refusal " + std::string{reason} + ", got " + refused.reason());
        return;
    }
    throw std::runtime_error("Expected refusal " + std::string{reason} + ", but the change was stored.");
}

class TemporaryDirectory final {
public:
    TemporaryDirectory() {
        static std::atomic<std::uint64_t> sequence{};
        for (int attempt = 0; attempt < 100; ++attempt) {
            const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
            path_ = fs::temp_directory_path() /
                    ("atlas-annotations-" + std::to_string(nonce) + "-" + std::to_string(sequence++));
            std::error_code error;
            if (fs::create_directory(path_, error)) return;
        }
        throw std::runtime_error("Could not reserve a unique test directory.");
    }
    ~TemporaryDirectory() {
        std::error_code ignored;
        fs::remove_all(path_, ignored);
    }
    [[nodiscard]] const fs::path& path() const { return path_; }

private:
    fs::path path_;
};

fs::path makeProfile(const TemporaryDirectory& temporary) {
    const auto database = temporary.path() / "profile.sqlite3";
    atlas::index::SqliteLibraryIndex index{database};
    index.registerRoot({"root", temporary.path() / "books", atlas::index::LibraryRootAvailability::available, 0,
                        std::nullopt, 0});
    for (const auto* id : {"doc", "other"}) {
        index.upsertRecord({id, temporary.path() / "books" / (std::string{id} + ".pdf"), id, "",
                            atlas::document::Availability::available},
                           "root");
    }
    return database;
}

Annotation ink(std::string id, double x = 0.1) {
    Annotation a;
    a.id = std::move(id);
    a.kind = Kind::ink;
    a.strokes = {{{{x, 0.1}, {x + 1.0 / 3.0, 0.2}, {x + 0.1, 0.3}}, {0.25f, 0.5f, 1.0f}}, {{{x, 0.5}}, {}}};
    a.contents = "حاشیہ ہ\u200C ٱلله\nline 2";
    a.author = "أبو بكر";
    a.subject = "باب";
    a.review = {"deferred", "سعيد", "2026-12-22T08:00:00Z", true, "Sara", "2026-12-22T09:00:00Z"};
    return a;
}

Annotation dashedBox(std::string id) {
    Annotation a;
    a.id = std::move(id);
    a.kind = Kind::rectangle;
    a.rect = {0.1, 0.1, 0.4, 0.4};
    a.fill = 0xFFED00FFu;
    a.dash = {4.0f, 2.5f, 1.0f / 3.0f, 2.0f};
    a.turn = 33.0f;
    a.aspect = 0.7f;
    return a;
}

Annotation fromPdf(std::string id, std::int64_t order) {
    Annotation a;
    a.id = std::move(id);
    a.kind = Kind::highlight;
    a.state = StorageState::embedded;
    a.order = order;
    a.quads = {quadFromRect({0.1, 0.1, 0.7, 0.15}), quadFromRect({0.1, 0.16, 1.0 / 3.0, 0.2})};
    a.color = 0xFFEE00FFu;
    a.opacity = 0.4f;
    a.modified = "2026-01-02T03:04:05Z";
    if (order % 2 == 0) a.pdfRef = std::to_string(order + 10) + " 0 R";
    else a.pdfIndex = static_cast<std::uint32_t>(order);
    return a;
}

const SourceStamp firstReading{"rev-1", "0011aabb", 12};

void checkCodec() {
    const Annotation original = ink("a");
    Annotation back;
    const std::string bytes = encodeGeometry(original);
    require(decodeGeometry(bytes, back) && back.strokes == original.strokes, "Strokes come back bit for bit.");
    const Annotation marked = fromPdf("b", 0);
    require(decodeGeometry(encodeGeometry(marked), back) && back.quads == marked.quads && back.strokes.empty(),
            "Quads come back bit for bit.");

    Annotation untouched = original;
    for (std::size_t size = 0; size < bytes.size(); ++size) {
        require(!decodeGeometry(std::string_view{bytes}.substr(0, size), untouched), "Cut-off geometry is refused.");
    }
    require(!decodeGeometry(bytes + "x", untouched), "Extra bytes are refused.");
    std::string huge = bytes;
    huge[3] = huge[4] = huge[5] = huge[6] = '\xFF';
    require(!decodeGeometry(huge, untouched), "A count larger than the data is refused before anything is reserved.");
    Annotation notANumber = original;
    notANumber.rect.left = std::numeric_limits<double>::quiet_NaN();
    require(!decodeGeometry(encodeGeometry(notANumber), untouched), "Values that are not numbers are refused.");
    require(untouched == original, "A refused reading changes nothing.");
}

// Whatever the editor does, the store reloads to exactly what the editor shows.
void checkSessionRoundTrip() {
    TemporaryDirectory temporary;
    const auto database = makeProfile(temporary);
    SqliteAnnotationStore store{database};
    require(store.load("doc").stored.revision == 0, "A new document has nothing stored.");
    auto revision = store.replace("doc", 0, {{fromPdf("p0", 0), fromPdf("p1", 1), fromPdf("p2", 2)}, {}, firstReading});

    AnnotationEditor editor{"doc"};
    int minute = 0;
    editor.setClock([&minute] { return "2026-12-22T00:" + std::to_string(10 + minute++) + ":00Z"; });
    require(editor.load(store.load("doc").stored).ok, "The editor opens what the store kept.");
    require(store.load("doc").source == firstReading, "The PDF's identity is kept.");

    const auto keep = [&](const EditResult& result) {
        require(result.ok, "Edit refused: " + result.reason);
        revision = store.apply("doc", revision, result.change);
        require(editor.confirm(result.change.sequence, revision), "The editor accepts the stored revision.");
        AnnotationEditor reopened{"doc"};
        const auto loaded = reopened.load(store.load("doc").stored);
        require(loaded.ok, "A stored set always opens.");
        const auto before = editor.all(true);
        const auto after = reopened.all(true);
        require(before.size() == after.size(), "The store has the same annotations as the editor.");
        for (std::size_t i = 0; i < before.size(); ++i) {
            require(*before[i] == *after[i], "Annotation " + before[i]->id + " differs after reopening.");
        }
    };
    const std::vector<std::string> p0{"p0"};
    const std::vector<std::string> p1{"p1"};
    const std::vector<std::string> drawn{"mine"};
    keep(editor.add(ink("mine")));
    keep(editor.add(dashedBox("box")));
    keep(editor.setStyle(p0, {0x112233FFu, 0.5f, std::nullopt, std::nullopt, std::nullopt}));
    require(editor.find("p0")->state == StorageState::localOverride, "A changed PDF annotation is an override.");
    keep(editor.remove(p1));
    keep(editor.setHidden(drawn, true));
    keep(editor.remove(drawn));
    require(store.documentsWithLocalWork() == std::vector<std::string>{"doc"}, "Changed documents are listed.");
    while (editor.canUndo()) keep(editor.undo());
    require(editor.find("p0")->state == StorageState::embedded && store.load("doc").stored.pdfVersions.empty(),
            "Undoing everything leaves only what the PDF has.");
    require(store.documentsWithLocalWork().empty(), "Nothing local is left.");
    while (editor.canRedo()) keep(editor.redo());
    require(store.load("doc").stored.pdfVersions.size() == 2, "The PDF's versions of changed annotations are kept.");
    require(store.load("other").stored.annotations.empty(), "Another document is not touched.");

    // Undo still finds the PDF's version after a restart.
    AnnotationEditor later{"doc"};
    require(later.load(store.load("doc").stored).ok, "The document opens again.");
    const auto restored = later.restore(p1);
    require(restored.ok && later.find("p1")->state == StorageState::embedded, "A deleted PDF annotation can come back.");
    revision = store.apply("doc", revision, restored.change);
}

void checkRules() {
    TemporaryDirectory temporary;
    const auto database = makeProfile(temporary);
    SqliteAnnotationStore store{database};
    auto revision = store.replace("doc", 0, {{fromPdf("p0", 0), fromPdf("p1", 1)}, {}, firstReading});
    const auto apply = [&](AnnotationChange change) { revision = store.apply("doc", revision, change); };
    const auto one = [](Annotation a) { return AnnotationChange{{std::move(a)}, {}, {}, 1}; };

    Annotation moved = fromPdf("p0", 0);
    moved.color = 0x000000FFu;
    requireRefusal([&] { apply(one(moved)); }, "falseEmbedded");
    requireRefusal([&] { apply({{}, {"p0"}, {}, 1}); }, "sourceMustBeHidden");
    requireRefusal([&] { apply(one(fromPdf("new", 5))); }, "unknownAnnotation");
    moved.state = StorageState::localOverride;
    moved.pdfRef = "99 0 R";
    requireRefusal([&] { apply(one(moved)); }, "sourceChanged");
    Annotation clash = ink("mine");
    clash.order = 1;
    requireRefusal([&] { apply(one(clash)); }, "duplicateOrder");
    Annotation broken = ink("mine");
    broken.strokes.clear();
    requireRefusal([&] { apply(one(broken)); }, "empty");
    require(store.load("doc").stored.revision == revision && store.load("doc").stored.annotations.size() == 2,
            "A refused change stores nothing.");

    clash.order = 7;
    apply(one(clash));
    apply({{}, {"mine", "neverStored"}, {}, 1});
    requireRefusal([&] { apply(one(clash)); }, "retiredId");
    apply({{clash}, {}, {"mine"}, 1});

    // A highlight can become an underline and is the same comment; a circle cannot.
    Annotation mark;
    mark.id = "mark";
    mark.kind = Kind::highlight;
    mark.order = 8;
    mark.quads = {quadFromRect({0.1, 0.1, 0.4, 0.12})};
    apply(one(mark));
    mark.kind = Kind::underline;
    apply(one(mark));
    require(std::ranges::any_of(store.load("doc").stored.annotations, [](const Annotation& a) { return a.kind == Kind::underline; }), "Changed.");
    Annotation other = ink("mark");
    other.order = 8;
    requireRefusal([&] { apply(one(other)); }, "kindOrPageChanged");
    apply({{}, {"mark"}, {}, 1});

    bool conflict = false;
    try {
        (void)store.apply("doc", revision - 1, one(ink("late")));
    } catch (const StoreRevisionConflict&) {
        conflict = true;
    }
    require(conflict, "A window that is behind must load again.");

    // Reading the PDF again never loses the reader's work.
    const SourceStamp next{"rev-2", "0011aabb", 12};
    requireRefusal([&] { (void)store.replace("doc", revision, {{fromPdf("p0", 0)}, {}, next}); }, "wouldLoseWork");
    Annotation changed = fromPdf("p0", 0);
    changed.state = StorageState::localOverride;
    requireRefusal([&] { (void)store.replace("doc", revision, {{changed, clash}, {}, next}); }, "missingPdfVersion");
    requireRefusal([&] { (void)store.replace("doc", revision, {{clash}, {}, {}}); }, "missingSourceRevision");
    changed.color = 0x00FF00FFu;
    revision = store.replace("doc", revision, {{changed, clash}, {fromPdf("p0", 0)}, next});
    const auto snapshot = store.load("doc");
    require(snapshot.source == next && snapshot.stored.annotations.size() == 2 && snapshot.stored.pdfVersions.size() == 1,
            "What left the PDF leaves the store; the rest stays.");

    // After a verified save the same annotation is in the PDF, under the same ID.
    Annotation saved = clash;
    saved.state = StorageState::embedded;
    saved.pdfRef = "40 0 R";
    Annotation written = changed;
    written.state = StorageState::embedded;
    revision = store.replace("doc", revision, {{written, saved}, {}, {"rev-3", "0011aabb", 12}});
    require(store.documentsWithLocalWork().empty(), "Nothing waits after a save.");
}

// Thousands of edits of every kind in an order nobody would think of. After each: what
// is there is valid, a refused edit changed nothing, undo and redo lead back and forth
// exactly, and what the store has is what the editor shows. `--random 200` runs many more and says what was refused.
void checkRandomSessions(unsigned rounds, bool tell) {
    std::size_t accepted = 0;
    std::map<std::string, std::size_t> refusals;
    std::set<EditKind> used;
    for (unsigned round = 0; round < rounds; ++round) {
        TemporaryDirectory temporary;
        SqliteAnnotationStore store{makeProfile(temporary)};
        std::vector<Annotation> begin;
        for (int i = 0; i < 12; ++i) {
            begin.push_back(fromPdf("p" + std::to_string(i), i));
            begin.back().page = static_cast<std::uint32_t>(i % 3);
            if (i == 5) begin.back().editable = false;
            if (i == 7) begin.back().locked = true;
            if (i == 9 || i == 11) { // the PDF has a reply to its comment p3, and an answer to that
                begin.back() = begin.front();
                begin.back().id = "p" + std::to_string(i);
                begin.back().order = i;
                begin.back().pdfRef = std::to_string(i + 10) + " 0 R";
                begin.back().kind = Kind::note;
                begin.back().quads.clear();
                begin.back().rect = {0.1, 0.1, 0.12, 0.12};
                begin.back().replyTo = i == 9 ? "p3" : "p9";
            }
        }
        auto revision = store.replace("doc", 0, {begin, {}, firstReading});
        AnnotationEditor editor{"doc"};
        int second = 0;
        editor.setClock([&second] {
            const auto two = [](int n) { return (n < 10 ? "0" : "") + std::to_string(n); };
            ++second;
            return "2026-12-22T" + two(second / 3600 % 24) + ":" + two(second / 60 % 60) + ":" + two(second % 60) + "Z";
        });
        require(editor.load(store.load("doc").stored).ok, "The session opens.");

        RandomEdits edits{editor, 20261222u + round};
        const auto pick = [&edits](std::size_t n) { return edits.pick(n); };
        std::string& what = edits.what;
        const auto state = [&editor] {
            std::vector<Annotation> out;
            for (const Annotation* a : editor.all(true)) out.push_back(*a);
            return out;
        };
        const auto first = state();
        const auto fail = [&](const std::string& why) {
            throw std::runtime_error("Round " + std::to_string(round) + ", step " + std::to_string(second) + " (" + what + "): " + why);
        };
        const auto same = [&](const std::vector<Annotation>& a, const std::vector<Annotation>& b, const std::string& why) {
            if (a.size() != b.size()) fail(why + " (" + std::to_string(a.size()) + " and " + std::to_string(b.size()) + ")");
            for (std::size_t i = 0; i < a.size(); ++i) {
                if (!(a[i] == b[i])) fail(why + " (" + a[i].id + ", " + b[i].id + ")");
            }
        };
        const auto sound = [&](const std::vector<Annotation>& all) {
            std::map<std::string, std::vector<const Annotation*>> groups;
            for (const Annotation& a : all) {
                if (const auto wrong = validate(a); !wrong.empty()) fail(a.id + " is not valid: " + wrong);
                const bool gone = a.state == StorageState::locallyHidden;
                if (!a.replyTo.empty()) {
                    const Annotation* parent = editor.find(a.replyTo);
                    if (!parent) fail(a.id + " answers a comment that is not there");
                    if (!gone && parent->state == StorageState::locallyHidden) fail(a.id + " answers a deleted comment");
                }
                if (!a.group.empty() && !gone) groups[a.group].push_back(&a);
                if (const Annotation* was = editor.pdfVersion(a.id); was && a.state == StorageState::embedded && !matchesPdf(a, *was)) fail(a.id + " is called unchanged and is not");
                if (a.state == StorageState::localOverride && !editor.pdfVersion(a.id)) fail(a.id + " was changed and what the PDF has is lost");
            }
            for (const auto& [name, members] : groups) {
                if (members.size() < 2) fail("one comment alone is a group");
                bool named = false;
                for (const Annotation* a : members) {
                    named = named || a->id == name;
                    if (a->page != members.front()->page) fail("a group over two pages");
                }
                if (!named) fail("a group is named after a comment that is not in it");
            }
        };
        const auto keep = [&](const AnnotationChange& change) {
            if (change.empty()) return;
            revision = store.apply("doc", revision, change);
            if (!editor.confirm(change.sequence, revision)) fail("the stored revision is not taken");
        };
        const auto reopened = [&] {
            AnnotationEditor again{"doc"};
            if (const auto loaded = again.load(store.load("doc").stored); !loaded.ok) fail("the stored session does not open: " + loaded.rejected.front().reason);
            std::vector<Annotation> out;
            for (const Annotation* a : again.all(true)) out.push_back(*a);
            same(state(), out, "the store has something else");
        };

        std::vector<std::vector<Annotation>> history{first}; // what each undo must bring back
        std::size_t at = 0;
        const auto travel = [&](std::size_t back) {
            for (std::size_t i = 0; i < back && at > 0; ++i) {
                const auto result = editor.undo();
                if (!result.ok) fail("undo refused: " + result.reason);
                keep(result.change);
                same(history[--at], state(), "undo brings back something else");
            }
        };
        for (int i = 0; i < 400; ++i) {
            const auto before = state();
            if (pick(8) == 0 && at > 0) {
                what = "undo";
                travel(1 + pick(5));
                if (pick(2)) {
                    what = "redo";
                    while (editor.canRedo()) {
                        const auto result = editor.redo();
                        if (!result.ok) fail("redo refused: " + result.reason);
                        keep(result.change);
                        same(history[++at], state(), "redo brings back something else");
                    }
                }
            } else {
                const auto result = edits.step();
                const auto after = state();
                if (!result.ok || !editor.undoKind()) {
                    if (!result.ok) ++refusals[what + ": " + result.reason];
                    same(before, after, "a refused edit changed something");
                    continue;
                }
                sound(after);
                if (result.change.empty()) {
                    same(before, after, "a change is not told");
                    continue;
                }
                ++accepted;
                used.insert(*editor.undoKind());
                keep(result.change);
                history.resize(++at);
                history.push_back(after);
            }
            if (i % 20 == 0) reopened();
        }
        const auto last = state();
        const auto steps = at;
        what = "undo of everything";
        travel(at);
        if (editor.canUndo()) fail("more steps to undo than were made");
        same(first, state(), "undo of everything is not the start");
        reopened();
        if (!store.documentsWithLocalWork().empty()) fail("work is left that nobody did");
        what = "redo of everything";
        while (at < steps) { // more may wait: steps undone at the very end
            const auto result = editor.redo();
            if (!result.ok) fail("redo refused: " + result.reason);
            keep(result.change);
            same(history[++at], state(), "redo brings back something else");
        }
        same(last, state(), "redo of everything is not the end");
        reopened();
    }
    std::cout << rounds << " random sessions, " << accepted << " edits of " << used.size() << " kinds\n";
    if (tell) {
        for (const auto& [why, times] : refusals) std::cout << "  refused " << times << " times, " << why << '\n';
    }
}

void checkLargeDocument() {
    TemporaryDirectory temporary;
    const auto database = makeProfile(temporary);
    SqliteAnnotationStore store{database};
    AnnotationChange change;
    for (int i = 0; i < 10'000; ++i) {
        Annotation a = ink("id-" + std::to_string(i));
        a.page = static_cast<std::uint32_t>(i / 20);
        a.order = i;
        a.strokes = {{std::vector<Point>(200, Point{0.5, 0.5}), {}}};
        change.upserts.push_back(std::move(a));
    }
    const auto clock = [] { return std::chrono::steady_clock::now(); };
    const auto ms = [](auto from, auto to) {
        return std::chrono::duration_cast<std::chrono::milliseconds>(to - from).count();
    };
    const auto start = clock();
    const auto revision = store.apply("doc", 0, change);
    const auto stored = clock();
    require(store.load("doc").stored.annotations.size() == 10'000, "Every annotation is stored.");
    const auto loaded = clock();
    Annotation next = ink("next");
    next.order = 20'000;
    (void)store.apply("doc", revision, {{next}, {}, {}, 1});
    const auto added = clock();
    std::cout << "10,000 annotations, 2,000,000 points: store " << ms(start, stored) << " ms, load "
              << ms(stored, loaded) << " ms, one more stroke " << ms(loaded, added) << " ms\n";
}

constexpr int crashCode = 41;

int crashInside(const fs::path& database) {
    SqliteAnnotationStore store{database};
    store.setFaultHookForTesting([](std::string_view step) {
        if (step == "apply:beforeCommit") std::_Exit(crashCode);
    });
    const auto revision = store.load("doc").stored.revision;
    Annotation lost = ink("lost");
    lost.order = 1;
    (void)store.apply("doc", revision, {{lost}, {}, {}, 1});
    return 2; // the child should never get here
}

void checkCrash() {
    TemporaryDirectory temporary;
    const auto database = makeProfile(temporary);
    {
        SqliteAnnotationStore store{database};
        (void)store.apply("doc", 0, {{ink("safe")}, {}, {}, 1});
    }
    const std::string command =
        "\"\"" + selfPath.string() + "\" --crash \"" + database.string() + "\"\"";
#ifdef _WIN32
    const int result = std::system(command.c_str());
#else
    const int status = std::system(command.substr(1, command.size() - 2).c_str());
    const int result = status >> 8; // a normal exit's code
#endif
    require(result == crashCode, "The child ends abruptly inside the transaction.");
    SqliteAnnotationStore store{database};
    const auto snapshot = store.load("doc");
    require(snapshot.stored.revision == 1 && snapshot.stored.annotations.size() == 1 &&
                snapshot.stored.annotations.front().id == "safe",
            "After a crash the store is as it was before the change.");
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 3 && std::string_view{argv[1]} == "--crash") return crashInside(argv[2]);
        if (argc == 3 && std::string_view{argv[1]} == "--random") {
            checkRandomSessions(static_cast<unsigned>(std::stoul(argv[2])), true);
            return 0;
        }
        selfPath = fs::absolute(argv[0]);
        checkCodec();
        checkSessionRoundTrip();
        checkRules();
        checkRandomSessions(6, false);
        checkCrash();
        checkLargeDocument();
        std::cout << "Annotation store tests passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Annotation store test failed: " << error.what() << '\n';
        return 1;
    }
}
