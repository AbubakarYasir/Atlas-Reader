// N6.3: an open book's annotations, from the PDF through the store and back.
// Works on copies of fixture A020 in a temporary folder.

#include "app/annotations/AnnotationDocument.h"
#include "app/document/DocumentCapabilityCheck.h"
#include "app/index/SqliteLibraryIndex.h"
#include "app/storage/SqliteProfile.h"

#include <QGuiApplication>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QEventLoop>
#include <QFile>
#include <QTemporaryDir>

#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

namespace {

using namespace atlas::annotations;
using atlas::app::AnnotationDocument;
using atlas::app::AnnotationService;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

template <typename Done> void waitFor(Done&& done, const char* what) {
    QDeadlineTimer limit{20000};
    while (!done()) {
        require(!limit.hasExpired(), std::string{"Timed out: "} + what);
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 50);
    }
}

std::filesystem::path fsPath(const QString& path) { return std::filesystem::path{path.toStdU16String()}; }

struct Book final {
    QTemporaryDir folder;
    QString pdf;
    std::filesystem::path profile;
    QString id{QStringLiteral("book-1")};

    explicit Book(const char* fixture) {
        require(folder.isValid(), "A temporary folder is required.");
        pdf = folder.filePath(QStringLiteral("book.pdf"));
        put(fixture);
        profile = fsPath(folder.filePath(QStringLiteral("library.sqlite3")));
        atlas::index::SqliteLibraryIndex index{profile};
        index.registerOpenedFile(id.toStdString(), fsPath(pdf));
    }
    // Another program saves the file: new content, new time.
    void put(const char* fixture) const {
        QFile::remove(pdf);
        require(QFile::copy(QStringLiteral(ATLAS_FIXTURE_DIR "/") + QString::fromLatin1(fixture), pdf), "Copying the fixture.");
        QFile file{pdf};
        file.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
        require(file.open(QIODevice::ReadWrite), "Opening the copy.");
        static int minutes = 0;
        file.setFileTime(QDateTime::currentDateTime().addSecs(-60 * ++minutes), QFileDevice::FileModificationTime);
    }
};

void runSql(const Book& book, const char* sql) {
    sqlite3* db = nullptr;
    require(sqlite3_open(atlas::storage::pathToUtf8(book.profile).c_str(), &db) == SQLITE_OK, "The library file.");
    sqlite3_busy_timeout(db, 5000); // the worker may still be writing
    atlas::storage::execute(db, sql);
    sqlite3_close(db);
}

Annotation stroke(double x) {
    Annotation a;
    a.kind = Kind::ink;
    a.strokes = {Stroke{{{x, 0.5}, {x + 0.1, 0.6}}, {}}};
    return a;
}

void open(AnnotationDocument& document, const Book& book) {
    document.attach(book.pdf, book.id);
    waitFor([&] { return document.status() != QStringLiteral("loading"); }, "opening");
}
void settle(const AnnotationDocument& document) {
    waitFor([&] { return !document.editor().hasUnstored(); }, "storing");
}

// A full disk: what was drawn stays on the page and is stored when there is room again.
void checkFullDisk() {
    Book book{"A001_simple_text.pdf"};
    AnnotationService service{book.profile};
    AnnotationDocument document;
    document.setService(&service);
    open(document, book);
    require(!document.add(stroke(0.1)).empty(), "Drawn.");
    settle(document);
    runSql(book, "CREATE TRIGGER full BEFORE INSERT ON annotations BEGIN SELECT RAISE(ABORT, 'full'); END");
    require(!document.add(stroke(0.3)).empty() && !document.add(stroke(0.5)).empty() && document.storing(), "Closing waits.");
    waitFor([&] { return document.notStored(); }, "the failed store");
    require(!document.add(stroke(0.7)).empty() && document.count() == 4 && document.canUndo() && document.editable(), "The work goes on.");
    runSql(book, "DROP TRIGGER full");
    document.retryStore();
    waitFor([&] { return !document.storing() && !document.notStored(); }, "the second try");
    AnnotationDocument again;
    again.setService(&service);
    open(again, book);
    require(again.count() == 4, "All of it is stored.");
}

// The same file open under two paths: what is drawn in either one is stored.
void checkTwoAtOnce() {
    Book book{"A001_simple_text.pdf"};
    AnnotationService service{book.profile};
    AnnotationDocument one, two;
    for (auto* document : {&one, &two}) {
        document->setService(&service);
        open(*document, book);
    }
    for (int i = 0; i < 5; ++i) {
        require(!one.add(stroke(0.1)).empty() && !two.add(stroke(0.4)).empty(), "Both are drawn in.");
        waitFor([&] { return !one.storing() && !two.storing(); }, "both");
    }
    require(!one.notStored() && !two.notStored(), "Neither is stuck.");
    AnnotationDocument again;
    again.setService(&service);
    open(again, book);
    require(again.count() == 10, "Every stroke is stored.");
}

void checkBook() {
    Book book{"A020_annotations.pdf"};
    std::string mine;
    {
        AnnotationService service{book.profile};
        AnnotationDocument document;
        document.setService(&service);
        document.setProperty("author", QStringLiteral("قاری"));
        QSet<int> pages;
        QObject::connect(&document, &AnnotationDocument::pagesChanged, [&](const QSet<int>& p) { pages.unite(p); });
        open(document, book);
        require(document.status() == QStringLiteral("ready") && document.count() == 19 && document.unsavedCount() == 0,
                "The PDF's annotations are there.");
        require(pages == QSet<int>({0, 1, 2}), "Every page with annotations is redrawn.");

        // Several strokes at once, faster than they can be stored.
        for (int i = 0; i < 40; ++i) mine = document.add(stroke(0.01 * i));
        require(document.count() == 59 && !mine.empty(), "Drawing does not wait for the store.");
        settle(document);
        require(document.editor().find(mine)->author == "قاری" && !document.editor().find(mine)->created.empty(),
                "New ones carry the reader's name and the time.");

        document.select({mine});
        require(document.duplicateSelected() && document.selection().size() == 1 && document.selected().front() != mine,
                "The copy is selected.");
        require(document.removeSelected() && document.selection().isEmpty() && document.undo() && document.undo(), "Undo.");
        require(document.count() == 59, "Undo takes the copy back.");
        require(document.beginErase(0, 6, {600, 800}, false), "Erasing.");
        const Point path[] = {{0.05, 0.55}};
        document.extendErase(path);
        document.endErase(false);
        require(document.count() == 59, "A cancelled eraser changes nothing.");
        document.add(stroke(0.8)); // not waited for: closing must store it
    }
    AnnotationService service{book.profile};
    AnnotationDocument document;
    document.setService(&service);
    open(document, book);
    require(document.count() == 60 && document.unsavedCount() == 41, "Nothing is lost when a book is closed at once.");

    // Edit one of the PDF's, then the PDF loses it.
    std::string highlight;
    for (const auto* a : document.editor().all()) {
        if (a->pdfName == "hl-1") highlight = a->id;
    }
    document.select({highlight});
    require(document.styleSelected({{QStringLiteral("color"), QColor{0, 128, 0}}}), "Colour.");
    require(document.editor().find(highlight)->state == StorageState::localOverride
                && document.editor().pdfVersion(highlight)->color == 0xFFCC00FFu,
            "A change is Atlas's until it is saved.");
    settle(document);
    document.detach();
    require(document.status() == QStringLiteral("none") && document.count() == 0, "Closed.");

    book.put("A001_simple_text.pdf"); // the reader said it is the same book
    open(document, book);
    require(document.status() == QStringLiteral("ready") && document.conflictCount() == 1 && document.count() == 42,
            "The reader's work stays, and the changed one asks: " + std::to_string(document.count()));
    document.resolve(QString::fromStdString(highlight), false);
    waitFor([&] { return document.status() != QStringLiteral("loading"); }, "resolving");
    require(document.conflictCount() == 0 && document.count() == 41, "Taking the PDF's side lets it go.");
}

// Several at once: cut and paste, locks, order on the page, other kinds of mark.
void checkSeveral() {
    Book book{"A020_annotations.pdf"};
    AnnotationService service{book.profile};
    AnnotationDocument document;
    document.setService(&service);
    open(document, book);
    QStringList refusals;
    QObject::connect(&document, &AnnotationDocument::refused, [&](const QString& reason) { refusals << reason; });
    const auto box = [&](const std::string& id) { return document.editor().find(id)->rect; };
    const auto shape = [](double left, double top) {
        Annotation a;
        a.kind = Kind::rectangle;
        a.rect = {left, top, left + 0.1, top + 0.1};
        return a;
    };
    const std::string a = document.add(shape(0.1, 0.1));
    const std::string b = document.add(shape(0.4, 0.3));
    const std::string c = document.add(shape(0.8, 0.5));

    document.select({a, b, c});
    require(document.selectionInfo().value(QStringLiteral("movable")).toInt() == 3, "Three that can be moved.");
    require(document.alignSelected(QStringLiteral("top")) && std::abs(box(c).top - box(a).top) < 1e-9 && document.undo(), "One top edge.");
    require(!document.alignSelected(QStringLiteral("sideways")), "No such edge.");
    require(document.distributeSelected(false) && document.undo(), "Even gaps.");
    require(document.matchSelected(QStringLiteral("both")) || refusals.isEmpty(), "One size: nothing to refuse.");

    // Cut here, back to the same place; then where the page was clicked.
    const int count = document.count();
    document.select({a, b});
    require(document.cutSelected() && document.count() == count - 2, "Cut.");
    require(document.pasteInPlace(0) && document.count() == count, "Paste in Place.");
    const Rect first = box(document.selected().front());
    require(std::abs(first.left - 0.1) < 1e-6 && std::abs(first.top - 0.1) < 1e-6, "Where it was.");
    require(document.pasteAt(1, {0.5, 0.5}) && document.count() == count + 2, "Paste on another page.");
    const Rect left = box(document.selected().front());
    const Rect right = box(document.selected().back());
    require(std::abs((std::min(left.left, right.left) + std::max(left.right, right.right)) / 2 - 0.5) < 1e-6, "Around the click.");

    document.select({c});
    require(document.lockSelected(true) && !document.removeSelected() && !document.cutSelected() && document.editor().find(c) != nullptr
                && refusals.last() == QStringLiteral("locked"),
            "A locked one stays.");
    require(document.lockSelected(false) && document.removeSelected(), "Unlocked, it goes.");

    // A stamp cannot be pasted, so it is not cut.
    std::string stamp, highlight;
    for (const auto* one : document.editor().all()) {
        if (one->pdfRef == "20 0 R") stamp = one->id;
        if (one->pdfName == "hl-1") highlight = one->id;
    }
    document.select({stamp, highlight});
    require(!document.cutSelected() && refusals.last() == QStringLiteral("readOnly") && document.editor().find(stamp) != nullptr, "Nothing is lost by Cut.");
    document.select({highlight});
    require(document.markSelectedAs(QStringLiteral("squiggly")) && document.editor().find(highlight)->kind == Kind::squiggly
                && !document.editor().find(highlight)->contents.empty(),
            "Another kind of mark, with its note.");
    require(document.selectPage(1) && document.selection().size() >= 2, "Everything on a page.");
    settle(document);
    require(!document.notStored(), "All of it is stored.");
}

void checkConflictKept() {
    Book book{"A020_annotations.pdf"};
    AnnotationService service{book.profile};
    AnnotationDocument document;
    document.setService(&service);
    open(document, book);
    std::string note;
    for (const auto* a : document.editor().all()) {
        if (a->contents == "first thought") note = a->id;
    }
    document.select({note});
    require(document.styleSelected({{QStringLiteral("color"), QColor{Qt::red}}}), "Colour.");
    settle(document);
    document.detach();
    book.put("A001_simple_text.pdf");
    open(document, book);
    require(document.conflictCount() == 1, "One conflict.");
    document.resolve(QString::fromStdString(note), true);
    waitFor([&] { return document.status() != QStringLiteral("loading"); }, "resolving");
    const auto* kept = document.editor().find(note);
    require(kept != nullptr && kept->state == StorageState::localOnly && kept->contents == "first thought", "Kept as Atlas's own.");
}

// An older copy of the book comes back after a save.
void checkOlderCopy() {
    Book book{"A020_annotations.pdf"};
    AnnotationService service{book.profile};
    AnnotationDocument document;
    document.setService(&service);
    open(document, book);
    for (int i = 0; i < 5; ++i) document.add(stroke(0.1 * i));
    settle(document);
    document.detach();
    service.waitForIdle();
    { // as after a save: the PDF has them under Atlas's names
        SqliteAnnotationStore store{book.profile};
        auto known = store.load("book-1");
        for (auto& a : known.stored.annotations) {
            if (a.state != StorageState::localOnly) continue;
            a.state = StorageState::embedded;
            a.pdfName = a.id;
            a.pdfIndex = static_cast<std::uint32_t>(a.order);
        }
        store.replace("book-1", known.stored.revision, {known.stored.annotations, known.stored.pdfVersions, {"another copy", known.source.fileId, 3}, {}});
    }
    int left = 0;
    QObject::connect(&document, &AnnotationDocument::pdfFollowed, [&](int, int, int, int gone) { left = gone; });
    open(document, book);
    const auto removed = document.editor().all().back()->id;
    require(document.editor().pdfVersion(removed) == nullptr, "The last one is gone from the PDF.");
    require(left == 5 && document.leftCount() == 5 && document.count() == 24, "Nothing goes without a word: " + std::to_string(document.count()));
    require(document.editor().saveSnapshot().refusal == "resolveFirst", "A save waits for the answer.");
    document.resolveLeft(true);
    waitFor([&] { return document.status() != QStringLiteral("loading"); }, "keeping");
    require(document.leftCount() == 0 && document.unsavedCount() == 5 && document.count() == 24, "All are kept at once.");

    // Removing them all is one step back.
    document.detach();
    service.waitForIdle();
    {
        SqliteAnnotationStore store{book.profile};
        auto known = store.load("book-1");
        for (auto& a : known.stored.annotations) {
            if (a.state != StorageState::localOnly) continue;
            a.state = StorageState::conflict;
            a.pdfName = a.id;
            a.pdfIndex = static_cast<std::uint32_t>(a.order);
        }
        store.replace("book-1", known.stored.revision, {known.stored.annotations, known.stored.pdfVersions, known.source, {}});
    }
    open(document, book);
    require(document.leftCount() == 5, "They ask again.");
    document.resolveLeft(false);
    waitFor([&] { return document.status() != QStringLiteral("loading"); }, "removing");
    require(document.count() == 19 && document.leftCount() == 0, "All are removed.");
    require(document.undo() && document.count() == 24 && document.unsavedCount() == 5, "Undo brings them back.");
    settle(document);
}

// A stored comment that cannot be read any more does not take the others with it.
void checkDamagedRow() {
    Book book{"A020_annotations.pdf"};
    AnnotationService service{book.profile};
    AnnotationDocument document;
    document.setService(&service);
    open(document, book);
    std::string highlight;
    for (const auto* a : document.editor().all()) {
        if (a->pdfName == "hl-1") highlight = a->id;
    }
    document.select({highlight});
    require(document.styleSelected({{QStringLiteral("color"), QColor{0, 128, 0}}}), "One of the PDF's is changed.");
    const std::string broken = document.add(stroke(0.1));
    const std::string first = document.add(stroke(0.3));
    const std::string second = document.add(stroke(0.5));
    settle(document);
    document.detach();
    service.waitForIdle();
    {
        sqlite3* db = atlas::storage::openProfile(book.profile, 6);
        atlas::storage::execute(db, ("UPDATE annotations SET geometry = x'00' WHERE annotation_id = '" + broken + "'").c_str());
        atlas::storage::execute(db, ("UPDATE annotation_pdf_versions SET geometry = x'00' WHERE annotation_id = '" + highlight + "'").c_str());
        atlas::storage::execute(db, ("UPDATE annotations SET draw_order = (SELECT draw_order FROM annotations WHERE annotation_id = '" + first
                                     + "') WHERE annotation_id = '" + second + "'").c_str());
        sqlite3_close_v2(db);
    }
    open(document, book);
    require(document.status() == QStringLiteral("ready") && document.property("damagedCount").toInt() == 1, "It is said once.");
    require(document.count() == 21 && document.editor().find(broken) == nullptr && document.editor().find(first) != nullptr
                && document.editor().find(second) != nullptr,
            "The others are there: " + std::to_string(document.count()));
    require(document.editor().find(highlight)->state == StorageState::conflict && document.editor().pdfVersion(highlight) != nullptr
                && document.editor().find(highlight)->color == 0x008000FFu,
            "What the PDF had is read from it again, and the reader chooses.");
    require(!document.add(stroke(0.7)).empty(), "Drawing goes on.");
    settle(document);
    document.detach();
    open(document, book);
    require(document.count() == 22 && document.property("damagedCount").toInt() == 0, "Not a second time.");
}

// Words finished during a save, for a comment that is gone when it is done.
void checkWordsDuringSave() {
    Book book{"A020_annotations.pdf"};
    AnnotationService service{book.profile};
    AnnotationDocument document;
    document.setService(&service);
    open(document, book);
    std::string note;
    for (const auto* a : document.editor().all()) {
        if (a->contents == "first thought") note = a->id;
    }
    bool ready = false;
    document.beginSave([&](std::optional<SaveSnapshot>) { ready = true; });
    waitFor([&] { return ready; }, "the save");
    const QString id = QString::fromStdString(note);
    require(document.setContents(id, QStringLiteral("پہلی بات")) && document.reply(id, QStringLiteral("answer")).isEmpty(), "Both wait.");
    book.put("A001_simple_text.pdf");
    document.endSave(true);
    waitFor([&] { return !document.isSaving() && !document.storing(); }, "after the save");
    const auto all = document.editor().all();
    require(all.size() == 2 && all[0]->contents == "پہلی بات" && all[1]->contents == "answer" && all[0]->kind == Kind::note,
            "The words are kept as notes: " + std::to_string(all.size()));
}

void checkUnreadPdf() {
    Book book{"A008_password_rc4_40.pdf"};
    AnnotationService service{book.profile};
    AnnotationDocument document;
    document.setService(&service);
    open(document, book);
    require(document.status() == QStringLiteral("pdfUnread") && document.editable(), "Notes work on a PDF that cannot be read.");
    require(!document.add(stroke(0.3)).empty(), "Drawing on it.");
    settle(document);
}

} // namespace

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen"); // copying comments uses the clipboard
    QGuiApplication app{argc, argv};
    if (atlas::app::QpdfInspector::locate().isEmpty()) {
        std::cout << "qpdf not found; annotation document tests skipped.\n";
        return 0;
    }
    try {
        checkBook();
        checkSeveral();
        checkTwoAtOnce();
        checkFullDisk();
        checkConflictKept();
        checkOlderCopy();
        checkDamagedRow();
        checkWordsDuringSave();
        checkUnreadPdf();
    } catch (const std::exception& error) {
        std::cerr << "Annotation document test failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "Annotation document: opening, drawing, closing and conflicts passed.\n";
    return 0;
}
