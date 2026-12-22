// PDFs that were cut, scrambled or made to do harm. Each is opened as a reader would and,
// where it opens, read, searched, commented on and saved. Atlas says that it cannot, or it
// can: it never crashes, never hangs, and never leaves a file worse than it was.
// `--random <first seed> <how many>` tries many more.

#include "../annotations/ReaderWindow.h"

#include "app/bookmarks/BookmarkModel.h"
#include "app/document/QpdfAnnotationReader.h"

#include <QDir>
#include <QElapsedTimer>

#include <algorithm>
#include <array>
#include <random>

namespace {

using namespace atlas::testing;

QByteArray bytesOf(const QString& path) {
    QFile file{path};
    require(file.open(QIODevice::ReadOnly), "A file is read.");
    return file.readAll();
}

// One to six kinds of harm, the same for the same seed.
QByteArray harmed(QByteArray pdf, std::uint32_t seed) {
    std::mt19937 random{seed};
    const auto pick = [&random](qsizetype n) { return std::uniform_int_distribution<qsizetype>{0, std::max<qsizetype>(1, n) - 1}(random); };
    static const std::array<QByteArray, 12> numbers{"0", "-1", "99999999999999999999", "2147483647", "-2147483648", "1e30", "0.0000001", "4294967296",
                                                    "65536", "null", "[]", "(x)"};
    static const std::array<QByteArray, 10> pieces{"<<", ">>", "[", "]", "endobj", "stream\n", "endstream", "/Kids [1 0 R]", "/Parent 3 0 R", "1 0 R"};
    for (qsizetype times = 1 + pick(6); times > 0 && !pdf.isEmpty(); --times) {
        const qsizetype at = pick(pdf.size());
        switch (pick(9)) {
        case 0: pdf.truncate(at); break;
        case 1: pdf[at] = static_cast<char>(pick(256)); break;
        case 2: for (int i = 0; i < 20; ++i) pdf[pick(pdf.size())] = static_cast<char>(pick(256)); break;
        case 3: pdf.remove(at, 1 + pick(200)); break;
        case 4: pdf.insert(pick(pdf.size()), pdf.mid(at, 1 + pick(400))); break;
        case 5: pdf.insert(at, pieces[static_cast<std::size_t>(pick(std::ssize(pieces)))]); break;
        default: { // another number, or another object, where one stands
            qsizetype from = at;
            while (from < pdf.size() && !(pdf[from] >= '0' && pdf[from] <= '9')) ++from;
            qsizetype to = from;
            while (to < pdf.size() && pdf[to] >= '0' && pdf[to] <= '9') ++to;
            if (from == to) break;
            pdf.replace(from, to - from, pick(2) ? QByteArray::number(pick(30)) : numbers[static_cast<std::size_t>(pick(std::ssize(numbers)))]);
        }
        }
    }
    return pdf;
}

struct Desk final {
    QTemporaryDir folder;
    std::filesystem::path profile{fsPath(folder.filePath(QStringLiteral("library.sqlite3")))};
    atlas::index::SqliteLibraryIndex index{profile};
    ReaderController controller{fsPath(folder.filePath(QStringLiteral("profile")))};
    AnnotationService notesService{profile};
    BookmarkService bookmarkService{profile};
    QQuickWindow window;
    View* view{new View};
    int opened{}, unshown{}, refused{}, saved{};

    Desk() {
        window.resize(700, 800);
        view->setParentItem(window.contentItem());
        view->setSize({700, 800});
        view->setController(&controller);
        view->setActive(true);
        window.show();
    }
    ~Desk() { delete view; }

    void tryOne(const QByteArray& pdf, const std::string& name) {
        const QString path = folder.filePath(QStringLiteral("book-%1.pdf").arg(opened + refused));
        {
            QFile file{path};
            require(file.open(QIODevice::WriteOnly) && file.write(pdf) == pdf.size(), "A harmed file is written.");
        }
        const std::string id = "book-" + std::to_string(opened + refused);
        index.registerOpenedFile(id, fsPath(path));
        controller.openLocalFile(QUrl::fromLocalFile(path));
        const auto status = [this] { return controller.data(controller.index(0), ReaderController::StatusRole).toString(); };
        waitFor([&] { return controller.rowCount() == 1 && status() != QStringLiteral("loading") && status() != QStringLiteral("queued"); }, (name + ": opening").c_str());
        if (status() != QStringLiteral("ready")) {
            ++refused;
            leave(path);
            return;
        }
        ++opened;
        AnnotationDocument notes;
        BookmarkModel bookmarks;
        notes.setService(&notesService);
        bookmarks.setService(&bookmarkService);
        notes.setProperty("joinStrokesMs", 0);
        view->setSessionId(controller.data(controller.index(0), ReaderController::SessionIdRole).toULongLong());
        view->setAnnotations(&notes);
        waitFor([&] { return !view->loading() || !view->errorKey().isEmpty(); }, (name + ": the pages").c_str());
        if (!view->errorKey().isEmpty()) { // said where the pages would be
            ++unshown;
            view->setAnnotations(nullptr);
            leave(path);
            return;
        }
        notes.attach(path, QString::fromStdString(id));
        waitFor([&] { return notes.status() != QStringLiteral("loading"); }, (name + ": the comments").c_str());
        for (int page = 1; page <= std::min(4, view->pageCount()); ++page) {
            view->goToPage(page);
            settle(25);
            view->selectAllOnPage();
        }
        waitFor([&] { return view->property("textReady").toBool(); }, (name + ": the text").c_str());
        bookmarks.attach(path, view->outline(), view->pageCount());
        waitFor([&] { return bookmarks.status() != QStringLiteral("loading"); }, (name + ": the bookmarks").c_str());
        view->find(QStringLiteral("a"), 0);
        waitFor([&] { return !view->searching(); }, (name + ": searching").c_str());
        if (notes.editable() && view->pageCount() > 0) work(path, notes, bookmarks, name);
        view->setAnnotations(nullptr);
        leave(path);
    }

    void work(const QString& path, AnnotationDocument& notes, BookmarkModel& bookmarks, const std::string& name) {
        Annotation box;
        box.kind = Kind::rectangle;
        box.rect = {0.2, 0.2, 0.4, 0.4};
        box.contents = "kept";
        const std::string mine = notes.add(box);
        if (mine.empty()) return;
        if (!bookmarks.editable()) return; // the reader is told why, and nothing is written
        const QByteArray before = bytesOf(path);
        bool finished = false, good = false;
        const auto done = QObject::connect(&bookmarks, &BookmarkModel::saveFinished, [&](bool ok, const QString&, bool, int, int, int) { finished = true; good = ok; });
        bookmarks.save(false, &notes);
        waitFor([&] { return finished && !bookmarks.saving(); }, (name + ": saving").c_str());
        QObject::disconnect(done);
        if (!good) {
            require(bytesOf(path) == before, name + ": a refused save leaves the file as it was.");
            return;
        }
        ++saved;
        const auto reading = QpdfAnnotationReader::read(QpdfInspector::locate(), path, {});
        require(reading.ok && std::ranges::any_of(reading.annotations, [](const Annotation& a) { return a.contents == "kept"; }), name + ": what was saved is in the file.");
    }

    void leave(const QString& path) {
        controller.closeAt(0);
        waitFor([&] { return controller.rowCount() == 0; }, "closing");
        settle(5);
        QFile::remove(path);
    }
};

// A profile with damaged places. The start says so, or what cannot be read is said when its
// book is opened; the book itself opens, and nothing falls over.
void checkProfiles(std::uint32_t first, std::uint32_t many, bool tell) {
    QTemporaryDir folder;
    const QString pdf = folder.filePath(QStringLiteral("book.pdf"));
    const QString file = folder.filePath(QStringLiteral("library.sqlite3"));
    require(QFile::copy(QStringLiteral(ATLAS_FIXTURE_DIR "/A003_outlines_links.pdf"), pdf), "A book.");
    QVariantList outline;
    for (int i = 0; i < 30; ++i) {
        outline.push_back(QVariantMap{{QStringLiteral("key"), QString::number(i)}, {QStringLiteral("title"), QStringLiteral("Chapter %1").arg(i)},
                                      {QStringLiteral("page"), 0}, {QStringLiteral("position"), i}, {QStringLiteral("hasPoint"), true}, {QStringLiteral("fy"), 0.1}});
    }
    struct Both final {
        AnnotationService notesService;
        BookmarkService bookmarkService;
        AnnotationDocument notes;
        BookmarkModel bookmarks;
        Both(const std::filesystem::path& profile, const QString& book, const QVariantList& chapters) : notesService{profile}, bookmarkService{profile} {
            notes.setService(&notesService);
            bookmarks.setService(&bookmarkService);
            bookmarks.attach(book, chapters, 3);
            waitFor([&] { return bookmarks.status() != QStringLiteral("loading"); }, "the bookmarks");
            notes.attach(book, QStringLiteral("book"));
            waitFor([&] { return notes.status() != QStringLiteral("loading"); }, "the comments");
        }
        void add(int n) {
            Annotation box;
            box.kind = n % 2 ? Kind::rectangle : Kind::note;
            box.rect = {0.1, 0.02 * (n % 40), 0.15, 0.02 * (n % 40) + 0.01};
            box.contents = std::string(static_cast<std::size_t>(20 + n * 7), 'w');
            notes.add(box);
            bookmarks.addBookmark(-1, false, QStringLiteral("Mine %1").arg(n), {{QStringLiteral("page"), 1}, {QStringLiteral("fy"), 0.3}});
        }
        void settled() {
            waitFor([&] { return (!notes.storing() || notes.notStored()) && (!bookmarks.storing() || bookmarks.notStored()); }, "storing");
        }
    };
    atlas::index::SqliteLibraryIndex{fsPath(file)}.registerOpenedFile("book", fsPath(pdf));
    {
        Both good{fsPath(file), pdf, outline};
        require(good.notes.editable() && good.bookmarks.editable(), "The sound profile opens.");
        for (int n = 0; n < 60; ++n) good.add(n);
        good.settled();
    }
    const QByteArray sound = bytesOf(file);
    int stopped = 0, partly = 0, whole = 0;
    for (std::uint32_t seed = first; seed < first + many; ++seed) {
        if (tell) std::cerr << "Profile " << seed << '\n';
        std::mt19937 random{seed};
        const auto pick = [&random](qsizetype n) { return std::uniform_int_distribution<qsizetype>{0, n - 1}(random); };
        QByteArray bytes = sound;
        const qsizetype pages = bytes.size() / 4096;
        for (qsizetype times = 1 + pick(4); times > 0; --times) {
            const qsizetype page = pick(pages) * 4096;
            switch (pick(5)) {
            case 0: for (int i = 0; i < 40; ++i) bytes[page + pick(4096)] = static_cast<char>(pick(256)); break;
            case 1: for (qsizetype i = 0; i < 4096; ++i) bytes[page + i] = 0; break;
            case 2: bytes.replace(page, 4096, bytes.mid(pick(pages) * 4096, 4096)); break;
            case 3: bytes[page + pick(12)] = static_cast<char>(pick(256)); break; // what the page says of itself
            default: bytes[pick(bytes.size())] = static_cast<char>(pick(256));
            }
        }
        if (pick(10) == 0) bytes.truncate((1 + pick(pages)) * 4096);
        for (const char* tail : {"-journal", "-wal", "-shm"}) QFile::remove(file + QString::fromLatin1(tail));
        {
            QFile out{file};
            require(out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size(), "A harmed profile.");
        }
        try {
            const auto books = atlas::index::SqliteLibraryIndex{fsPath(file)}.allRecords();
            require(books.size() < 1000, "The list of books ends.");
        } catch (const atlas::index::ProfileError&) {
            ++stopped; // said at the start, with a copy to go back to
            continue;
        } catch (const std::exception&) {
            // the Library says that it cannot be read
        }
        Both book{fsPath(file), pdf, outline};
        if (book.notes.editable()) book.add(static_cast<int>(100 + seed % 50));
        book.settled();
        ++(book.notes.editable() && book.bookmarks.editable() ? whole : partly);
    }
    std::cout << "Damaged profiles: " << stopped << " said at the start, " << partly << " in the book, " << whole << " opened\n";
}

} // namespace

int main(int argc, char** argv) {
    QGuiApplication app{argc, argv};
    try {
        std::uint32_t first = 1, many = 60;
        const bool asked = app.arguments().size() == 4 && app.arguments().at(1) == QStringLiteral("--random");
        if (asked) {
            first = app.arguments().at(2).toUInt();
            many = app.arguments().at(3).toUInt();
        }
        std::vector<QByteArray> books;
        for (const auto& info : QDir{QStringLiteral(ATLAS_FIXTURE_DIR)}.entryInfoList({QStringLiteral("*.pdf")}, QDir::Files, QDir::Name)) books.push_back(bytesOf(info.absoluteFilePath()));
        checkProfiles(first, many, asked);
        Desk desk;
        QElapsedTimer clock;
        qint64 slowest = 0;
        for (std::uint32_t seed = first; seed < first + many; ++seed) {
            const std::string name = "Seed " + std::to_string(seed);
            if (asked) std::cerr << name << '\n'; // the last one named is the one that ended it
            clock.start();
            const QByteArray pdf = harmed(books[seed % books.size()], seed);
            try {
                desk.tryOne(pdf, name);
            } catch (...) {
                if (asked) { // to look into it
                    QFile kept{QDir::temp().filePath(QStringLiteral("atlas-harmed-%1.pdf").arg(seed))};
                    if (kept.open(QIODevice::WriteOnly) && kept.write(pdf) == pdf.size()) std::cerr << "Kept as " << kept.fileName().toStdString() << '\n';
                }
                throw;
            }
            slowest = std::max(slowest, clock.elapsed());
        }
        std::cout << "Damaged files: " << desk.opened << " opened (" << desk.unshown << " without pages), " << desk.refused << " refused, " << desk.saved << " saved, the slowest took " << slowest << " ms\n";
    } catch (const std::exception& error) {
        std::cerr << "Damaged files test failed: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
