#include "app/index/ProfileCopies.h"
#include "app/index/SqliteLibraryIndex.h"
#include "core/index/BookSearch.h"

#include <sqlite3.h>

#include <atomic>
#include <cstdint>
#include <chrono>
#include <filesystem>
#include <iterator>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

void require(bool condition, std::string_view message) {
    if (!condition) throw std::runtime_error(std::string{message});
}

class TemporaryDirectory final {
public:
    TemporaryDirectory() {
        static std::atomic<std::uint64_t> sequence{};
        const auto parent = std::filesystem::temp_directory_path();
        for (int attempt = 0; attempt < 100; ++attempt) {
            const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
            path_ = parent / ("atlas-index-test-" + std::to_string(nonce) + "-" + std::to_string(sequence++));
            std::error_code error;
            if (std::filesystem::create_directory(path_, error)) return;
            if (error && error != std::errc::file_exists) {
                throw std::runtime_error("Could not create an isolated index-test directory.");
            }
        }
        throw std::runtime_error("Could not reserve a unique index-test directory.");
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }

    [[nodiscard]] const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

void executeRaw(sqlite3* db, const char* sql) {
    char* error = nullptr;
    if (sqlite3_exec(db, sql, nullptr, nullptr, &error) != SQLITE_OK) {
        const std::string message = error == nullptr ? "SQLite test setup failed" : error;
        sqlite3_free(error);
        throw std::runtime_error(message);
    }
}

[[nodiscard]] sqlite3* openRaw(const std::filesystem::path& path) {
    sqlite3* db = nullptr;
    const auto utf8 = path.generic_u8string();
    const std::string filename{reinterpret_cast<const char*>(utf8.data()), utf8.size()};
    if (sqlite3_open(filename.c_str(), &db) != SQLITE_OK) {
        if (db != nullptr) sqlite3_close_v2(db);
        throw std::runtime_error("Could not open an isolated index-test database.");
    }
    return db;
}

void checkSchema() {
    TemporaryDirectory temporary;
    const auto databasePath = temporary.path() / "profile.sqlite3";
    require(sqlite3_compileoption_used("ENABLE_FTS5") != 0, "The pinned SQLite build must enable FTS5.");

    {
        atlas::index::SqliteLibraryIndex index{databasePath};
        require(index.schemaVersion() == 6, "A new profile must reach the current schema version.");
        index.registerRoot({"root-ar", temporary.path() / "مكتبتي", atlas::index::LibraryRootAvailability::available});
        index.upsertRecord({"book-ar", temporary.path() / "مكتبتي" / "مدخل.pdf", "مدخل إلى القراءة", "مؤلف عربي", atlas::document::Availability::available}, "root-ar");
        index.upsertRecord({"book-ur", temporary.path() / "مكتبتي" / "کتاب.pdf", "کتاب", "مصنف", atlas::document::Availability::available}, "root-ar");
        index.upsertRecord({"book-en", temporary.path() / "مكتبتي" / "research.pdf", "Atlas Research", "Atlas Author", atlas::document::Availability::available}, "root-ar");
        index.setFavorite("book-ar", true);

        require(atlas::index::searchBooks(index.allRecords(), "القراءة").size() == 1, "An Arabic title.");
        require(atlas::index::searchBooks(index.allRecords(), "کتاب").size() == 1, "An Urdu title.");
        require(atlas::index::searchBooks(index.allRecords(), "research").size() == 1, "An English title.");
        require(index.favorites().size() == 1 && index.favorites().front().id == "book-ar", "Favorites must round-trip through the repository.");

        index.upsertRecord({"book-en", temporary.path() / "مكتبتي" / "research.pdf", "Updated Atlas Research", "Atlas Author", atlas::document::Availability::available}, "root-ar");
        require(atlas::index::searchBooks(index.allRecords(), "research").front().title == "Updated Atlas Research", "A new title is found.");
        require(atlas::index::searchBooks(index.allRecords(), "Updated").size() == 1, "New metadata must be searchable.");
        require(atlas::index::searchBooks(index.allRecords(), "Updated Atlas").size() == 1,
            "A multi-word library query must match the corresponding metadata phrase.");
        require(atlas::index::searchBooks(index.allRecords(), "Research\"").size() == 1,
            "Punctuation in the query does not hide a book.");
        require(atlas::index::searchBooks(index.allRecords(), "").empty(), "An empty query must not scan the entire index.");
        require(atlas::index::searchBooks(index.allRecords(), "Updated Atlas Res").size() == 1, "An unfinished last word is enough.");
        require(index.roots().size() == 1, "The root repository must return the configured root.");
        bool rootIdentityConflict = false;
        try {
            index.registerRoot({"root-ar", temporary.path() / "different-root", atlas::index::LibraryRootAvailability::available});
        } catch (const std::runtime_error&) {
            rootIdentityConflict = true;
        }
        require(rootIdentityConflict, "A root identity must not be silently reassigned to another source path.");
        index.setRootAvailability("root-ar", atlas::index::LibraryRootAvailability::offline);
    }

    {
        atlas::index::SqliteLibraryIndex reopened{databasePath};
        require(reopened.schemaVersion() == 6, "Reopening a profile must preserve its schema version.");
        const auto roots = reopened.roots();
        require(roots.size() == 1 && roots.front().availability == atlas::index::LibraryRootAvailability::offline,
            "An offline root must remain in the database after reopening.");
        require(atlas::index::searchBooks(reopened.allRecords(), "القراءة").size() == 1, "Arabic titles are found after reopening.");
        const auto arabicBook = temporary.path() / "مكتبتي" / "مدخل.pdf";
        require(reopened.documentsAtPath(arabicBook) == std::vector<std::string>{"book-ar"},
            "An indexed path resolves to exactly its document.");
        auto upper = temporary.path() / "مكتبتي" / "RESEARCH.PDF";
        require(reopened.documentsAtPath(upper) == std::vector<std::string>{"book-en"},
            "A path differing only in ASCII case resolves when no exact match exists.");
        require(reopened.documentsAtPath(temporary.path() / "elsewhere.pdf").empty(),
            "An unknown path resolves to no document.");
        require(reopened.favorites().size() == 1, "Favorite state must survive reopening.");

        bool identityConflict = false;
        try {
            reopened.upsertRecord({"different-book", temporary.path() / "مكتبتي" / "مدخل.pdf", "Different", "", atlas::document::Availability::available}, "root-ar");
        } catch (const std::runtime_error&) {
            identityConflict = true;
        }
        require(identityConflict, "A path already belonging to another document must not silently be reassigned.");
        require(atlas::index::searchBooks(reopened.allRecords(), "Different").empty(), "A conflicting identity write must roll back the newly inserted document.");
    }
}

void checkFilenameOrdering() {
    TemporaryDirectory temporary;
    const auto databasePath = temporary.path() / "filename-order.sqlite3";
    const auto rootPath = temporary.path() / "library";

    atlas::index::SqliteLibraryIndex index{databasePath};
    index.registerRoot({"root", rootPath, atlas::index::LibraryRootAvailability::available});
    index.upsertRecord({"z-title", rootPath / "Alpha.pdf", "Zebra internal title", "", atlas::document::Availability::available}, "root");
    index.upsertRecord({"a-title", rootPath / "Beta.pdf", "Alpha internal title", "", atlas::document::Availability::available}, "root");
    index.setFavorite("z-title", true);
    index.setFavorite("a-title", true);

    const auto all = index.allRecords();
    require(all.size() == 2 && all[0].id == "z-title" && all[1].id == "a-title",
        "The Library must sort by the visible filename rather than hidden embedded title metadata.");
    const auto root = index.recordsForRoot("root");
    require(root.size() == 2 && root[0].id == "z-title" && root[1].id == "a-title",
        "A folder view must use the same visible-filename ordering as the full Library.");
    const auto favorites = index.favorites();
    require(favorites.size() == 2 && favorites[0].id == "z-title" && favorites[1].id == "a-title",
        "Favorites must use the same visible-filename ordering as normal Library views.");
}

void checkScanGenerationSafety() {
    TemporaryDirectory temporary;
    const auto databasePath = temporary.path() / "scan-state.sqlite3";
    const auto rootPath = temporary.path() / "library";
    const auto bookPath = rootPath / "book.pdf";

    {
        atlas::index::SqliteLibraryIndex index{databasePath};
        index.registerRoot({"root", rootPath, atlas::index::LibraryRootAvailability::available});
        index.upsertRecord({"book", bookPath, "Preserved Book", "", atlas::document::Availability::available}, "root");

        const auto firstGeneration = index.beginRootScan("root");
        require(firstGeneration == 1, "A root's first scan generation must start at one.");
        require(index.markExistingLocationSeen("root", bookPath, firstGeneration),
            "A scan must mark an existing indexed location as seen.");
        require(!index.markExistingLocationSeen("root", rootPath / "new.pdf", firstGeneration),
            "A newly discovered path must remain unlinked until identity reconciliation.");
        index.finishRootScan("root", firstGeneration, atlas::index::LibraryRootAvailability::available, 1234);

        auto root = index.roots().front();
        require(root.scanGeneration == 1 && root.lastCompletedScanUtcMs == 1234,
            "A complete scan must persist its generation and completion time.");

        const auto secondGeneration = index.beginRootScan("root");
        require(secondGeneration == 2, "Every new root scan must advance its generation.");
        bool staleSeenRejected = false;
        try {
            static_cast<void>(index.markExistingLocationSeen("root", bookPath, firstGeneration));
        } catch (const std::runtime_error&) {
            staleSeenRejected = true;
        }
        require(staleSeenRejected, "A superseded scan must not mark locations as current.");

        bool staleFinishRejected = false;
        try {
            index.finishRootScan("root", firstGeneration, atlas::index::LibraryRootAvailability::available, 2000);
        } catch (const std::runtime_error&) {
            staleFinishRejected = true;
        }
        require(staleFinishRejected, "A superseded scan must not overwrite the newer root outcome.");

        index.finishRootScan("root", secondGeneration, atlas::index::LibraryRootAvailability::partiallyAvailable);
        root = index.roots().front();
        require(root.availability == atlas::index::LibraryRootAvailability::partiallyAvailable
                && root.lastCompletedScanUtcMs == 1234,
            "A partial scan must preserve the preceding successful completion time.");
        require(atlas::index::searchBooks(index.allRecords(), "Preserved").size() == 1,
            "A partial scan must not delete an indexed book.");

        const auto cancelledGeneration = index.beginRootScan("root");
        require(cancelledGeneration == 3, "A cancelled scan still needs a distinct generation.");
        // Deliberately do not finish: cancellation must leave the preceding
        // availability and completion evidence untouched.
    }

    {
        atlas::index::SqliteLibraryIndex reopened{databasePath};
        auto root = reopened.roots().front();
        require(root.scanGeneration == 3
                && root.availability == atlas::index::LibraryRootAvailability::partiallyAvailable
                && root.lastCompletedScanUtcMs == 1234,
            "An interrupted scan must preserve the last known root state after restart.");
        require(atlas::index::searchBooks(reopened.allRecords(), "Preserved").size() == 1,
            "An interrupted scan must preserve indexed books after restart.");
        reopened.finishRootScan("root", 3, atlas::index::LibraryRootAvailability::offline);
        root = reopened.roots().front();
        require(root.availability == atlas::index::LibraryRootAvailability::offline
                && root.lastCompletedScanUtcMs == 1234
                && atlas::index::searchBooks(reopened.allRecords(), "Preserved").size() == 1,
            "An offline result must preserve both books and prior successful-scan evidence.");
    }
}

void checkBooksInUnreachableFoldersAreNotShownAsAvailable() {
    TemporaryDirectory temporary;
    const auto rootPath = temporary.path() / "library";
    atlas::index::SqliteLibraryIndex index{temporary.path() / "effective.sqlite3"};
    index.registerRoot({"root", rootPath, atlas::index::LibraryRootAvailability::available});
    index.upsertRecord({"kept", rootPath / "kept.pdf", "Kept", "", atlas::document::Availability::available}, "root");
    index.upsertRecord({"gone", rootPath / "gone.pdf", "Gone", "", atlas::document::Availability::available}, "root");
    const auto stateOf = [&index](const std::string& id) {
        for (const auto& record : index.allRecords()) if (record.id == id) return record.availability;
        throw std::runtime_error("record not found: " + id);
    };
    require(stateOf("kept") == atlas::document::Availability::available
            && stateOf("gone") == atlas::document::Availability::available,
        "Books in a folder that has not completed a scan keep their stored state.");

    // A complete scan that finds only one of the two files.
    auto generation = index.beginRootScan("root");
    require(index.markExistingLocationSeen("root", rootPath / "kept.pdf", generation), "kept.pdf must be marked seen");
    index.finishRootScan("root", generation, atlas::index::LibraryRootAvailability::available, 1000);
    require(stateOf("kept") == atlas::document::Availability::available, "A book the scan saw stays available.");
    require(stateOf("gone") == atlas::document::Availability::missing,
        "A book a complete scan did not find must be shown as missing, not available.");
    require(index.recordsForRoot("root").size() == 2 && atlas::index::searchBooks(index.allRecords(), "Gone").size() == 1
            && atlas::index::searchBooks(index.allRecords(), "Gone").front().availability == atlas::document::Availability::missing,
        "A missing book stays in the Library and in search, with its state.");

    // A book added after that scan was observed now and is available.
    index.upsertRecord({"new", rootPath / "new.pdf", "New", "", atlas::document::Availability::available}, "root");
    require(stateOf("new") == atlas::document::Availability::available, "A book added after a scan is available.");

    // The folder disappears: every book in it is offline, none is deleted.
    generation = index.beginRootScan("root");
    index.finishRootScan("root", generation, atlas::index::LibraryRootAvailability::offline);
    require(stateOf("kept") == atlas::document::Availability::offline && stateOf("new") == atlas::document::Availability::offline
            && stateOf("gone") == atlas::document::Availability::offline,
        "Books in a folder that cannot be reached must be shown as offline.");
    require(index.allRecords().size() == 3, "An offline folder must not remove books.");

    // The folder is back and a complete scan finds the two files again.
    generation = index.beginRootScan("root");
    require(index.markExistingLocationSeen("root", rootPath / "kept.pdf", generation)
            && index.markExistingLocationSeen("root", rootPath / "new.pdf", generation), "files must be marked seen");
    index.finishRootScan("root", generation, atlas::index::LibraryRootAvailability::available, 2000);
    require(stateOf("kept") == atlas::document::Availability::available && stateOf("new") == atlas::document::Availability::available
            && stateOf("gone") == atlas::document::Availability::missing,
        "When the folder returns, found books are available again and the absent one is missing.");
}

void checkMigrationRollback() {
    TemporaryDirectory temporary;
    const auto databasePath = temporary.path() / "rollback.sqlite3";
    sqlite3* db = openRaw(databasePath);
    try {
        // A version-zero database with a conflicting table makes migration 1
        // fail after BEGIN IMMEDIATE. No partial Atlas schema may escape.
        executeRaw(db, "CREATE TABLE library_roots (legacy_marker TEXT); INSERT INTO library_roots VALUES ('preserve-me');");
    } catch (...) {
        sqlite3_close_v2(db);
        throw;
    }
    sqlite3_close_v2(db);

    bool rejected = false;
    try {
        atlas::index::SqliteLibraryIndex invalid{databasePath};
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    require(rejected, "A schema conflict must fail clearly rather than reset the profile.");

    db = openRaw(databasePath);
    require(sqlite3_exec(db, "PRAGMA user_version", nullptr, nullptr, nullptr) == SQLITE_OK, "The existing profile must remain openable after failed migration.");
    sqlite3_stmt* statement = nullptr;
    require(sqlite3_prepare_v2(db, "PRAGMA user_version", -1, &statement, nullptr) == SQLITE_OK, "Could not inspect the preserved schema version.");
    require(sqlite3_step(statement) == SQLITE_ROW && sqlite3_column_int(statement, 0) == 0, "A failed migration must not advance user_version.");
    sqlite3_finalize(statement);
    require(sqlite3_prepare_v2(db, "SELECT legacy_marker FROM library_roots", -1, &statement, nullptr) == SQLITE_OK, "The user's conflicting table must not be replaced.");
    require(sqlite3_step(statement) == SQLITE_ROW && std::string_view{reinterpret_cast<const char*>(sqlite3_column_text(statement, 0))} == "preserve-me",
        "Existing data must survive a failed migration.");
    sqlite3_finalize(statement);
    sqlite3_close_v2(db);
}

void checkDurableReconciliation() {
    TemporaryDirectory temporary;
    const auto databasePath = temporary.path() / "reconciliation.sqlite3";
    const auto rootPath = temporary.path() / "library";
    const auto oldPath = rootPath / "old-name.pdf";
    const auto movedPath = rootPath / "renamed.pdf";

    {
        atlas::index::SqliteLibraryIndex index{databasePath};
        index.registerRoot({"root", rootPath, atlas::index::LibraryRootAvailability::available});
        index.upsertRecord({"book", oldPath, "Durable Identity", "Atlas", atlas::document::Availability::available}, "root");
        index.setLocationFilesystemIdentity("book", "root", oldPath, "volume-1:file-42");

        const auto first = index.beginRootScan("root");
        require(index.markExistingLocationSeen("root", oldPath, first), "The original location must be observed in the first scan.");
        index.finishRootScan("root", first, atlas::index::LibraryRootAvailability::available, 1000);

        const auto second = index.beginRootScan("root");
        index.finishRootScan("root", second, atlas::index::LibraryRootAvailability::available, 2000);
        const auto proposal = index.proposeReconciliation(
            "move-1", "book", "root", oldPath, "root", movedPath, second, "volume-1:file-42");
        require(proposal.decision == atlas::index::IdentityDecision::confidentMove
                && proposal.mayRelinkAutomatically
                && proposal.state == atlas::index::ReconciliationProposalState::pending,
            "A completed scan plus preserved filesystem identity must create a reviewable safe-move proposal.");
        require(atlas::index::searchBooks(index.allRecords(), "Durable").front().source == oldPath,
            "Creating a reconciliation proposal must not mutate the document location.");
    }

    {
        atlas::index::SqliteLibraryIndex reopened{databasePath};
        const auto pending = reopened.reconciliationProposals();
        require(pending.size() == 1 && pending.front().id == "move-1"
                && pending.front().state == atlas::index::ReconciliationProposalState::pending,
            "A reviewable reconciliation proposal must survive restart before application.");
        reopened.applyReconciliation("move-1");
        const auto result = atlas::index::searchBooks(reopened.allRecords(), "Durable");
        require(result.size() == 1 && result.front().id == "book" && result.front().source == movedPath,
            "Applying a proven move must retain the stable document ID at the new path.");
        require(reopened.reconciliationProposals().front().state == atlas::index::ReconciliationProposalState::applied,
            "An applied reconciliation must remain auditable after the location changes.");
    }

    const auto ambiguityDatabase = temporary.path() / "ambiguity.sqlite3";
    {
        atlas::index::SqliteLibraryIndex index{ambiguityDatabase};
        const auto oldRoot = temporary.path() / "offline-library";
        const auto candidateRoot = temporary.path() / "online-library";
        const auto source = oldRoot / "book.pdf";
        index.registerRoot({"old-root", oldRoot, atlas::index::LibraryRootAvailability::available});
        index.registerRoot({"candidate-root", candidateRoot, atlas::index::LibraryRootAvailability::available});
        index.upsertRecord({"book", source, "Offline Identity", "", atlas::document::Availability::available}, "old-root");
        index.setLocationFilesystemIdentity("book", "old-root", source, "volume-2:file-9");

        const auto oldGeneration = index.beginRootScan("old-root");
        require(index.markExistingLocationSeen("old-root", source, oldGeneration), "The offline fixture must begin with a known location.");
        index.finishRootScan("old-root", oldGeneration, atlas::index::LibraryRootAvailability::available, 1000);
        index.setRootAvailability("old-root", atlas::index::LibraryRootAvailability::offline);

        const auto candidateGeneration = index.beginRootScan("candidate-root");
        index.finishRootScan("candidate-root", candidateGeneration, atlas::index::LibraryRootAvailability::available, 2000);
        const auto proposal = index.proposeReconciliation(
            "ambiguous-1", "book", "old-root", source, "candidate-root",
            candidateRoot / "book.pdf", candidateGeneration, "volume-2:file-9");
        require(proposal.decision == atlas::index::IdentityDecision::ambiguous
                && !proposal.mayRelinkAutomatically,
            "An offline previous root must produce an ambiguous proposal even when filesystem evidence matches.");
        bool applyRejected = false;
        try {
            index.applyReconciliation("ambiguous-1");
        } catch (const std::runtime_error&) {
            applyRejected = true;
        }
        require(applyRejected && atlas::index::searchBooks(index.allRecords(), "Offline").front().source == source,
            "An ambiguous proposal must be rejected without changing the indexed location.");
        index.dismissReconciliation("ambiguous-1");
        require(index.reconciliationProposals().front().state == atlas::index::ReconciliationProposalState::dismissed,
            "A dismissed ambiguous proposal must remain auditable.");
    }
}

void checkLaterMigrationRollbackAndRetry() {
    TemporaryDirectory temporary;
    const auto databasePath = temporary.path() / "retry.sqlite3";
    sqlite3* db = openRaw(databasePath);
    executeRaw(db, R"sql(
PRAGMA application_id = 1096043603;
CREATE TABLE library_roots (root_id TEXT PRIMARY KEY, source_path TEXT NOT NULL UNIQUE,
    availability TEXT NOT NULL DEFAULT 'available', last_completed_scan_utc_ms INTEGER NULL,
    scan_generation INTEGER NOT NULL DEFAULT 0);
CREATE TABLE documents (document_id TEXT PRIMARY KEY NOT NULL, title TEXT NOT NULL DEFAULT '',
    author TEXT NOT NULL DEFAULT '', file_name TEXT NOT NULL DEFAULT '', availability TEXT NOT NULL DEFAULT 'available',
    file_size_bytes INTEGER NULL, modified_utc_ms INTEGER NULL, first_indexed_utc_ms INTEGER NOT NULL DEFAULT 0);
CREATE TABLE document_locations (location_id INTEGER PRIMARY KEY, document_id TEXT NOT NULL,
    root_id TEXT NOT NULL, source_path TEXT NOT NULL, last_seen_scan_generation INTEGER NOT NULL DEFAULT 0,
    UNIQUE(root_id, source_path));
CREATE TABLE documents_fts (preserve TEXT);
PRAGMA user_version = 1;
)sql");
    sqlite3_close_v2(db);

    bool rejected = false;
    try {
        atlas::index::SqliteLibraryIndex blocked{databasePath};
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    require(rejected, "A failing FTS migration must report failure.");

    db = openRaw(databasePath);
    sqlite3_stmt* statement = nullptr;
    require(sqlite3_prepare_v2(db, "PRAGMA user_version", -1, &statement, nullptr) == SQLITE_OK, "Could not inspect the preceding migration version.");
    require(sqlite3_step(statement) == SQLITE_ROW && sqlite3_column_int(statement, 0) == 2,
        "A failed migration must leave the last successful migration version intact.");
    sqlite3_finalize(statement);
    require(sqlite3_prepare_v2(db, "SELECT preserve FROM documents_fts", -1, &statement, nullptr) == SQLITE_OK,
        "The conflicting table must remain intact after failed migration.");
    sqlite3_finalize(statement);
    executeRaw(db, "DROP TABLE documents_fts");
    sqlite3_close_v2(db);

    atlas::index::SqliteLibraryIndex retried{databasePath};
    require(retried.schemaVersion() == 6, "A later retry must complete the remaining migrations.");

    // What the earlier version could read stays beside it, and a later day takes nothing of that away.
    const auto before = temporary.path() / "library-copies" / "library-before-upgrade-2.sqlite3";
    for (int day = 1; day <= 7; ++day) require(atlas::index::keepDailyCopy(databasePath, "2026-12-0" + std::to_string(day)), "A daily copy.");
    db = openRaw(before);
    require(sqlite3_prepare_v2(db, "PRAGMA user_version", -1, &statement, nullptr) == SQLITE_OK && sqlite3_step(statement) == SQLITE_ROW && sqlite3_column_int(statement, 0) == 2,
        "The copy from before the upgrade has the earlier version.");
    sqlite3_finalize(statement);
    sqlite3_close_v2(db);
}

void checkNewerSchemaIsPreserved() {
    TemporaryDirectory temporary;
    const auto databasePath = temporary.path() / "newer.sqlite3";
    sqlite3* db = openRaw(databasePath);
    executeRaw(db, "CREATE TABLE caller_data (value TEXT); INSERT INTO caller_data VALUES ('keep'); PRAGMA user_version = 99;");
    sqlite3_close_v2(db);

    bool rejected = false;
    try {
        atlas::index::SqliteLibraryIndex unsupported{databasePath};
    } catch (const atlas::index::ProfileError& error) {
        rejected = error.problem() == atlas::index::ProfileProblem::newer;
    }
    require(rejected, "A newer schema must be rejected without an automatic downgrade.");
    db = openRaw(databasePath);
    sqlite3_stmt* statement = nullptr;
    require(sqlite3_prepare_v2(db, "PRAGMA user_version", -1, &statement, nullptr) == SQLITE_OK, "Could not inspect the newer schema version.");
    require(sqlite3_step(statement) == SQLITE_ROW && sqlite3_column_int(statement, 0) == 99, "The newer schema marker must remain unchanged.");
    sqlite3_finalize(statement);
    sqlite3_close_v2(db);
}

atlas::index::ProfileProblem problemOf(const std::filesystem::path& database) {
    try {
        atlas::index::SqliteLibraryIndex index{database};
    } catch (const atlas::index::ProfileError& error) {
        return error.problem();
    }
    throw std::runtime_error("The library should not open.");
}

void checkCopiesAndDamage() {
    using namespace atlas::index;
    TemporaryDirectory temporary;
    const auto database = temporary.path() / std::filesystem::path{u8"\u0645\u0643\u062A\u0628\u0629"} / "library.sqlite3";
    const auto folders = [&] { return SqliteLibraryIndex{database}.roots().size(); };
    const auto before = SqliteLibraryIndex{database}.roots().size();
    require(!newestCopy(database), "No copy yet.");
    {
        SqliteLibraryIndex index{database};
        index.registerRoot({"root", temporary.path(), LibraryRootAvailability::available, 0, std::nullopt, 0});
        for (const char* day : {"2026-12-14", "2026-12-15", "2026-12-16", "2026-12-17", "2026-12-18", "2026-12-19"})
            require(keepDailyCopy(database, day), "A copy while the library is open.");
        index.registerRoot({"later", temporary.path() / "later", LibraryRootAvailability::available, 0, std::nullopt, 0});
        require(keepDailyCopy(database, "2026-12-19") && newestCopy(database)->day == "2026-12-19", "One copy a day.");
    }
    const auto kept = std::distance(std::filesystem::directory_iterator{database.parent_path() / "library-copies"}, {});
    require(kept == 5, "The five newest are kept.");

    const auto write = [](const std::filesystem::path& path, const std::string& text) { std::ofstream{path, std::ios::binary} << text; };
    write(database, std::string(8192, 'x'));
    require(problemOf(database) == ProfileProblem::damaged, "Damage is recognised.");
    require(!keepDailyCopy(database, "2026-12-20"), "A damaged file is not copied over good ones.");
    write(newestCopy(database)->path, "not a database"); // the newest copy is no better
    const auto copy = newestCopy(database);
    require(copy && copy->day == "2026-12-18", "The newest sound copy is chosen.");
    require(replaceDamaged(database, copy, "2026-12-22-100000") && folders() == before + 1, "The library is back as it was that day.");
    require(std::filesystem::file_size(database.parent_path() / "library-damaged-2026-12-22-100000.sqlite3") == 8192, "The damaged file is kept.");
    write(database, std::string(8192, 'x'));
    require(replaceDamaged(database, std::nullopt, "2026-12-22-110000") && folders() == before, "Or a new library begins.");

    // A damaged part that opening does not meet: the daily copy finds it, and the next start asks.
    for (int i = 0; i < 200; ++i) SqliteLibraryIndex{database}.registerRoot({"r" + std::to_string(i), temporary.path() / std::to_string(i), LibraryRootAvailability::available, 0, std::nullopt, 0});
    require(!foundDamaged(database) && keepDailyCopy(database, "2026-12-23") && !foundDamaged(database), "A sound file.");
    const auto size = std::filesystem::file_size(database);
    {
        std::fstream file{database, std::ios::binary | std::ios::in | std::ios::out};
        file.seekp(static_cast<std::streamoff>(size - 4096));
        file << std::string(4096, 'x');
    }
    require(!foundDamaged(database), "Nobody has looked yet.");
    require(!keepDailyCopy(database, "2026-12-24") && foundDamaged(database) && !foundDamaged(database), "Found once, asked once.");
    require(newestCopy(database)->day == "2026-12-23" && replaceDamaged(database, newestCopy(database), "2026-12-24-100000")
                && folders() == before + 200, "The copy brings all back.");
    require(replaceDamaged(database, std::nullopt, "2026-12-24-110000") && folders() == before, "Empty again.");

    sqlite3* other = openRaw(database);
    executeRaw(other, "PRAGMA locking_mode = EXCLUSIVE; BEGIN EXCLUSIVE; CREATE TABLE held (value TEXT);");
    require(problemOf(database) == ProfileProblem::busy, "Another program holds the file.");
    sqlite3_close_v2(other);
    require(folders() == before, "It opens once the file is free.");
}

} // namespace

void checkBookSearch() {
    using namespace atlas::index;
    const auto book = [](const char* id, const char* file, const char* title, const char* author) {
        return LibraryRecord{id, std::filesystem::path{std::u8string{reinterpret_cast<const char8_t*>(file)}}, title, author, atlas::document::Availability::available};
    };
    const std::vector<LibraryRecord> books{
        book("bukhari", "صحيح البخاري.pdf", "", "محمد بن إسماعيل"),
        book("urdu", "کتاب الأدب ۲.pdf", "", ""),
        book("english", "Sahih_al-Bukhari_v10.pdf", "Ṣaḥīḥ al-Bukhārī", "Muhammad ibn Ismāʿīl"),
        book("usul", "Usul.pdf", "Reading the Sahih", "A. Author"),
        book("deep", "Insahihment.pdf", "", ""),
    };
    const auto ids = [&](std::string_view query) {
        std::string found;
        for (const auto& record : atlas::index::searchBooks(books, query)) found += record.id + " ";
        return found;
    };
    require(ids("بخاري") == "bukhari " && ids("البخارى") == "bukhari " && ids("اسماعيل صحيح") == "bukhari ", "Any spelling, any order, the author too.");
    require(ids("كتاب الادب") == "urdu " && ids("ادب 2") == "urdu ", "An Urdu file name from an Arabic keyboard, and any digits.");
    require(ids("ismail bukhari") == "english " && ids("BUKHARI 10") == "english ", "Without the accents.");
    require(ids("sahih") == "english usul deep ", "First what starts with it, then where a word does, then the rest.");
    require(ids("pdf").empty() && ids("  ").empty() && ids("?!").empty() && ids("sahih nothing").empty(), "Nothing for these.");
}

void checkFolderRemoval() {
    using namespace atlas::index;
    TemporaryDirectory temporary;
    const auto shelf = temporary.path() / "shelf";
    const auto inner = shelf / "inner";
    SqliteLibraryIndex index{temporary.path() / "profile.sqlite3"};
    index.registerRoot({"shelf", shelf, LibraryRootAvailability::available});
    index.registerRoot({"inner", inner, LibraryRootAvailability::available});
    index.registerRoot({"other", temporary.path() / "shelf two", LibraryRootAvailability::available});
    const auto add = [&](const char* id, const std::filesystem::path& file, const char* root) {
        index.upsertRecord({id, file, id, "", atlas::document::Availability::available}, root);
    };
    add("plain", shelf / "plain.pdf", "shelf");
    add("starred", shelf / "starred.pdf", "shelf");
    add("read", shelf / "read.pdf", "shelf");
    add("nested", inner / "nested.pdf", "shelf"); // stored once, under the outer folder
    add("twice", shelf / "twice.pdf", "shelf");
    add("twice", temporary.path() / "shelf two" / "twice.pdf", "other");
    add("elsewhere", temporary.path() / "shelf two" / "elsewhere.pdf", "other");
    index.setFavorite("starred", true);
    index.recordOpened("read", 1000);

    index.removeRoot("shelf");
    std::set<std::string> left;
    for (const auto& record : index.allRecords()) left.insert(record.id);
    require(left == std::set<std::string>{"starred", "read", "nested", "twice", "elsewhere"}, "Only the untouched book leaves.");
    require(index.roots().size() == 2 && index.recordsForRoot("inner").size() == 1 && index.recordsForRoot("other").size() == 2, "The other folders keep theirs.");
    require(index.openedFiles().size() == 2 && index.favorites().size() == 1, "The reader's books stay as opened files.");
    for (const auto& record : index.allRecords()) require(record.availability == atlas::document::Availability::available, "And none shows as missing: " + record.id);

    // Added again, the folder takes its books back.
    index.registerRoot({"again", shelf, LibraryRootAvailability::available});
    const auto generation = index.beginRootScan("again");
    require(index.adoptOpenedFile("again", shelf / "read.pdf", generation) == "read", "The same book, with its history.");
    for (const char* wrong : {"shelf", "", "atlas:opened-files"}) {
        bool refused = false;
        try {
            index.removeRoot(wrong);
        } catch (const std::invalid_argument&) {
            refused = true;
        }
        require(refused && index.openedFiles().size() == 1, "Not a folder of the library.");
    }
}

void checkBookTakenOut() {
    using namespace atlas::index;
    TemporaryDirectory temporary;
    const auto shelf = temporary.path() / "shelf";
    const auto database = temporary.path() / "profile.sqlite3";
    SqliteLibraryIndex index{database};
    index.registerRoot({"shelf", shelf, LibraryRootAvailability::available});
    for (const char* id : {"plain", "read", "kept"})
        index.upsertRecord({id, shelf / (std::string{id} + ".pdf"), id, "", atlas::document::Availability::available}, "shelf");
    index.setFavorite("read", true);
    index.recordOpened("read", 1000);
    const auto listed = [&] {
        std::string ids;
        for (const auto& record : index.allRecords()) ids += record.id + " ";
        return ids;
    };
    const auto scan = [&](const char* root) {
        const auto generation = index.beginRootScan(root);
        for (const char* name : {"plain.pdf", "read.pdf", "kept.pdf"}) {
            const auto seen = index.observeLocation(root, shelf / name, generation, std::nullopt);
            if (seen.state == IndexedLocationObservationState::unlinked) (void)index.adoptOpenedFile(root, shelf / name, generation);
        }
        index.finishRootScan(root, generation, LibraryRootAvailability::available, 1);
    };

    index.takeOutBook("read");
    index.takeOutBook("plain");
    index.takeOutBook("plain");
    require(listed() == "kept " && index.favorites().empty() && index.recordsForRoot("shelf").size() == 1, "They are in no list.");
    scan("shelf");
    require(listed() == "kept ", "A scan that sees their files does not bring them back.");
    require(index.documentsAtPath(shelf / "read.pdf") == std::vector<std::string>{"read"}, "The file still belongs to the same book.");
    index.recordOpened("read", 2000);
    require(listed() == "kept read " && index.favorites().size() == 1, "Opening one does, as it was.");

    // Its folder leaves and comes again.
    index.takeOutBook("read");
    index.removeRoot("shelf");
    require(listed().empty() && index.documentsAtPath(shelf / "plain.pdf").empty(), "Nothing is left of the untouched one.");
    require(index.documentsAtPath(shelf / "read.pdf").size() == 1, "The one that was read is still known.");
    index.registerRoot({"again", shelf, LibraryRootAvailability::available});
    index.showBooksIn(temporary.path() / "shel");
    require(listed().empty(), "A folder with a like name is another one.");
    index.showBooksIn(shelf);
    scan("again");
    require(listed() == "read " && index.recordsForRoot("again").size() == 1, "The folder added anew shows it again.");

    // What counts as the reader's work.
    require(!index.holdsWork("read") && !index.holdsWork("nobody"), "Opened and starred, but nothing written.");
    sqlite3* db = nullptr;
    require(sqlite3_open(database.string().c_str(), &db) == SQLITE_OK, "The profile opens.");
    executeRaw(db, "INSERT INTO bookmark_overlays(document_id, revision) VALUES('read', 1);"
                   "INSERT INTO bookmark_nodes(node_id, document_id, position, title, storage_state, base_key, local_revision) "
                   "VALUES('n', 'read', 0, 'Chapter', 'embedded', 'k', 1)");
    require(!index.holdsWork("read"), "The PDF's own bookmarks are not.");
    executeRaw(db, "UPDATE bookmark_nodes SET description = 'a note'");
    require(index.holdsWork("read"), "A note on one is.");
    executeRaw(db, "UPDATE bookmark_nodes SET deleted_utc_ms = 1");
    require(!index.holdsWork("read"), "Not once it is deleted.");
    sqlite3_close(db);
}

void checkFolderMoved() {
    using namespace atlas::index;
    TemporaryDirectory temporary;
    const auto before = temporary.path() / "old drive";
    const auto now = temporary.path() / "كتب جديدة";
    SqliteLibraryIndex index{temporary.path() / "profile.sqlite3"};
    index.registerRoot({"shelf", before, LibraryRootAvailability::offline});
    index.registerRoot({"other", temporary.path() / "old drive two", LibraryRootAvailability::available});
    const auto add = [&](const char* id, const std::filesystem::path& file, const char* root) {
        index.upsertRecord({id, file, id, "", atlas::document::Availability::available}, root);
    };
    add("read", before / "part" / "read.pdf", "shelf");
    add("plain", before / "plain.pdf", "shelf");
    add("taken", before / "taken.pdf", "shelf");
    add("neighbour", temporary.path() / "old drive two" / "neighbour.pdf", "other");
    index.recordOpened("read", 1000);
    index.registerOpenedFile("own", now / "taken.pdf", ""); // opened there already, a book of its own

    const auto opened = index.moveRoot("shelf", now);
    require(opened.size() == 1 && opened[0].first == before / "part" / "read.pdf" && opened[0].second == now / "part" / "read.pdf", "The opened book, before and now.");
    require(index.documentsAtPath(now / "plain.pdf") == std::vector<std::string>{"plain"}, "The books go with their folder.");
    require(index.documentsAtPath(now / "taken.pdf") == std::vector<std::string>{"own"} && index.documentsAtPath(before / "taken.pdf") == std::vector<std::string>{"taken"},
            "A book of its own there stays one.");
    require(index.documentsAtPath(temporary.path() / "old drive two" / "neighbour.pdf").size() == 1, "A folder with a like name is left alone.");
    require(index.roots().size() == 2 && index.filesOfRoot("shelf").size() == 3, "The same folder, elsewhere.");
    for (const auto& root : index.roots()) require(root.id != "shelf" || root.source == now, "Its new place.");
    bool refused = false;
    try {
        (void)index.moveRoot("shelf", temporary.path() / "old drive two");
    } catch (const std::exception&) {
        refused = true;
    }
    require(refused && index.documentsAtPath(now / "plain.pdf").size() == 1, "Not onto another folder of the library, and nothing is half done.");
}

int main() {
    try {
        checkSchema();
        checkBookSearch();
        checkFolderRemoval();
        checkFolderMoved();
        checkBookTakenOut();
        checkFilenameOrdering();
        checkScanGenerationSafety();
        checkBooksInUnreachableFoldersAreNotShownAsAvailable();
        checkMigrationRollback();
        checkDurableReconciliation();
        checkLaterMigrationRollbackAndRetry();
        checkNewerSchemaIsPreserved();
        checkCopiesAndDamage();
    } catch (const std::exception& error) {
        std::cerr << "Library index test failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "SQLite schema, migration, repository, FTS5, Unicode, offline-root, reopen and rollback checks passed.\n";
    return 0;
}
