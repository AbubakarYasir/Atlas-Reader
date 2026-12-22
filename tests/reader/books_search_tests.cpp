// Searching several books: the open ones and those in a folder, with a protected and a
// damaged one among them.

#include "app/reader/BooksSearch.h"
#include "app/reader/ReaderController.h"

#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QPainter>
#include <QPdfWriter>
#include <QTemporaryDir>

#include <filesystem>
#include <iostream>
#include <stdexcept>

using atlas::app::BooksSearch;
using atlas::app::ReaderController;

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

template <typename Done> void waitFor(Done done, const char* what) {
    QDeadlineTimer limit{20000};
    while (!done()) {
        require(!limit.hasExpired(), std::string{"Timed out: "} + what);
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
}

void book(const QString& path, const QStringList& pages) {
    QPdfWriter writer{path};
    writer.setResolution(72);
    QPainter painter{&writer};
    QFont font{QStringLiteral("Arial")};
    font.setPixelSize(20);
    painter.setFont(font);
    for (qsizetype i = 0; i < pages.size(); ++i) {
        if (i > 0) writer.newPage();
        painter.drawText(40, 80, pages[i]);
    }
}

QVariantMap line(const BooksSearch& search, int row) { return search.data(search.index(row), Qt::UserRole).toMap(); }

void checkAll() {
    QTemporaryDir folder;
    const QDir root{folder.path()};
    require(root.mkpath(QStringLiteral("shelf/deep")) && root.mkpath(QStringLiteral("profile")), "Folders.");
    const auto path = [&](const char* name) { return root.filePath(QStringLiteral("shelf/") + QString::fromUtf8(name)); };
    book(path("Volume 10.pdf"), {QStringLiteral("nothing here"), QStringLiteral("the lamp")});
    book(path("Volume 2.pdf"), {QStringLiteral("a lamp and a lamp"), QStringLiteral("page two"), QStringLiteral("LAMP")});
    book(path("deep/كتاب.pdf"), {QStringLiteral("lamp of oil")});
    book(path("Without.pdf"), {QStringLiteral("dark")});
    require(QFile::copy(QStringLiteral(ATLAS_FIXTURE_DIR "/A008_password_rc4_40.pdf"), path("Locked.pdf")), "A protected book.");
    QFile broken{path("Broken.pdf")};
    require(broken.open(QIODevice::WriteOnly) && broken.write("not a pdf") > 0, "A damaged one.");
    broken.close();

    ReaderController controller{std::filesystem::path{root.filePath(QStringLiteral("profile")).toStdU16String()}};
    BooksSearch search{&controller};
    const QString shelf = root.filePath(QStringLiteral("shelf"));
    search.searchFolders(QStringLiteral(" lamp "), 0, {shelf, shelf + QStringLiteral("/deep")});
    require(search.running() && search.query() == QStringLiteral("lamp"), "It runs.");
    waitFor([&] { return !search.running(); }, "the folder");
    require(search.booksTotal() == 6 && search.booksDone() == 6 && search.booksSkipped() == 2, "Six books, once each, two passed over.");
    require(search.found() == 5 && search.booksFound() == 3 && search.rowCount() == 8, "Five results in three books: " + std::to_string(search.found()) + " in " + std::to_string(search.booksFound()) + ", rows " + std::to_string(search.rowCount()));
    require(line(search, 0).value(QStringLiteral("title")) == QStringLiteral("Volume 2") && line(search, 0).value(QStringLiteral("count")).toInt() == 3, "Volume 2 before volume 10.");
    const QVariantMap second = line(search, 2);
    require(second.value(QStringLiteral("page")).toInt() == 0 && second.value(QStringLiteral("nth")).toInt() == 1 && second.value(QStringLiteral("match")) == QStringLiteral("lamp"), "The second on its page.");
    require(line(search, 4).value(QStringLiteral("title")) == QStringLiteral("Volume 10") && line(search, 6).value(QStringLiteral("title")) == QStringLiteral("كتاب"), "Then the folder inside.");

    require(search.bookFrom(-1, 1) == 0 && search.bookFrom(1, 1) == 4 && search.bookFrom(2, -1) == 0 && search.bookFrom(4, -1) == 0 && search.bookFrom(7, 1) == -1 && search.bookFrom(0, -1) == -1,
            "From book to book.");
    search.fold(0, true);
    require(search.rowCount() == 5 && line(search, 0).value(QStringLiteral("folded")).toBool() && line(search, 1).value(QStringLiteral("title")) == QStringLiteral("Volume 10"), "Folded.");
    search.fold(0, false);
    require(search.rowCount() == 8 && line(search, 1).value(QStringLiteral("kind")) == QStringLiteral("hit"), "And open again.");

    search.searchFolders(QStringLiteral("lamp oil"), 8, {shelf});
    waitFor([&] { return !search.running(); }, "all of the words");
    require(search.booksFound() == 1 && search.found() == 2, "All of the words, on one page.");

    controller.openLocalFile(QUrl::fromLocalFile(path("Volume 10.pdf")));
    waitFor([&] { return controller.data(controller.index(0), ReaderController::StatusRole).toString() == QStringLiteral("ready"); }, "opening");
    search.searchOpenBooks(QStringLiteral("lamp"), 0);
    waitFor([&] { return !search.running(); }, "the open books");
    require(search.booksTotal() == 1 && search.found() == 1, "Only what is open.");

    // A new search, or Stop, ends the one before; nothing of it comes in later.
    search.searchFolders(QStringLiteral("lamp"), 0, {shelf});
    search.stop();
    const int rows = search.rowCount();
    QDeadlineTimer wait{400};
    while (!wait.hasExpired()) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    require(!search.running() && search.rowCount() == rows, "Stopped is stopped.");
    search.searchFolders(QString{}, 0, {});
    require(!search.running() && search.rowCount() == 0 && search.query().isEmpty(), "Cleared.");
}

} // namespace

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app{argc, argv};
    QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR") + QStringLiteral("/Fonts/arial.ttf"));
    try {
        checkAll();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << "books search tests passed\n";
    return 0;
}
