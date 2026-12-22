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
