// The Library's search looks inside the view that is open: Favorites and Recent too.
#include "app/library/LibraryController.h"
#include "app/index/SqliteLibraryIndex.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QTemporaryDir>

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
        std::cout << "library controller tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
