// The Library's search looks inside the view that is open: Favorites and Recent too.
#include "app/library/LibraryController.h"
#include "app/index/SqliteLibraryIndex.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QUrl>

#include <functional>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

bool waitFor(const std::function<bool()>& done) {
    for (QDeadlineTimer limit{5000}; !limit.hasExpired(); QCoreApplication::processEvents(QEventLoop::AllEvents, 20)) {
        if (done()) return true;
    }
    return done();
}
} // namespace

int main(int argc, char** argv) {
    QCoreApplication app{argc, argv};
    try {
        using atlas::app::LibraryController;
        QTemporaryDir folder;
        require(folder.isValid(), "A temporary folder.");
        const std::filesystem::path root{folder.path().toStdWString()};
        const auto database = root / "library.sqlite3";
        {
            atlas::index::SqliteLibraryIndex index{database};
            index.registerRoot({"root", root / "books", atlas::index::LibraryRootAvailability::available, 0, std::nullopt, 0});
            for (const char* id : {"one", "two", "three"}) {
                index.upsertRecord({id, root / "books" / (std::string{id} + ".pdf"), std::string{"History "} + id, "",
                                    atlas::document::Availability::available}, "root");
            }
        }
        LibraryController library{database};
        require(waitFor([&] { return library.rowCount() == 3; }), "Every book is listed.");
        library.setFavorite(QStringLiteral("two"), true);
        library.setProperty("viewMode", static_cast<int>(LibraryController::Favorites));
        require(waitFor([&] { return library.rowCount() == 1; }), "One favorite.");
        library.setProperty("query", QStringLiteral("History"));
        for (QDeadlineTimer settle{600}; !settle.hasExpired();) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        require(library.rowCount() == 1, "A search in Favorites stays in Favorites.");
        library.setProperty("viewMode", static_cast<int>(LibraryController::AllBooks));
        require(waitFor([&] { return library.rowCount() == 3; }), "All books are searched again.");
        // By name as a reader sorts, and one folder can be taken out while a scan runs.
        library.setProperty("query", QString{});
        {
            atlas::index::SqliteLibraryIndex index{database};
            std::filesystem::create_directories(root / "volumes");
            index.registerRoot({"volumes", root / "volumes", atlas::index::LibraryRootAvailability::available, 0, std::nullopt, 0});
            for (const char* name : {"Volume 10", "volume 2", "باب", "أدب", "تاريخ"}) {
                const QString file = QString::fromUtf8(name) + QStringLiteral(".pdf");
                QFile made{folder.filePath(QStringLiteral("volumes/") + file)};
                require(made.open(QIODevice::WriteOnly), "A file.");
                index.upsertRecord({name, root / "volumes" / file.toStdWString(), "", "", atlas::document::Availability::available}, "volumes");
            }
        }
        library.setProperty("selectedRootId", QStringLiteral("volumes"));
        require(waitFor([&] { return library.rowCount() == 5; }), "The folder's books.");
        QStringList names;
        for (int row = 0; row < 5; ++row) names.append(library.data(library.index(row), LibraryController::FileStemRole).toString());
        const auto before = [&](const QString& a, const QString& b) { return names.indexOf(a) < names.indexOf(b); };
        require(before(QStringLiteral("volume 2"), QStringLiteral("Volume 10")), "Volume 2 comes before volume 10.");
        require(before(QStringLiteral("Volume 10"), QStringLiteral("أدب")), "Arabic is not mixed in among the Latin letters.");
        require(before(QStringLiteral("أدب"), QStringLiteral("باب")) && before(QStringLiteral("باب"), QStringLiteral("تاريخ")), "Arabic by its alphabet.");
        library.rescan();
        library.removeRoot(QStringLiteral("volumes"));
        require(library.selectedRootId().isEmpty(), "The folder is no longer shown.");
        require(waitFor([&] { return !library.scanning() && library.rootCount() == 1 && library.rowCount() == 3; }), "It is gone and the rest stays.");
        require(QFile::exists(folder.filePath(QStringLiteral("volumes/Volume 10.pdf"))), "No file is touched.");
        // A folder added while a scan runs is taken in, and its books come after the scan.
        std::filesystem::create_directories(root / "more");
        library.rescan();
        require(library.scanning(), "A scan runs.");
        library.addRoot(QUrl::fromLocalFile(folder.filePath(QStringLiteral("more"))));
        require(waitFor([&] { return !library.scanning() && library.rootCount() == 2; }), "The folder is there.");
        std::cout << "library controller tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
