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

    // Saved as a table and as quotations; a book that forbids copying gives no text.
    const auto saved = [&](const QString& name, const QVariantMap& one, int withoutText) {
        QString error = QStringLiteral("nothing yet");
        int without = -1;
        const auto told = QObject::connect(&search, &BooksSearch::resultsSaved, [&](const QString& e, const QString&, int n) { error = e; without = n; });
        const QString target = root.filePath(name);
        search.save(QUrl::fromLocalFile(target), one, {{QStringLiteral("title"), QStringLiteral("Results: lamp")}, {QStringLiteral("book"), QStringLiteral("Book")},
                                                       {QStringLiteral("page"), QStringLiteral("Page")}, {QStringLiteral("found"), QStringLiteral("Found")},
                                                       {QStringLiteral("text"), QStringLiteral("Text")}, {QStringLiteral("pageHeading"), QStringLiteral("Page %1")}});
        waitFor([&] { return without >= 0; }, "the file");
        QObject::disconnect(told);
        require(error.isEmpty() && without == withoutText, "Saved: " + error.toStdString() + ", without text " + std::to_string(without));
        QFile file{target};
        require(file.open(QIODevice::ReadOnly), "It is there.");
        return QString::fromUtf8(file.readAll());
    };
    const QString table = saved(QStringLiteral("r.csv"), {}, 0);
    require(table.count(QStringLiteral("\r\n")) == 6 && table.contains(QStringLiteral("\"Book\",\"Page\",\"Found\",\"Text\"")) &&
                table.contains(QStringLiteral("\"Volume 2\",\"3\",\"LAMP\",\"LAMP\"")) && table.contains(QStringLiteral("\"كتاب\",\"1\",\"lamp\",\"lamp of oil\"")), table.toStdString());
    const QString list = saved(QStringLiteral("r.md"), {}, 0);
    require(list.startsWith(QStringLiteral("# Results: lamp\n\n## Volume 2\n\n- Page 1: ")) && list.contains(QStringLiteral("- Page 3: **LAMP**\n")), list.toStdString());
    const QVariantList own{QVariantMap{{QStringLiteral("page"), 4}, {QStringLiteral("label"), QStringLiteral("iv")}, {QStringLiteral("before"), QStringLiteral("a *")}, {QStringLiteral("match"), QStringLiteral("lamp")}}};
    require(saved(QStringLiteral("one.md"), {{QStringLiteral("title"), QStringLiteral("Mine")}, {QStringLiteral("path"), path("Volume 2.pdf")}, {QStringLiteral("hits"), own}}, 0)
                .endsWith(QStringLiteral("## Mine\n\n- Page iv: a \\***lamp**\n")), "One book, by its own page names.");
    require(!saved(QStringLiteral("no.csv"), {{QStringLiteral("title"), QStringLiteral("Mine")}, {QStringLiteral("path"), path("Locked.pdf")}, {QStringLiteral("hits"), own}}, 1)
                 .contains(QStringLiteral("lamp")), "Not allowed, not copied.");

    search.searchFolders(QStringLiteral("lamp oil"), 8, {shelf});
    waitFor([&] { return !search.running(); }, "all of the words");
    require(search.booksFound() == 1 && search.found() == 2, "All of the words, on one page.");
    search.searchFolders(QStringLiteral("lamp page two"), 0, {shelf});
    waitFor([&] { return !search.running(); }, "a phrase over two pages");
    require(search.found() == 1 && line(search, 1).value(QStringLiteral("page")).toInt() == 0 && line(search, 1).value(QStringLiteral("match")) == QStringLiteral("lamp page two"),
            "A phrase over the end of a page: " + line(search, 1).value(QStringLiteral("match")).toString().toStdString());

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
