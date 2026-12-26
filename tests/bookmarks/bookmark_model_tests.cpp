#include "core/bookmarks/LocationEnvelope.h"
// N5.3 slice 2: the Bookmarks panel's model and the storage service, with a
// real event loop and profile. Identity is resolved by the library (never
// guessed); every command reaches SQLite on the worker; reopening shows the
// same tree; unknown or ambiguous books stay read-only.

#include "app/bookmarks/BookmarkModel.h"
#include "app/bookmarks/BookmarkService.h"
#include "app/bookmarks/SqliteBookmarkOverlay.h"
#include "app/index/SqliteLibraryIndex.h"
#include "app/storage/SqliteProfile.h"

#include <QColor>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QRectF>
#include <QUrl>
#include <QVariantMap>
#include <QTimer>
#include <QFileInfo>
#include <QDir>
#include <QSemaphore>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <system_error>

namespace {

using atlas::app::BookmarkModel;
using atlas::app::BookmarkService;
namespace fs = std::filesystem;

void require(bool condition, std::string_view message) {
    if (!condition) throw std::runtime_error(std::string{message});
}

void waitFor(const std::function<bool()>& condition, std::string_view what, qint64 timeoutMs = 10000) {
    QElapsedTimer timer;
    timer.start();
    while (!condition()) {
        if (timer.elapsed() > timeoutMs) throw std::runtime_error("Timed out waiting for " + std::string{what});
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
}

class TemporaryDirectory final {
public:
    TemporaryDirectory() {
        static std::atomic<std::uint64_t> sequence{};
        for (int attempt = 0; attempt < 100; ++attempt) {
            const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
            path_ = fs::temp_directory_path() /
                    ("atlas-model-test-" + std::to_string(nonce) + "-" + std::to_string(sequence++));
            std::error_code error;
            if (fs::create_directory(path_, error)) return;
        }
        throw std::runtime_error("Could not reserve a unique model-test directory.");
    }
    ~TemporaryDirectory() {
        std::error_code ignored;
        fs::remove_all(path_, ignored);
    }
    [[nodiscard]] const fs::path& path() const { return path_; }

private:
    fs::path path_;
};

QString qpath(const fs::path& path) {
    const auto text = path.generic_u16string();
    return QString::fromUtf16(text.data(), static_cast<qsizetype>(text.size()));
}

QVariantMap entry(const QString& key, const QString& parentKey, int position, int level, const QString& title,
                  int page, int children, double fy = -1.0) {
    return {{QStringLiteral("key"), key},           {QStringLiteral("parentKey"), parentKey},
            {QStringLiteral("position"), position}, {QStringLiteral("level"), level},
            {QStringLiteral("title"), title},       {QStringLiteral("page"), page},
            {QStringLiteral("children"), children}, {QStringLiteral("hasPoint"), fy > 0},
            {QStringLiteral("fx"), 0.0},            {QStringLiteral("fy"), fy > 0 ? fy : 0.0},
            {QStringLiteral("zoom"), 0.0}};
}

QVariantList outline() {
    return {entry("0", "", 0, 0, QStringLiteral("الباب الأول"), 0, 2),
            entry("0/0", "0", 0, 1, QStringLiteral("الفصل الأول"), 1, 0, 0.4),
            entry("0/1", "0", 1, 1, QStringLiteral("الفصل الثاني"), 3, 0),
            entry("1", "", 1, 0, QStringLiteral("Part Two"), 10, 0),
            entry("2", "", 2, 0, QStringLiteral("Index"), 40, 0)};
}

QVariantMap at(int page, double fy) {
    return {{QStringLiteral("page"), page}, {QStringLiteral("fx"), 0.0}, {QStringLiteral("fy"), fy}};
}

QString titleAt(const BookmarkModel& model, int row) {
    return model.data(model.index(row), BookmarkModel::TitleRole).toString();
}

QString storageAt(const BookmarkModel& model, int row) {
    return model.data(model.index(row), BookmarkModel::StorageRole).toString();
}

struct Profile final {
    TemporaryDirectory temporary;
    fs::path database;
    fs::path book;
    fs::path stranger;

    Profile() {
        database = temporary.path() / "library.sqlite3";
        book = temporary.path() / "books" / "كتاب.pdf";
        stranger = temporary.path() / "elsewhere.pdf";
        fs::create_directories(book.parent_path());
        for (const auto& file : {book, stranger}) {
            QFile out{qpath(file)};
            require(out.open(QIODevice::WriteOnly) && out.write("%PDF-1.7\n") > 0, "Could not write a test file.");
        }
        atlas::index::SqliteLibraryIndex index{database};
        index.registerRoot({"root", temporary.path() / "books", atlas::index::LibraryRootAvailability::available, 0,
                            std::nullopt, 0});
        index.upsertRecord({"doc", book, "كتاب", "", atlas::document::Availability::available}, "root");
    }
};

// Records refusal reasons (Qt Test is not a project dependency).
struct Refusals final {
    QStringList reasons;
    explicit Refusals(BookmarkModel& model) {
        QObject::connect(&model, &BookmarkModel::refused, [this](const QString& reason) { reasons.push_back(reason); });
    }
};

void waitIdle(BookmarkModel& model, BookmarkService& service) {
    service.waitForIdle();
    waitFor([&] { return !model.busy(); }, "the write");
}

void checkEditing() {
    Profile profile;
    BookmarkService service{profile.database};
    BookmarkModel model;
    model.setService(&service);
    model.attach(qpath(profile.book), outline());
    waitFor([&] { return model.status() == QStringLiteral("editable"); }, "the overlay");
    require(model.totalCount() == 5 && model.rowCount() == 3, "Top-level PDF bookmarks show first, collapsed.");
    require(titleAt(model, 0) == QStringLiteral("الباب الأول") && storageAt(model, 0) == QStringLiteral("embedded"),
            "Rows carry exact titles and the Embedded state.");

    model.toggle(0);
    require(model.rowCount() == 5 && model.data(model.index(1), BookmarkModel::DepthRole).toInt() == 1,
            "Expanding shows children one level deeper.");
    require(model.data(model.index(1), BookmarkModel::PageRole).toInt() == 1 &&
                std::abs(model.data(model.index(1), BookmarkModel::FyRole).toDouble() - 0.4) < 1e-9,
            "Destinations keep page and position.");

    // Add after "Part Two" (row 3), then a child inside it.
    const int added = model.addBookmark(3, false, QStringLiteral("  ملاحظتي  "), at(12, 0.25));
    require(added == 4 && titleAt(model, 4) == QStringLiteral("  ملاحظتي  ") &&
                storageAt(model, 4) == QStringLiteral("local_only"),
            "A new bookmark is local, placed after the selection, with its title kept exactly.");
    const int child = model.addBookmark(added, true, QStringLiteral("Child note"), at(13, 0.5));
    require(child == 5 && model.data(model.index(5), BookmarkModel::DepthRole).toInt() == 1,
            "A child bookmark appears inside its parent, which opens.");
    waitIdle(model, service);

    // Rename a PDF bookmark: LocalOverride. Rename back: Embedded.
    require(model.rename(3, QStringLiteral("Part Two (notes)")) == 3 &&
                storageAt(model, 3) == QStringLiteral("local_override"),
            "Renaming a PDF bookmark marks it changed in Atlas.");
    waitIdle(model, service);
    model.rename(3, QStringLiteral("Part Two"));
    require(storageAt(model, 3) == QStringLiteral("embedded"), "Renaming it back matches the PDF again.");
    waitIdle(model, service);

    // Move, indent, outdent.
    require(model.moveUp(4) == 3 && titleAt(model, 3) == QStringLiteral("  ملاحظتي  "), "Move up.");
    waitIdle(model, service);
    require(model.moveDown(3) == 4, "Move down.");
    waitIdle(model, service);
    const int indented = model.indent(4); // into "Part Two"
    require(indented == 4 && model.data(model.index(4), BookmarkModel::DepthRole).toInt() == 1,
            "Indent makes it the last child of the bookmark above.");
    waitIdle(model, service);
    require(model.outdent(4) == 4 && model.data(model.index(4), BookmarkModel::DepthRole).toInt() == 0,
            "Outdent puts it back after its parent.");
    waitIdle(model, service);
    require(model.outdent(0) == -1, "A top-level bookmark cannot be outdented.");

    // An open bookmark goes with what is inside it; the next one beside it takes its place.
    const int whole = model.rowCount();
    require(model.data(model.index(1), BookmarkModel::DepthRole).toInt() == 1 && titleAt(model, model.remove(0)) == QStringLiteral("Part Two"),
            "After an open parent, the bookmark after it is chosen.");
    waitIdle(model, service);
    model.undo();
    waitIdle(model, service);
    require(model.rowCount() == whole, "Back again.");

    // What one window changes is one step.
    const double mark = model.stepMark();
    const QString named = titleAt(model, 1);
    model.rename(1, QStringLiteral("Other"));
    model.setDestination(1, at(9, 0.5));
    model.setNotes(1, QStringLiteral("a note"), {});
    model.joinSteps(mark);
    waitIdle(model, service);
    require(model.undoKind() == QStringLiteral("properties"), "Named after the window.");
    model.undo();
    waitIdle(model, service);
    require(titleAt(model, 1) == named && model.data(model.index(1), BookmarkModel::PageRole).toInt() == 1 && model.stepMark() == mark, "One undo takes all of it back.");
    model.redo();
    waitIdle(model, service);
    require(titleAt(model, 1) == QStringLiteral("Other") && model.data(model.index(1), BookmarkModel::PageRole).toInt() == 9, "One redo brings it again.");
    model.undo();
    waitIdle(model, service);

    // Delete a PDF bookmark: hidden, can be shown and restored.
    Refusals refusals{model};
    const int before = model.rowCount();
    model.remove(6); // "Index"
    waitIdle(model, service);
    require(model.rowCount() == before - 1 && model.hiddenCount() == 1, "Deleting a PDF bookmark hides it.");
    model.setShowHidden(true);
    const int hiddenRow = model.rowCount() - 1;
    require(storageAt(model, hiddenRow) == QStringLiteral("locally_hidden"), "Hidden bookmarks can be shown.");
    model.setHidden(hiddenRow, false);
    waitIdle(model, service);
    require(model.hiddenCount() == 0 && storageAt(model, hiddenRow) == QStringLiteral("embedded"),
            "Unhiding restores it.");
    model.setShowHidden(false);

    // Notes and tags; search.
    model.setNotes(0, QStringLiteral("أهم باب في الكتاب"), {QStringLiteral("فقه"), QStringLiteral("مهم")});
    waitIdle(model, service);
    model.setFilter(QStringLiteral("فقه"));
    require(model.rowCount() == 1 && model.data(model.index(0), BookmarkModel::MatchRole).toString() == "tag",
            "Search finds a tag.");
    refusals.reasons.clear();
    require(model.moveDown(0) == -1 && refusals.reasons == QStringList{QStringLiteral("findActive")},
            "A move during a search says why it is refused.");
    model.setFilter(QStringLiteral("الفصل"));
    require(model.rowCount() == 2 &&
                model.data(model.index(0), BookmarkModel::BreadcrumbRole).toStringList() ==
                    QStringList{QStringLiteral("الباب الأول")},
            "Search results show where each bookmark sits.");
    model.setFilter({});

    // Undo/redo through the model.
    require(model.canUndo() && model.undoKind() == QStringLiteral("setNotes"), "Undo names the last change.");
    model.undo();
    waitIdle(model, service);
    require(model.data(model.index(0), BookmarkModel::NotesRole).toString().isEmpty(), "Undo removes the notes.");
    model.redo();
    waitIdle(model, service);

    // Current-page highlight: the deepest bookmark at or before the page.
    model.setCurrentPage(2);
    require(model.currentId() == model.data(model.index(1), BookmarkModel::NodeIdRole).toString(),
            "The bookmark for the current page is found.");

    // Position within a page: before the section's point (fy 0.4) the chapter is
    // current; at or after it, the section is.
    const QString chapterId = model.data(model.index(0), BookmarkModel::NodeIdRole).toString();
    const QString sectionId = model.data(model.index(1), BookmarkModel::NodeIdRole).toString();
    model.setPosition(1, 0.1);
    require(model.currentId() == chapterId, "Above a bookmark's point, the previous bookmark is current.");
    model.setPosition(1, 0.45);
    require(model.currentId() == sectionId, "Past a bookmark's point, that bookmark is current.");

    // Command Center search: reading order, breadcrumb and destination.
    const auto found = model.findBookmarks(QStringLiteral("الفصل"), 8);
    require(found.size() == 2 && found[0].toMap().value(QStringLiteral("breadcrumb")).toString() == QStringLiteral("الباب الأول") &&
                found[0].toMap().value(QStringLiteral("page")).toInt() == 1 &&
                std::abs(found[0].toMap().value(QStringLiteral("fy")).toDouble() - 0.4) < 1e-9,
            "Bookmark search returns where each one is and where it goes.");
    require(model.findBookmarks(QStringLiteral("الفصل"), 1).size() == 1 && model.findBookmarks(QStringLiteral(" "), 8).isEmpty(),
            "Search respects its limit and ignores blank text.");

    // The Search panel's list: the words around the match, in the book's order.
    const auto listed = model.searchBookmarks(QStringLiteral("الفصل"), 0);
    require(listed.size() == 2 && listed[0].toMap().value(QStringLiteral("source")).toString() == QStringLiteral("bookmark") &&
                listed[0].toMap().value(QStringLiteral("match")).toString() == QStringLiteral("الفصل") &&
                listed[0].toMap().value(QStringLiteral("page")).toInt() == 1,
            "Search finds bookmarks.");
    require(model.searchBookmarks(QStringLiteral("فصل"), 2).isEmpty(), "Whole words only.");
    const auto chapters = model.chapters();
    require(!chapters.isEmpty() && chapters.front().toMap().value(QStringLiteral("title")).toString() == QStringLiteral("الباب الأول"),
            "The bookmarks at the top are the chapters.");

    // Refusals are reported, not silent.
    refusals.reasons.clear();
    require(!model.moveOptions(0).value(QStringLiteral("up")).toBool() && !model.moveOptions(0).value(QStringLiteral("indent")).toBool()
                && model.moveOptions(0).value(QStringLiteral("down")).toBool() && !model.moveOptions(0).value(QStringLiteral("outdent")).toBool(),
            "The first top-level row can only move down.");
    require(model.moveUp(0) == -1 && refusals.reasons == QStringList{QStringLiteral("atTop")},
            "Refusals carry a reason for the panel.");

    // Everything is stored: a new model on the same profile shows the same tree.
    const auto expected = [&] {
        QStringList titles;
        model.expandAll();
        for (int row = 0; row < model.rowCount(); ++row) titles.push_back(titleAt(model, row) + "|" + storageAt(model, row));
        return titles;
    }();
    BookmarkModel reopened;
    reopened.setService(&service);
    reopened.attach(qpath(profile.book), outline());
    waitFor([&] { return reopened.status() == QStringLiteral("editable"); }, "the reopened overlay");
    reopened.expandAll();
    QStringList actual;
    for (int row = 0; row < reopened.rowCount(); ++row) actual.push_back(titleAt(reopened, row) + "|" + storageAt(reopened, row));
    require(actual == expected, "Reopening shows exactly what was edited.");
    require(!reopened.outlineChangedOutside(), "An unchanged PDF needs no reconciling.");
}

// Auto Create Bookmarks: a previewed list becomes a tree in one write and one undo.
// The tree opens as the file says, a new bookmark takes the look it is given, and the words found are marked.
void checkOpening() {
    Profile profile;
    BookmarkService service{profile.database};
    BookmarkModel model;
    model.setService(&service);
    QVariantList read = outline();
    QVariantMap chapter = read[0].toMap();
    chapter.insert(QStringLiteral("open"), true);
    read[0] = chapter;
    model.attach(qpath(profile.book), read);
    waitFor([&] { return model.status() == QStringLiteral("editable"); }, "the overlay");
    require(model.rowCount() == 5 && titleAt(model, 1) == QStringLiteral("الفصل الأول"), "A chapter the file shows open is open.");
    model.collapseAll();
    const int row = model.addBookmark(-1, false, QStringLiteral("Red"), at(1, 0.5), {{QStringLiteral("italic"), true}, {QStringLiteral("color"), QStringLiteral("#ff0000")}});
    waitIdle(model, service);
    require(model.lookOf(row).value(QStringLiteral("italic")).toBool() && !model.lookOf(row).value(QStringLiteral("bold")).toBool()
                && model.lookOf(row).value(QStringLiteral("color")).toString() == QStringLiteral("#ff0000"), "A new bookmark with a look.");
    require(model.rowCount() == 4, "What the reader closed stays closed.");
    const auto found = [&](int at) { return model.data(model.index(at), BookmarkModel::FoundRole).toMap(); };
    require(found(0).isEmpty(), "Nothing is marked without a search.");
    model.setFilter(QStringLiteral("فصل"));
    require(model.rowCount() == 2 && found(0).value(QStringLiteral("before")).toString() == QStringLiteral("ال") && found(0).value(QStringLiteral("match")).toString() == QStringLiteral("فصل")
                && found(0).value(QStringLiteral("after")).toString() == QStringLiteral(" الأول") && found(0).value(QStringLiteral("joinsBefore")).toBool(),
            "The words found in a title.");
}

void checkAddMany() {
    Profile profile;
    BookmarkService service{profile.database};
    BookmarkModel model;
    model.setService(&service);
    model.attach(qpath(profile.book), outline());
    waitFor([&] { return model.status() == QStringLiteral("editable"); }, "the overlay");
    const auto heading = [](const QString& title, int page, int level) {
        QVariantMap map = at(page, 0.12);
        map.insert(QStringLiteral("title"), title);
        map.insert(QStringLiteral("level"), level);
        map.insert(QStringLiteral("fx"), 0.1);
        return QVariant{map};
    };
    QVariantMap red = heading(QStringLiteral("الفصل الأول"), 2, 0).toMap();
    red.insert(QStringLiteral("look"), QVariantMap{{QStringLiteral("bold"), true}, {QStringLiteral("color"), QStringLiteral("#ff0000")}});
    const int first = model.addMany({red, heading(QStringLiteral("مبحث"), 3, 1),
                                     heading(QStringLiteral("  "), 3, 1), heading(QStringLiteral("Chapter 2"), 9, 0)},
                                    QStringLiteral("before"));
    waitIdle(model, service);
    require(first == 0 && titleAt(model, 0) == QStringLiteral("الفصل الأول") && storageAt(model, 0) == QStringLiteral("local_only"),
            "The batch goes first and is Atlas's own; blank titles are skipped.");
    require(model.lookOf(0).value(QStringLiteral("bold")).toBool() && model.lookOf(0).value(QStringLiteral("color")).toString() == QStringLiteral("#ff0000"),
            "Each with the look of its level.");
    require(model.totalCount() == 8 && model.undoKind() == QStringLiteral("autoCreate"), "Three added, one undo step.");
    // Running Auto Create again: headings already bookmarked (same page, same
    // title ignoring case and outer spaces) are recognised, others are not.
    const auto again = model.alreadyBookmarked({heading(QStringLiteral("الفصل الأول"), 2, 0),
                                                heading(QStringLiteral("  chapter 2 "), 9, 0),
                                                heading(QStringLiteral("Chapter 2"), 8, 0),
                                                heading(QStringLiteral("New heading"), 2, 0)});
    require(again.size() == 4 && again.at(0).toBool() && again.at(1).toBool() && !again.at(2).toBool() && !again.at(3).toBool(),
            "Auto Create recognises headings that are already bookmarks on the same page.");
    model.undo();
    waitIdle(model, service);
    require(model.totalCount() == 5, "Undo removes the whole batch.");
    Refusals refusals{model};
    require(model.addMany({}, QStringLiteral("after")) == -1 && refusals.reasons.contains(QStringLiteral("nothingToAdd")),
            "An empty batch is refused with a reason.");
}

void checkExchange() {
    Profile profile;
    BookmarkService service{profile.database};
    BookmarkModel model;
    model.setService(&service);
    model.attach(qpath(profile.book), outline());
    waitFor([&] { return model.status() == QStringLiteral("editable"); }, "the overlay");
    const QString file = qpath(profile.temporary.path() / "out.atlas-bookmarks.json");
    const QVariantMap hints{{QStringLiteral("title"), QStringLiteral("كتاب")}, {QStringLiteral("pageCount"), 50}};
    require(model.exportTo(QUrl::fromLocalFile(file), QStringLiteral("json"), QStringLiteral("all"), -1, hints).isEmpty(),
            "Export writes the Atlas bookmarks file.");
    require(model.exportTo(QUrl::fromLocalFile(file + QStringLiteral(".md")), QStringLiteral("markdown"),
                           QStringLiteral("all"), -1, hints).isEmpty() &&
                model.exportTo(QUrl::fromLocalFile(file + QStringLiteral(".csv")), QStringLiteral("csv"),
                               QStringLiteral("all"), -1, hints).isEmpty(),
            "Markdown and CSV export too.");
    require(model.exportTo(QUrl::fromLocalFile(file), QStringLiteral("json"), QStringLiteral("local"), -1, hints) ==
                QStringLiteral("nothing"),
            "Nothing of Atlas's own to export yet.");
    QVariantMap info = model.readImport(QUrl::fromLocalFile(file));
    require(info.value(QStringLiteral("ok")).toBool() && info.value(QStringLiteral("count")).toInt() == 5 &&
                info.value(QStringLiteral("sameBook")).toBool(),
            "The file reads back: five bookmarks from this book.");
    Refusals refusals{model};
    require(model.applyImport(QStringLiteral("merge"), -1) == -1 && refusals.reasons.contains(QStringLiteral("nothingNew")),
            "Merging the same bookmarks adds nothing.");
    info = model.readImport(QUrl::fromLocalFile(file));
    require(model.applyImport(QStringLiteral("end"), -1) >= 0, "Import at the end.");
    waitIdle(model, service);
    require(model.totalCount() == 10 && model.undoKind() == QStringLiteral("autoCreate"), "Five added, one undo step.");
    model.undo();
    waitIdle(model, service);
    require(model.totalCount() == 5, "Undo takes the whole import out.");
    // Merge where only a child is new: it joins the bookmark already here.
    QFile edited{file};
    require(edited.open(QIODevice::ReadOnly), "read export");
    QByteArray bytes = edited.readAll();
    edited.close();
    bytes.replace("\"title\": \"الفصل الثاني\"", "\"title\": \"الفصل الثالث\"");
    require(edited.open(QIODevice::WriteOnly | QIODevice::Truncate) && edited.write(bytes) == bytes.size(), "write");
    edited.close();
    info = model.readImport(QUrl::fromLocalFile(file));
    require(info.value(QStringLiteral("ok")).toBool(), "edited file reads");
    refusals.reasons.clear();
    require(model.applyImport(QStringLiteral("merge"), -1) >= 0,
            "Merge with one new bookmark: " + refusals.reasons.join(u',').toStdString());
    waitIdle(model, service);
    require(model.totalCount() == 6, "Only the new bookmark is added.");
    model.expandAll();
    bool underParent = false;
    for (int row = 0; row < model.rowCount(); ++row) {
        if (titleAt(model, row) == QStringLiteral("الفصل الثالث"))
            underParent = model.get(row).value(QStringLiteral("depth")).toInt() == 1;
    }
    require(underParent, "It goes under its parent already here.");
    QFile junk{file + QStringLiteral(".bad")};
    require(junk.open(QIODevice::WriteOnly) && junk.write("{\"format\":\"x\"}") > 0, "write junk");
    junk.close();
    require(model.readImport(QUrl::fromLocalFile(junk.fileName())).value(QStringLiteral("error")).toString() ==
                QStringLiteral("wrongFormat"),
            "A file that isn't Atlas bookmarks is refused.");
    require(model.applyImport(QStringLiteral("end"), -1) == -1, "Nothing pending after a refused file.");
}

void checkAsyncExchange() {
    Profile profile;
    BookmarkService service{profile.database};
    BookmarkModel model;
    model.setService(&service);
    model.attach(qpath(profile.book), outline());
    waitFor([&] { return model.editable(); }, "async overlay");
    const auto source = QUrl::fromLocalFile(qpath(profile.temporary.path() / "large.json"));
    const auto target = QUrl::fromLocalFile(qpath(profile.temporary.path() / "export.json"));
    std::vector<atlas::bookmarks::BookmarkNode> nodes(10000);
    std::vector<const atlas::bookmarks::BookmarkNode*> pointers;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        nodes[i].id = std::to_string(i);
        nodes[i].title = "كتاب اردو " + std::to_string(i);
        nodes[i].position = static_cast<std::uint32_t>(i % 100 == 0 ? i / 100 : i % 100 - 1);
        if (i % 100 != 0) nodes[i].parentId = std::to_string(i - i % 100);
        nodes[i].location = atlas::bookmarks::encodeLocation(atlas::bookmarks::LocationEnvelope{});
        nodes[i].state = atlas::bookmarks::StorageState::localOnly;
        pointers.push_back(&nodes[i]);
    }
    QFile fixture{source.toLocalFile()};
    const auto bytes = atlas::app::exportJson(atlas::app::exportSelection(pointers, atlas::app::ExportScope::all), {}, atlas::app::ExportScope::all, "test", "test");
    require(fixture.open(QIODevice::WriteOnly) && fixture.write(bytes) == bytes.size(), "large fixture");
    fixture.close();
    int previews = 0;
    QVariantMap info;
    QObject::connect(&model, &BookmarkModel::importRead, [&](const QVariantMap& value) { info = value; ++previews; });
    int applied = 0;
    QObject::connect(&model, &BookmarkModel::importApplied, [&](int row) { require(row >= 0, "import row"); ++applied; });
    int exports = 0;
    QObject::connect(&model, &BookmarkModel::exportFinished, [&](const QString& error, const QUrl&) {
        require(error.isEmpty(), "async export succeeds"); ++exports;
    });
    QSemaphore barrier;
    service.exchangeWork([&] { barrier.acquire(); });
    model.readImportAsync(source);
    require(model.exchanging() && !model.editable(), "visible busy state prevents concurrent editing");
    model.cancelExchange();
    barrier.release();
    service.waitForIdle();
    QCoreApplication::processEvents();
    require(previews == 0 && model.totalCount() == 5, "cancelled read has no stale preview or mutation");
    int ticks = 0;
    qint64 maximumGap = 0;
    QElapsedTimer heartbeat;
    heartbeat.start();
    QTimer timer;
    timer.setInterval(1);
    QObject::connect(&timer, &QTimer::timeout, [&] {
        maximumGap = std::max(maximumGap, heartbeat.restart()); ++ticks;
    });
    timer.start();
    QElapsedTimer elapsed;
    elapsed.start();
    model.readImportAsync(source);
    waitFor([&] { return previews == 1; }, "10k import parsing");
    const auto readMs = elapsed.elapsed();
    require(info.value("ok").toBool() && info.value("count").toInt() == 10000, "10k preview");
    service.exchangeWork([&] { barrier.acquire(); });
    model.applyImportAsync("end", -1);
    model.cancelExchange();
    barrier.release();
    service.waitForIdle();
    QCoreApplication::processEvents();
    require(model.totalCount() == 5 && applied == 0, "cancelled apply has no partial import");
    model.readImportAsync(source);
    waitFor([&] { return previews == 2; }, "second preview");
    elapsed.restart();
    model.applyImportAsync("end", -1);
    waitFor([&] { return applied == 1; }, "10k import apply");
    waitFor([&] { return !model.busy(); }, "transaction committed", 60000);
    const auto applyMs = elapsed.elapsed();
    require(model.totalCount() == 10005 && model.canUndo(), "whole import is present with undo");
    service.exchangeWork([&] { barrier.acquire(); });
    model.exportAsync(target, "json", "all", -1, {});
    model.cancelExchange();
    barrier.release();
    service.waitForIdle();
    require(!QFile::exists(target.toLocalFile()), "cancelled export creates no destination");
    elapsed.restart();
    model.exportAsync(target, "json", "all", -1, {});
    waitFor([&] { return exports == 1; }, "10k export");
    const auto exportMs = elapsed.elapsed();
    require(ticks > 0, "interface heartbeat runs during exchange");
    timer.stop();
    model.expandAll();
    const QString jumpId = model.get(model.rowCount() - 1).value("nodeId").toString();
    std::vector<double> expandTimes, collapseTimes, revealTimes;
    for (int sample = 0; sample < 30; ++sample) {
        elapsed.restart(); model.collapseAll(); collapseTimes.push_back(elapsed.nsecsElapsed() / 1e6);
        elapsed.restart(); model.expandAll(); expandTimes.push_back(elapsed.nsecsElapsed() / 1e6);
        model.collapseAll();
        elapsed.restart();
        const int row = model.reveal(jumpId);
        require(row >= 0 && model.get(row).value("nodeId").toString() == jumpId, "reveal exact bookmark");
        revealTimes.push_back(elapsed.nsecsElapsed() / 1e6);
    }
    const auto report = [](const char* name, std::vector<double> values) {
        std::sort(values.begin(), values.end());
        std::cout << "Panel 10005 " << name << " n=30 p50_ms=" << values[14]
                  << " p95_ms=" << values[28] << " p99_ms=" << values[29] << '\n';
    };
    report("expand", expandTimes); report("collapse", collapseTimes); report("reveal", revealTimes);
    // CHECKPOINTS N5 automated QA: 10,000-node navigation under 100 ms p95.
    // Timing is gated on optimised builds only; Debug builds report the numbers.
#ifdef NDEBUG
    for (auto* values : {&expandTimes, &collapseTimes, &revealTimes}) {
        std::sort(values->begin(), values->end());
        require((*values)[28] < 100.0, "10,000-bookmark panel navigation under 100 ms p95");
    }
#endif
    model.undo();
    waitIdle(model, service);
    require(model.totalCount() == 5, "one undo removes the entire asynchronous import");
    model.readImportAsync(source);
    service.waitForIdle(); // response is queued, but not yet delivered
    model.detach();
    QCoreApplication::processEvents();
    require(previews == 2 && model.totalCount() == 0, "closing tab ignores completed stale import");
    std::cout << "Exchange 10000: read_ms=" << readMs << " apply_commit_ms=" << applyMs
              << " export_ms=" << exportMs << " max_heartbeat_gap_ms=" << maximumGap << '\n';
}

void checkReadOnly() {
    Profile profile;
    BookmarkService service{profile.database};
    BookmarkModel model;
    model.setService(&service);
    Refusals refusals{model};

    // A PDF opened from outside every library folder is a book straight away.
    {
        BookmarkModel opened;
        opened.setService(&service);
        opened.attach(qpath(profile.stranger), outline());
        waitFor([&] { return opened.status() == QStringLiteral("editable"); }, "a book opened on its own");
        require(opened.addBookmark(-1, false, QStringLiteral("x"), at(1, 0.5)) >= 0,
                "A book opened on its own takes bookmarks without adding a folder.");
        atlas::index::SqliteLibraryIndex index{profile.database};
        require(index.documentsAtPath(profile.stranger).size() == 1 && index.openedFiles().size() == 1
                    && index.roots().size() == 1,
                "The opened book is remembered once, and adds no folder.");
    }

    // A file that is not there keeps the PDF's outline read-only.
    model.attach(qpath(profile.temporary.path() / "gone.pdf"), outline());
    waitFor([&] { return model.status() == QStringLiteral("readOnly"); }, "read-only mode");
    require(model.statusReason() == QStringLiteral("notInLibrary"),
            "A file that cannot be found is read-only.");

    require(model.addBookmark(-1, false, QStringLiteral("x"), at(1, 0.5)) == -1 &&
                refusals.reasons == QStringList{QStringLiteral("readOnly")},
            "Read-only books refuse edits with a reason.");

    // Bookmarks nobody could read: the book is blamed only when Atlas has all its own parts.
    {
        const QByteArray qpdf = qgetenv("ATLAS_QPDF"), path = qgetenv("PATH");
        const QVariantList unread{QVariantMap{{QStringLiteral("outlineUnsupported"), true}}};
        const auto reason = [&](const QByteArray& program) {
            qputenv("ATLAS_QPDF", program);
            BookmarkModel unreadable;
            unreadable.setService(&service);
            unreadable.attach(qpath(profile.stranger), unread);
            waitFor([&] { return unreadable.status() == QStringLiteral("readOnly"); }, "an unreadable outline");
            return unreadable.statusReason();
        };
        qputenv("PATH", "");
        const QString without = reason({}), with = reason(QCoreApplication::applicationFilePath().toUtf8());
        qputenv("ATLAS_QPDF", qpdf);
        qputenv("PATH", path);
        require(without == QStringLiteral("partMissing"), "Without qpdf the PDF is not blamed: " + without.toStdString());
        require(with == QStringLiteral("outlineUnsupported"), "With it, it is the PDF's outline: " + with.toStdString());
    }

    // Two library documents at one path: ambiguous, never guessed.
    {
        atlas::index::SqliteLibraryIndex index{profile.database};
        index.registerRoot({"root2", profile.temporary.path(), atlas::index::LibraryRootAvailability::available, 0,
                            std::nullopt, 0});
        index.upsertRecord({"doc-copy", profile.temporary.path() / "books" / "كتاب.pdf", "كتاب", "",
                            atlas::document::Availability::available},
                           "root2");
        atlas::bookmarks::SqliteBookmarkOverlay overlay{profile.database};
        atlas::bookmarks::BookmarkNode node;
        node.title = "work on both";
        for (const std::string id : {"doc", "doc-copy"}) {
            node.id = "node-of-" + id;
            node.documentId = id;
            overlay.apply(id, 0, {{node}, {}, {}});
        }
    }
    BookmarkModel twice;
    twice.setService(&service);
    twice.attach(qpath(profile.book), outline());
    waitFor([&] { return twice.status() != QStringLiteral("loading"); }, "the ambiguous book");
    require(twice.status() == QStringLiteral("readOnly") && twice.statusReason() == QStringLiteral("ambiguous"),
            "An ambiguous identity keeps the book read-only.");
    require(twice.rowCount() == 3, "A read-only book still shows the PDF's outline.");
    twice.toggle(0);
    require(twice.rowCount() == 5, "Read-only outlines still expand.");

    // Detaching drops late answers.
    BookmarkModel late;
    late.setService(&service);
    late.attach(qpath(profile.stranger), outline());
    late.detach();
    service.waitForIdle();
    QCoreApplication::processEvents();
    require(late.status() == QStringLiteral("none") && late.rowCount() == 0, "A detached model ignores late answers.");
}

// A PDF's own bookmark may fit the width or show one part of a page. An export tells that, and
// Merge knows the bookmark again.
void checkOwnViews() {
    Profile profile;
    BookmarkService service{profile.database};
    auto items = outline();
    const auto view = [&items](int i, const QString& fit, QVariantMap action) {
        auto item = items[i].toMap();
        action.insert(QStringLiteral("page"), item.value(QStringLiteral("page")));
        action.insert(QStringLiteral("fit"), fit);
        item.insert(QStringLiteral("action"), action);
        items[i] = item;
    };
    view(1, QStringLiteral("width"), {{QStringLiteral("fx"), 0.0}, {QStringLiteral("fy"), 0.4}});
    view(2, QStringLiteral("height"), {{QStringLiteral("fx"), 0.25}, {QStringLiteral("fy"), 0.0}});
    view(3, QStringLiteral("box"), {{QStringLiteral("box"), QRectF{0.1, 0.2, 0.5, 0.25}}});
    view(4, QStringLiteral("width"), {{QStringLiteral("fx"), 0.0}, {QStringLiteral("fy"), 0.5}});
    BookmarkModel model;
    model.setService(&service);
    model.attach(qpath(profile.book), items);
    waitFor([&] { return model.status() == QStringLiteral("editable"); }, "the overlay");
    model.expandAll();
    model.setDestination(4, at(7, 0.75)); // the reader's own place comes before the PDF's
    waitIdle(model, service);
    const QString file = qpath(profile.temporary.path() / "views.json");
    require(model.exportTo(QUrl::fromLocalFile(file), QStringLiteral("json"), QStringLiteral("all"), -1, {}).isEmpty(), "export");
    QFile written{file};
    require(written.open(QIODevice::ReadOnly), "read it");
    const QByteArray bytes = written.readAll();
    written.close();
    require(bytes.count("kind=fith") == 1 && bytes.count("kind=fitv") == 1 && bytes.count("kind=fitr") == 1 && bytes.contains("top=0.75"),
            "The views the PDF asks for: " + bytes.toStdString());
    static_cast<void>(model.readImport(QUrl::fromLocalFile(file)));
    Refusals refusals{model};
    require(model.applyImport(QStringLiteral("merge"), -1) == -1 && refusals.reasons.contains(QStringLiteral("nothingNew")), "They are here already.");

    // Another program rounds the place.
    QByteArray rounded = bytes;
    rounded.replace("top=0.75", "top=0.7500004");
    require(rounded != bytes && written.open(QIODevice::WriteOnly | QIODevice::Truncate) && written.write(rounded) == rounded.size(), "write");
    written.close();
    static_cast<void>(model.readImport(QUrl::fromLocalFile(file)));
    refusals.reasons.clear();
    require(model.applyImport(QStringLiteral("merge"), -1) == -1 && refusals.reasons.contains(QStringLiteral("nothingNew")), "A rounded place is the same one.");
    rounded.replace("top=0.7500004", "top=0.76");
    require(written.open(QIODevice::WriteOnly | QIODevice::Truncate) && written.write(rounded) == rounded.size(), "write");
    written.close();
    static_cast<void>(model.readImport(QUrl::fromLocalFile(file)));
    require(model.applyImport(QStringLiteral("merge"), -1) >= 0, "Another line of the page is another place.");
}

void checkOutlineConversion() {
    const auto base = atlas::app::baseFromOutline(outline(), "size=1;mtime=2");
    require(base && base->nodes.size() == 5, "The outline converts to a base snapshot.");
    require(base->nodes[1].location.find("kind=xyz") != std::string::npos &&
                base->nodes[1].location.find("top=0.4") != std::string::npos,
            "A point on the page becomes an XYZ destination.");
    require(base->nodes[0].location.find("kind=fit") != std::string::npos,
            "An entry without a usable point goes to the top of its page.");
    auto broken = outline();
    auto orphan = broken[1].toMap();
    orphan.insert(QStringLiteral("parentKey"), QStringLiteral("9"));
    broken[1] = orphan;
    require(!atlas::app::baseFromOutline(broken, "rev"), "A broken outline is refused whole.");
}

void checkQueuedWritesAndRecovery() {
    Profile profile;
    BookmarkService service{profile.database};
    BookmarkModel model;
    model.setService(&service);
    model.attach(qpath(profile.book), outline());
    waitFor([&] { return model.status() == QStringLiteral("editable"); }, "the overlay");

    // 30 edits without waiting: none refused, all stored in order.
    Refusals refusals{model};
    int row = -1;
    for (int i = 0; i < 30; ++i) {
        row = model.addBookmark(row, false, QStringLiteral("سريع %1").arg(i), at(i, 0.1));
        require(row >= 0, "Fast edits are never refused while saves are pending.");
    }
    require(refusals.reasons.isEmpty(), "No refusals for queued edits.");
    waitIdle(model, service);
    {
        atlas::bookmarks::SqliteBookmarkOverlay check{profile.database};
        const auto stored = check.load("doc");
        require(stored.nodes.size() == 35 && stored.revision == 31, "All queued edits reached the profile in order.");
    }

    // The same file, open under another path, stores something first: both edits stay.
    {
        atlas::bookmarks::SqliteBookmarkOverlay other{profile.database};
        auto snapshot = other.load("doc");
        auto node = snapshot.nodes.back();
        for (const auto& candidate : snapshot.nodes) {
            if (!candidate.baseKey) node = candidate;
        }
        node.title = "Changed by another window";
        (void)other.apply("doc", snapshot.revision, {{node}, {}, {}});
    }
    QStringList reloads;
    QObject::connect(&model, &BookmarkModel::reloaded, [&](const QString& reason) { reloads.push_back(reason); });
    model.rename(0, QStringLiteral("Mine"));
    const int added = model.addBookmark(-1, false, QStringLiteral("Also mine"), at(1, 0.4));
    model.rename(added, QStringLiteral("Mine too"));
    waitFor([&] { return !reloads.isEmpty(); }, "the reload after a failed save");
    waitFor([&] { return !model.busy(); }, "the reload");
    require(reloads == QStringList{QStringLiteral("revisionConflict")}, "A stale save reports a revision conflict.");
    waitFor([&] { return !model.storing(); }, "the edits made again");
    model.expandAll();
    QStringList titles;
    for (int r = 0; r < model.rowCount(); ++r) titles << titleAt(model, r);
    require(titleAt(model, 0) == QStringLiteral("Mine") && titles.count(QStringLiteral("Changed by another window")) == 1
                && titles.count(QStringLiteral("Mine too")) == 1 && !titles.contains(QStringLiteral("Also mine")),
            "What was typed is there, and so is the other change: " + titles.join(u'|').toStdString());

    // Closing the tab with saves queued still stores them.
    for (int i = 0; i < 5; ++i) model.addBookmark(-1, false, QStringLiteral("last %1").arg(i), at(1, 0.2));
    model.detach();
    service.waitForIdle();
    atlas::bookmarks::SqliteBookmarkOverlay check{profile.database};
    require(check.load("doc").nodes.size() == 41, "Saves queued when the tab closed are not lost.");
}

void runSql(const Profile& profile, const char* sql) {
    sqlite3* db = nullptr;
    require(sqlite3_open(atlas::storage::pathToUtf8(profile.database).c_str(), &db) == SQLITE_OK, "open");
    sqlite3_busy_timeout(db, 5000); // the worker may still be writing
    atlas::storage::execute(db, sql);
    sqlite3_close(db);
}

// A full disk: edits stay on screen and are stored when it has room again.
void checkStorageFailure() {
    Profile profile;
    BookmarkService service{profile.database};
    BookmarkModel model;
    model.setService(&service);
    model.attach(qpath(profile.book), outline());
    waitFor([&] { return model.status() == QStringLiteral("editable"); }, "the overlay");
    runSql(profile, "CREATE TRIGGER full BEFORE UPDATE ON bookmark_overlays BEGIN SELECT RAISE(ABORT, 'full'); END");
    QString saveAnswer;
    QObject::connect(&model, &BookmarkModel::saveFinished, [&](bool, const QString& reason, bool, int, int, int) { saveAnswer = reason; });
    model.rename(0, QStringLiteral("Kept"));
    model.addBookmark(-1, false, QStringLiteral("And this"), at(1, 0.2));
    model.save(false);
    require(model.storing(), "Closing waits even before the write has failed.");
    waitFor([&] { return model.notStored(); }, "the failed write");
    require(saveAnswer == QStringLiteral("notStored") && !model.saving(), "The save says why it did not run.");
    require(titleAt(model, 0) == QStringLiteral("Kept") && model.canUndo() && model.editable(), "Nothing is taken back.");
    runSql(profile, "DROP TRIGGER full");
    model.retryStore();
    waitFor([&] { return !model.notStored() && !model.busy(); }, "the second try");
    atlas::bookmarks::SqliteBookmarkOverlay check{profile.database};
    const auto stored = check.load("doc");
    int found = 0;
    for (const auto& node : stored.nodes) found += node.title == "Kept" || node.title == "And this";
    require(found == 2, "Both edits are stored.");
}

// Choosing several, their look, cut and paste, and other targets.
void checkSeveral() {
    Profile profile;
    BookmarkService service{profile.database};
    BookmarkModel model;
    model.setService(&service);
    Refusals refused{model};
    model.attach(qpath(profile.book), outline());
    waitFor([&] { return model.status() == QStringLiteral("editable"); }, "the overlay");
    model.toggle(0); // الباب الأول, الفصل الأول, الفصل الثاني, Part Two, Index
    const auto on = [&](int row, int role) { return model.data(model.index(row), role).toBool(); };

    model.choose(1, QStringLiteral("only"));
    model.choose(3, QStringLiteral("range"));
    require(model.chosenCount() == 3 && !on(0, BookmarkModel::ChosenRole) && on(2, BookmarkModel::ChosenRole), "Shift chooses up to the row.");
    model.choose(2, QStringLiteral("range"));
    require(model.chosenCount() == 2, "A range starts where the first one did.");
    model.choose(1, QStringLiteral("toggle"));
    require(model.chosenCount() == 1 && on(2, BookmarkModel::ChosenRole), "Ctrl takes one out.");
    model.chooseAll();
    require(model.chosenCount() == 5, "All of them.");
    model.toggle(0);
    require(model.chosenCount() == 3, "What is folded away is not chosen any more.");
    model.toggle(0);

    model.choose(3, QStringLiteral("only"));
    model.choose(4, QStringLiteral("toggle"));
    model.setLook(3, {{QStringLiteral("bold"), true}, {QStringLiteral("color"), QColor{QStringLiteral("#c00000")}}});
    require(on(3, BookmarkModel::BoldRole) && on(4, BookmarkModel::BoldRole) && !on(2, BookmarkModel::BoldRole) &&
                model.data(model.index(4), BookmarkModel::ColorRole).toString() == QStringLiteral("#c00000"),
            "The look goes to all chosen.");
    model.setLook(0, {{QStringLiteral("italic"), true}});
    require(on(0, BookmarkModel::ItalicRole) && !on(3, BookmarkModel::ItalicRole), "A row outside them stands alone.");
    require(model.lookOf(3).value(QStringLiteral("bold")).toBool() && model.lookOf(3).value(QStringLiteral("oneColor")).toBool(), "What they share.");
    model.setLook(4, {{QStringLiteral("color"), QColor{Qt::transparent}}});
    require(model.data(model.index(3), BookmarkModel::ColorRole).toString().isEmpty(), "No colour takes it away.");

    model.cut(3);
    require(model.hasCut() && on(4, BookmarkModel::CutRole) && model.rowCount() == 5, "Cut bookmarks stay until they are pasted.");
    model.cancelCut();
    require(!model.hasCut() && !on(4, BookmarkModel::CutRole), "Esc leaves them.");
    model.cut(3);
    require(model.paste(1, false) == 2 && titleAt(model, 2) == QStringLiteral("Part Two") && titleAt(model, 3) == QStringLiteral("Index") &&
                model.data(model.index(2), BookmarkModel::DepthRole).toInt() == 1,
            "Pasted after the row, on its level.");
    require(!model.hasCut() && model.chosenCount() == 2, "They stay chosen.");
    model.cut(2);
    require(model.paste(2, true) == -1 && refused.reasons.last() == QStringLiteral("cycle") && model.hasCut(), "Not inside itself.");
    model.cancelCut();
    model.undo();
    require(titleAt(model, 3) == QStringLiteral("Part Two"), "One step back.");

    // Where a bookmark goes.
    const auto kind = [&](int row) { return model.actionOf(row).value(QStringLiteral("kind")).toString(); };
    model.setDestination(4, {{QStringLiteral("uri"), QStringLiteral(" example.org/a b ")}});
    require(kind(4) == QStringLiteral("uri") && model.actionOf(4).value(QStringLiteral("target")).toString() == QStringLiteral("https://example.org/a%20b") &&
                model.data(model.index(4), BookmarkModel::PageRole).toInt() == -1,
            "A web address is made whole.");
    require(model.isAddress(QStringLiteral("someone@example.org")) && model.isAddress(QStringLiteral("localhost:8080/x")) &&
                !model.isAddress(QStringLiteral("javascript:alert(1)")) && !model.isAddress(QStringLiteral("file:///c:/a.exe")) && !model.isAddress(QString{}),
            "Only what Atlas opens is an address.");
    require(model.setDestination(4, {{QStringLiteral("uri"), QStringLiteral("file:///c:/a.exe")}}) == -1 &&
                refused.reasons.last() == QStringLiteral("badTarget"),
            "Anything else is refused.");
    auto place = at(2, 0.5);
    place.insert(QStringLiteral("fit"), QStringLiteral("width"));
    model.setDestination(4, place);
    require(kind(4) == QStringLiteral("place") && model.actionOf(4).value(QStringLiteral("fit")).toString() == QStringLiteral("width") &&
                model.actionOf(4).value(QStringLiteral("page")).toInt() == 2,
            "A page with Fit Width.");
    for (const char* fit : {"page", "height", "visible"}) {
        place.insert(QStringLiteral("fit"), QLatin1String(fit));
        model.setDestination(4, place);
        require(model.actionOf(4).value(QStringLiteral("fit")).toString() == QLatin1String(fit), std::string{"A page with a fit: "} + fit);
    }
    place = at(2, 0.0);
    place.insert(QStringLiteral("setZoom"), 1.0);
    model.setDestination(4, place);
    require(model.actionOf(4).value(QStringLiteral("zoom")).toDouble() == 1.0, "A page at its actual size.");
    model.setDestination(4, {{QStringLiteral("nothing"), true}});
    require(model.actionOf(4).isEmpty(), "A heading does nothing.");

    model.choose(1, QStringLiteral("only"));
    model.choose(2, QStringLiteral("range"));
    require(model.remove(1) >= 0, "Deleting focuses the next.");
    waitIdle(model, service);
    require(model.unsavedCount() > 0 && model.rowCount() == 3, "Both are gone from the list.");
}

// Bookmarks that open something else than a page.
void checkActions() {
    Profile profile;
    BookmarkService service{profile.database};
    BookmarkModel model;
    model.setService(&service);
    const std::pair<const char*, std::pair<const char*, const char*>> cases[] = {
        {"uri", {"https://example.org/a", "uri"}}, {"uri", {"javascript:alert(1)", "blocked"}}, {"uri", {"file:///c:/x.exe", "blocked"}},
        {"named", {"NextPage", "named"}}, {"named", {"Print", "blocked"}}, {"file", {"other.pdf", "pdf"}},
        {"file", {"run.exe", "blocked"}}, {"file", {"\\\\server\\share\\a.pdf", "blocked"}}, {"file", {"//server/share/a.pdf", "blocked"}},
        {"other", {"", "blocked"}}};
    QVariantList list;
    for (const auto& [kind, rest] : cases) {
        list.push_back(QVariantMap{{QStringLiteral("title"), QStringLiteral("b%1").arg(list.size())}, {QStringLiteral("page"), -1},
                                   {QStringLiteral("key"), QString::number(list.size())}, {QStringLiteral("parentKey"), QString{}},
                                   {QStringLiteral("position"), static_cast<int>(list.size())},
                                   {QStringLiteral("action"), QVariantMap{{QStringLiteral("kind"), QString::fromLatin1(kind)},
                                                                          {QStringLiteral("page"), 2},
                                                                          {QStringLiteral("target"), QString::fromLatin1(rest.first)}}}});
    }
    list.push_back(QVariantMap{{QStringLiteral("title"), QStringLiteral("heading")}, {QStringLiteral("page"), -1},
                               {QStringLiteral("key"), QString::number(list.size())}, {QStringLiteral("parentKey"), QString{}},
                               {QStringLiteral("position"), static_cast<int>(list.size())}});
    model.attach(qpath(profile.book), list);
    waitFor([&] { return model.status() == QStringLiteral("editable"); }, "the overlay");
    int row = 0;
    for (const auto& [kind, rest] : cases) {
        require(model.actionOf(row).value(QStringLiteral("kind")).toString() == QLatin1String(rest.second),
                std::string{kind} + " " + rest.first + " gives " + model.actionOf(row).value(QStringLiteral("kind")).toString().toStdString());
        ++row;
    }
    require(model.actionOf(row).isEmpty(), "A heading does nothing.");
    require(model.actionOf(5).value(QStringLiteral("page")).toInt() == 2, "The page in the other PDF is kept.");
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication app{argc, argv};
    try {
        checkOutlineConversion();
        checkOwnViews();
        checkEditing();
        checkStorageFailure();
        checkActions();
        checkSeveral();
        checkOpening();
        checkAddMany();
        checkExchange();
        checkAsyncExchange();
        checkReadOnly();
        checkQueuedWritesAndRecovery();
    } catch (const std::exception& error) {
        std::cerr << "Bookmark model test failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "Bookmark panel model: identity, editing through the worker, reopen, read-only and search passed.\n";
    return 0;
}
