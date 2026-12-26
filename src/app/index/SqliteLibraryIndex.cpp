#include "app/index/SqliteLibraryIndex.h"

#include "app/index/ProfileCopies.h"

#include <sqlite3.h>

#include <array>
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace atlas::index {
namespace {

constexpr int applicationId = 0x41544C53; // "ATLS"
constexpr int currentSchemaVersion = 6;

[[nodiscard]] std::string pathToUtf8(const std::filesystem::path& path) {
    const auto utf8 = path.generic_u8string();
    return {reinterpret_cast<const char*>(utf8.data()), utf8.size()};
}

[[nodiscard]] std::filesystem::path pathFromUtf8(const unsigned char* value) {
    if (value == nullptr) {
        return {};
    }
    const std::string_view bytes{reinterpret_cast<const char*>(value)};
    std::u8string utf8;
    utf8.reserve(bytes.size());
    for (const auto byte : bytes) {
        utf8.push_back(static_cast<char8_t>(static_cast<unsigned char>(byte)));
    }
    return std::filesystem::path{utf8};
}

// What the Library shows for a book right now. `documents.availability` is what
// the file was when it was last inspected; whether it can still be reached
// depends on its folders:
//   - seen by its folder's latest completed scan                         -> the stored state
//   - otherwise, a folder that cannot be reached (offline, no permission) -> offline
//   - otherwise, its folders were scanned completely without finding it   -> missing
// Nothing is deleted: the book, its place and its bookmarks stay (DATA_AND_SAFETY).
#define ATLAS_EFFECTIVE_AVAILABILITY \
    "CASE " \
    "WHEN NOT EXISTS (SELECT 1 FROM document_locations x WHERE x.document_id = d.document_id) THEN d.availability " \
    "WHEN EXISTS (SELECT 1 FROM document_locations x JOIN library_roots xr ON xr.root_id = x.root_id " \
    "  WHERE x.document_id = d.document_id AND xr.availability IN ('available', 'partial') " \
    "  AND x.last_seen_scan_generation >= xr.last_completed_scan_generation) THEN d.availability " \
    "WHEN EXISTS (SELECT 1 FROM document_locations x JOIN library_roots xr ON xr.root_id = x.root_id " \
    "  WHERE x.document_id = d.document_id AND xr.availability IN ('offline', 'permission_denied')) THEN 'offline' " \
    "ELSE 'missing' END"

// A location in the folder bound to parameter N, or in a folder inside it: a file under
// two library folders is stored once.
#define ATLAS_INSIDE_ROOT(parameter) \
    "(l.root_id = ?" #parameter " OR (l.root_id <> 'atlas:replaced-files' AND EXISTS (SELECT 1 FROM library_roots inside " \
    "WHERE inside.root_id = ?" #parameter " AND substr(l.source_path, 1, length(rtrim(inside.source_path, '/')) + 1) " \
    "= rtrim(inside.source_path, '/') || '/')))"

// Books the reader took out of the library have a mark there; everything else about them stays.
#define ATLAS_LISTED \
    "NOT EXISTS (SELECT 1 FROM document_locations mark WHERE mark.document_id = d.document_id AND mark.root_id = 'atlas:removed-books')"

[[nodiscard]] const char* availabilityName(document::Availability value) {
    switch (value) {
    case document::Availability::available: return "available";
    case document::Availability::locked: return "locked";
    case document::Availability::readOnly: return "read_only";
    case document::Availability::offline: return "offline";
    case document::Availability::missing: return "missing";
    case document::Availability::cloudPlaceholder: return "cloud_placeholder";
    case document::Availability::unreadable: return "unreadable";
    case document::Availability::unsupported: return "unsupported";
    }
    throw std::invalid_argument("Unknown document availability value.");
}

[[nodiscard]] document::Availability parseAvailability(const unsigned char* value) {
    const std::string_view text{reinterpret_cast<const char*>(value)};
    if (text == "available") return document::Availability::available;
    if (text == "locked") return document::Availability::locked;
    if (text == "read_only") return document::Availability::readOnly;
    if (text == "offline") return document::Availability::offline;
    if (text == "missing") return document::Availability::missing;
    if (text == "cloud_placeholder") return document::Availability::cloudPlaceholder;
    if (text == "unreadable") return document::Availability::unreadable;
    if (text == "unsupported") return document::Availability::unsupported;
    throw std::runtime_error("The library database contains an unknown availability state.");
}

[[nodiscard]] const char* rootAvailabilityName(LibraryRootAvailability value) {
    switch (value) {
    case LibraryRootAvailability::available: return "available";
    case LibraryRootAvailability::offline: return "offline";
    case LibraryRootAvailability::partiallyAvailable: return "partial";
    case LibraryRootAvailability::permissionDenied: return "permission_denied";
    }
    throw std::invalid_argument("Unknown library-root availability value.");
}

[[nodiscard]] LibraryRootAvailability parseRootAvailability(const unsigned char* value) {
    const std::string_view text{reinterpret_cast<const char*>(value)};
    if (text == "available") return LibraryRootAvailability::available;
    if (text == "offline") return LibraryRootAvailability::offline;
    if (text == "partial") return LibraryRootAvailability::partiallyAvailable;
    if (text == "permission_denied") return LibraryRootAvailability::permissionDenied;
    throw std::runtime_error("The library database contains an unknown root state.");
}

[[nodiscard]] const char* identityDecisionName(IdentityDecision value) {
    switch (value) {
    case IdentityDecision::sameLocationUnchanged: return "same_location_unchanged";
    case IdentityDecision::sameLocationChanged: return "same_location_changed";
    case IdentityDecision::confidentMove: return "confident_move";
    case IdentityDecision::distinctCopy: return "distinct_copy";
    case IdentityDecision::newDocument: return "new_document";
    case IdentityDecision::ambiguous: return "ambiguous";
    }
    throw std::invalid_argument("Unknown identity decision.");
}

[[nodiscard]] IdentityDecision parseIdentityDecision(const unsigned char* value) {
    const std::string_view text{reinterpret_cast<const char*>(value)};
    if (text == "same_location_unchanged") return IdentityDecision::sameLocationUnchanged;
    if (text == "same_location_changed") return IdentityDecision::sameLocationChanged;
    if (text == "confident_move") return IdentityDecision::confidentMove;
    if (text == "distinct_copy") return IdentityDecision::distinctCopy;
    if (text == "new_document") return IdentityDecision::newDocument;
    if (text == "ambiguous") return IdentityDecision::ambiguous;
    throw std::runtime_error("The library database contains an unknown identity decision.");
}

[[nodiscard]] ReconciliationProposalState parseProposalState(const unsigned char* value) {
    const std::string_view text{reinterpret_cast<const char*>(value)};
    if (text == "pending") return ReconciliationProposalState::pending;
    if (text == "applied") return ReconciliationProposalState::applied;
    if (text == "dismissed") return ReconciliationProposalState::dismissed;
    throw std::runtime_error("The library database contains an unknown reconciliation state.");
}

void fail(sqlite3* db, std::string_view operation, int result) {
    std::string message{operation};
    message += ": ";
    message += db == nullptr ? sqlite3_errstr(result) : sqlite3_errmsg(db);
    throw std::runtime_error(message);
}

void execute(sqlite3* db, const char* sql) {
    char* error = nullptr;
    const int result = sqlite3_exec(db, sql, nullptr, nullptr, &error);
    if (result != SQLITE_OK) {
        std::string message{"SQLite statement failed"};
        if (error != nullptr) {
            message += ": ";
            message += error;
            sqlite3_free(error);
        }
        throw std::runtime_error(message);
    }
}

class Statement final {
public:
    Statement(sqlite3* db, const char* sql) : db_(db) {
        const int result = sqlite3_prepare_v2(db, sql, -1, &statement_, nullptr);
        if (result != SQLITE_OK) {
            fail(db, "Preparing a library database statement", result);
        }
    }

    ~Statement() { sqlite3_finalize(statement_); }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;

    [[nodiscard]] sqlite3_stmt* get() const { return statement_; }

    void bindText(int index, std::string_view value) {
        if (value.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
            throw std::length_error("Library text exceeds SQLite's supported value size.");
        }
        const int result = sqlite3_bind_text(statement_, index, value.data(), static_cast<int>(value.size()), SQLITE_TRANSIENT);
        if (result != SQLITE_OK) fail(db_, "Binding library text", result);
    }

    void bindInteger(int index, std::int64_t value) {
        const int result = sqlite3_bind_int64(statement_, index, value);
        if (result != SQLITE_OK) fail(db_, "Binding a library value", result);
    }

    void bindNull(int index) {
        const int result = sqlite3_bind_null(statement_, index);
        if (result != SQLITE_OK) fail(db_, "Binding a library value", result);
    }

    void run() {
        const int result = sqlite3_step(statement_);
        if (result != SQLITE_DONE) fail(db_, "Writing the library database", result);
    }

private:
    sqlite3* db_{};
    sqlite3_stmt* statement_{};
};

[[nodiscard]] std::int64_t scalarInteger(sqlite3* db, const char* sql) {
    Statement statement{db, sql};
    const int result = sqlite3_step(statement.get());
    if (result != SQLITE_ROW) fail(db, "Reading the library database", result);
    return sqlite3_column_int64(statement.get(), 0);
}

template <typename Work>
void transaction(sqlite3* db, Work&& work) {
    execute(db, "BEGIN IMMEDIATE");
    try {
        work();
        execute(db, "COMMIT");
    } catch (...) {
        sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr);
        throw;
    }
}

// Places that are no folder: books opened on their own, books whose file was replaced by
// another book (it counts as scanned without finding them), and the marks of books taken out.
void ensureBuiltInRoots(sqlite3* db) {
    // A place under "replaced files" was last seen in scan 1 and never again: its book shows as missing.
    execute(db, "INSERT INTO library_roots(root_id, source_path, availability, scan_generation, last_completed_scan_generation) "
                "VALUES('atlas:opened-files', ':opened-files', 'available', 0, 0), "
                "('atlas:replaced-files', ':replaced-files', 'available', 2, 2), "
                "('atlas:removed-books', ':removed-books', 'available', 0, 0) ON CONFLICT(root_id) DO NOTHING");
}

void withdrawProposals(sqlite3* db, const std::string& documentId) {
    Statement statement{db, "UPDATE reconciliation_proposals SET state = 'dismissed' WHERE document_id = ?1 AND state = 'pending'"};
    statement.bindText(1, documentId);
    statement.run();
}

void showBooks(sqlite3* db, const std::string& which, const std::string& value) {
    Statement statement{db, ("DELETE FROM document_locations WHERE root_id = 'atlas:removed-books' AND " + which).c_str()};
    statement.bindText(1, value);
    statement.run();
}

void applyMigration(sqlite3* db, int nextVersion, const char* sql) {
    execute(db, "BEGIN IMMEDIATE");
    try {
        execute(db, sql);
        execute(db, ("PRAGMA user_version = " + std::to_string(nextVersion)).c_str());
        execute(db, "COMMIT");
    } catch (...) {
        sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr);
        throw;
    }
}

} // namespace

struct SqliteLibraryIndex::Impl final {
    explicit Impl(const std::filesystem::path& databasePath) {
        if (databasePath.empty()) {
            throw std::invalid_argument("A library database path is required.");
        }
        if (databasePath != std::filesystem::path{":memory:"}) {
            const auto parent = databasePath.parent_path();
            if (!parent.empty()) {
                std::error_code error;
                std::filesystem::create_directories(parent, error);
                if (error) {
                    throw ProfileError(ProfileProblem::unusable, "Could not prepare the Atlas library profile directory.");
                }
            }
        }

        const auto databasePathUtf8 = pathToUtf8(databasePath);
        const int result = sqlite3_open_v2(
            databasePathUtf8.c_str(), &db,
            SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr);
        if (result != SQLITE_OK) {
            const auto message = db == nullptr ? std::string{sqlite3_errstr(result)} : std::string{sqlite3_errmsg(db)};
            if (db != nullptr) sqlite3_close_v2(db);
            db = nullptr;
            throw ProfileError(ProfileProblem::unusable, "Could not open the Atlas library database: " + message);
        }

        try {
        sqlite3_busy_timeout(db, 5000);
        execute(db, "PRAGMA foreign_keys = ON");
        const int storedApplicationId = static_cast<int>(scalarInteger(db, "PRAGMA application_id"));
        if (storedApplicationId != 0 && storedApplicationId != applicationId) {
            throw ProfileError(ProfileProblem::unusable, "The selected profile database belongs to another application.");
        }

        auto version = static_cast<int>(scalarInteger(db, "PRAGMA user_version"));
        if (version < 0 || version > currentSchemaVersion) {
            throw ProfileError(ProfileProblem::newer, "The library database schema is newer than this Atlas build supports.");
        }

        constexpr const char* migration1 = R"sql(
CREATE TABLE library_roots (
    root_id TEXT PRIMARY KEY NOT NULL,
    source_path TEXT NOT NULL UNIQUE,
    availability TEXT NOT NULL DEFAULT 'available'
        CHECK (availability IN ('available', 'offline', 'partial', 'permission_denied')),
    last_completed_scan_utc_ms INTEGER NULL,
    scan_generation INTEGER NOT NULL DEFAULT 0 CHECK (scan_generation >= 0)
);
CREATE TABLE documents (
    document_id TEXT PRIMARY KEY NOT NULL,
    title TEXT NOT NULL DEFAULT '',
    author TEXT NOT NULL DEFAULT '',
    file_name TEXT NOT NULL DEFAULT '',
    availability TEXT NOT NULL DEFAULT 'available'
        CHECK (availability IN ('available', 'locked', 'read_only', 'offline', 'missing', 'cloud_placeholder', 'unreadable', 'unsupported')),
    file_size_bytes INTEGER NULL CHECK (file_size_bytes IS NULL OR file_size_bytes >= 0),
    modified_utc_ms INTEGER NULL,
    first_indexed_utc_ms INTEGER NOT NULL DEFAULT (unixepoch('subsec') * 1000)
);
CREATE TABLE document_locations (
    location_id INTEGER PRIMARY KEY,
    document_id TEXT NOT NULL REFERENCES documents(document_id) ON DELETE RESTRICT,
    root_id TEXT NOT NULL REFERENCES library_roots(root_id) ON DELETE RESTRICT,
    source_path TEXT NOT NULL,
    last_seen_scan_generation INTEGER NOT NULL DEFAULT 0 CHECK (last_seen_scan_generation >= 0),
    UNIQUE (root_id, source_path)
);
CREATE INDEX document_locations_document_id ON document_locations(document_id);
)sql";

        constexpr const char* migration2 = R"sql(
ALTER TABLE documents ADD COLUMN is_favorite INTEGER NOT NULL DEFAULT 0 CHECK (is_favorite IN (0, 1));
ALTER TABLE documents ADD COLUMN last_opened_utc_ms INTEGER NULL;
CREATE INDEX documents_recent ON documents(last_opened_utc_ms DESC) WHERE last_opened_utc_ms IS NOT NULL;
)sql";

        constexpr const char* migration3 = R"sql(
CREATE VIRTUAL TABLE documents_fts USING fts5(
    title, author, file_name,
    content='documents', content_rowid='rowid',
    tokenize='unicode61 remove_diacritics 0'
);
CREATE TRIGGER documents_fts_insert AFTER INSERT ON documents BEGIN
    INSERT INTO documents_fts(rowid, title, author, file_name)
    VALUES (new.rowid, new.title, new.author, new.file_name);
END;
CREATE TRIGGER documents_fts_delete AFTER DELETE ON documents BEGIN
    INSERT INTO documents_fts(documents_fts, rowid, title, author, file_name)
    VALUES ('delete', old.rowid, old.title, old.author, old.file_name);
END;
CREATE TRIGGER documents_fts_update AFTER UPDATE OF title, author, file_name ON documents BEGIN
    INSERT INTO documents_fts(documents_fts, rowid, title, author, file_name)
    VALUES ('delete', old.rowid, old.title, old.author, old.file_name);
    INSERT INTO documents_fts(rowid, title, author, file_name)
    VALUES (new.rowid, new.title, new.author, new.file_name);
END;
)sql";

        constexpr const char* migration4 = R"sql(
ALTER TABLE library_roots ADD COLUMN last_completed_scan_generation INTEGER NOT NULL DEFAULT 0
    CHECK (last_completed_scan_generation >= 0);
ALTER TABLE document_locations ADD COLUMN filesystem_identity TEXT NULL;
CREATE TABLE reconciliation_proposals (
    proposal_id TEXT PRIMARY KEY NOT NULL,
    document_id TEXT NOT NULL REFERENCES documents(document_id) ON DELETE RESTRICT,
    previous_root_id TEXT NOT NULL REFERENCES library_roots(root_id) ON DELETE RESTRICT,
    previous_source_path TEXT NOT NULL,
    candidate_root_id TEXT NOT NULL REFERENCES library_roots(root_id) ON DELETE RESTRICT,
    candidate_source_path TEXT NOT NULL,
    candidate_scan_generation INTEGER NOT NULL CHECK (candidate_scan_generation > 0),
    candidate_filesystem_identity TEXT NOT NULL,
    decision TEXT NOT NULL CHECK (decision IN (
        'same_location_unchanged', 'same_location_changed', 'confident_move',
        'distinct_copy', 'new_document', 'ambiguous')),
    may_relink_automatically INTEGER NOT NULL CHECK (may_relink_automatically IN (0, 1)),
    state TEXT NOT NULL DEFAULT 'pending' CHECK (state IN ('pending', 'applied', 'dismissed')),
    created_utc_ms INTEGER NOT NULL DEFAULT (unixepoch('subsec') * 1000)
);
CREATE INDEX reconciliation_proposals_state ON reconciliation_proposals(state, created_utc_ms);
)sql";

        // N5.2 bookmark overlay (ADR-0008). Durable research state, never a
        // cache: the PDF outline as last read (base), Atlas's own nodes with
        // their storage state, and tombstones for removed local nodes. The
        // overlay repository (app/bookmarks/SqliteBookmarkOverlay) owns all
        // access; this file owns the schema so migrations stay monotonic.
        constexpr const char* migration5 = R"sql(
CREATE TABLE bookmark_overlays (
    document_id TEXT PRIMARY KEY NOT NULL REFERENCES documents(document_id) ON DELETE RESTRICT,
    revision INTEGER NOT NULL CHECK (revision >= 0),
    updated_utc_ms INTEGER NOT NULL DEFAULT (unixepoch('subsec') * 1000)
);
CREATE TABLE bookmark_base_snapshots (
    document_id TEXT PRIMARY KEY NOT NULL REFERENCES bookmark_overlays(document_id) ON DELETE RESTRICT,
    source_revision TEXT NOT NULL CHECK (length(source_revision) > 0),
    captured_utc_ms INTEGER NOT NULL DEFAULT (unixepoch('subsec') * 1000)
);
CREATE TABLE bookmark_base_nodes (
    document_id TEXT NOT NULL REFERENCES bookmark_base_snapshots(document_id) ON DELETE CASCADE,
    base_key TEXT NOT NULL,
    parent_base_key TEXT NULL,
    position INTEGER NOT NULL CHECK (position >= 0),
    title TEXT NOT NULL,
    location TEXT NULL,
    PRIMARY KEY (document_id, base_key)
) WITHOUT ROWID;
CREATE TABLE bookmark_nodes (
    node_id TEXT PRIMARY KEY NOT NULL,
    document_id TEXT NOT NULL REFERENCES bookmark_overlays(document_id) ON DELETE RESTRICT,
    parent_id TEXT NULL REFERENCES bookmark_nodes(node_id) ON DELETE RESTRICT DEFERRABLE INITIALLY DEFERRED,
    position INTEGER NOT NULL CHECK (position >= 0),
    title TEXT NOT NULL,
    location TEXT NULL,
    description TEXT NOT NULL DEFAULT '',
    storage_state TEXT NOT NULL CHECK (storage_state IN (
        'embedded', 'local_only', 'pending_embed', 'local_override', 'locally_hidden', 'conflict')),
    base_key TEXT NULL,
    local_revision INTEGER NOT NULL CHECK (local_revision >= 1),
    conflict_reason TEXT NULL CHECK (conflict_reason IS NULL OR conflict_reason IN (
        'source_changed', 'source_removed', 'location_unresolved')),
    conflict_previous_state TEXT NULL,
    conflict_source_revision TEXT NULL,
    created_utc_ms INTEGER NOT NULL DEFAULT (unixepoch('subsec') * 1000),
    updated_utc_ms INTEGER NOT NULL DEFAULT (unixepoch('subsec') * 1000),
    deleted_utc_ms INTEGER NULL,
    CHECK ((storage_state = 'conflict') = (conflict_reason IS NOT NULL)),
    CHECK ((conflict_reason IS NULL) = (conflict_previous_state IS NULL)),
    CHECK (storage_state NOT IN ('embedded', 'local_override', 'locally_hidden') OR base_key IS NOT NULL),
    CHECK (storage_state NOT IN ('local_only', 'pending_embed') OR base_key IS NULL)
);
CREATE INDEX bookmark_nodes_children ON bookmark_nodes(document_id, parent_id, position)
    WHERE deleted_utc_ms IS NULL;
CREATE UNIQUE INDEX bookmark_nodes_base_key ON bookmark_nodes(document_id, base_key)
    WHERE base_key IS NOT NULL AND deleted_utc_ms IS NULL;
CREATE TABLE bookmark_node_tags (
    node_id TEXT NOT NULL REFERENCES bookmark_nodes(node_id) ON DELETE CASCADE,
    position INTEGER NOT NULL CHECK (position >= 0),
    tag TEXT NOT NULL CHECK (length(tag) > 0),
    PRIMARY KEY (node_id, position)
) WITHOUT ROWID;
)sql";

        // N6.2 annotations (ADR-0012). `annotations` is what the reader sees;
        // `annotation_pdf_versions` keeps the PDF's own version of one that was
        // changed or deleted in Atlas, so it can be put back. The repository
        // (app/annotations/SqliteAnnotationStore) owns all access.
        // The bookmarks' base also learns which PDF it was read from, and bookmarks how their titles look.
        // Books are found by their folded names now (core/index/BookSearch), not by this table.
        constexpr const char* migration6 = R"sql(
DROP TRIGGER documents_fts_insert;
DROP TRIGGER documents_fts_delete;
DROP TRIGGER documents_fts_update;
DROP TABLE documents_fts;
ALTER TABLE bookmark_base_snapshots ADD COLUMN file_id TEXT NOT NULL DEFAULT '';
ALTER TABLE bookmark_base_snapshots ADD COLUMN page_count INTEGER NOT NULL DEFAULT 0 CHECK (page_count >= 0);
ALTER TABLE bookmark_base_nodes ADD COLUMN title_color INTEGER NOT NULL DEFAULT 0 CHECK (title_color BETWEEN 0 AND 16777215);
ALTER TABLE bookmark_base_nodes ADD COLUMN title_style INTEGER NOT NULL DEFAULT 0 CHECK (title_style BETWEEN 0 AND 3);
ALTER TABLE bookmark_nodes ADD COLUMN title_color INTEGER NOT NULL DEFAULT 0 CHECK (title_color BETWEEN 0 AND 16777215);
ALTER TABLE bookmark_nodes ADD COLUMN title_style INTEGER NOT NULL DEFAULT 0 CHECK (title_style BETWEEN 0 AND 3);
CREATE TABLE annotation_sets (
    document_id TEXT PRIMARY KEY NOT NULL REFERENCES documents(document_id) ON DELETE RESTRICT,
    revision INTEGER NOT NULL CHECK (revision >= 0),
    source_revision TEXT NOT NULL DEFAULT '',
    source_file_id TEXT NOT NULL DEFAULT '',
    source_page_count INTEGER NOT NULL DEFAULT 0 CHECK (source_page_count >= 0),
    reader_version INTEGER NOT NULL DEFAULT 0 CHECK (reader_version >= 0),
    updated_utc_ms INTEGER NOT NULL DEFAULT (unixepoch('subsec') * 1000)
);
CREATE TABLE annotations (
    document_id TEXT NOT NULL REFERENCES annotation_sets(document_id) ON DELETE RESTRICT,
    annotation_id TEXT NOT NULL CHECK (length(annotation_id) > 0),
    page_index INTEGER NOT NULL CHECK (page_index >= 0),
    draw_order INTEGER NOT NULL CHECK (draw_order >= 0),
    kind TEXT NOT NULL CHECK (kind IN ('ink', 'highlight', 'underline', 'strikeout', 'squiggly', 'note',
        'freeText', 'line', 'arrow', 'rectangle', 'ellipse', 'polygon', 'polyline', 'caret', 'other')),
    color INTEGER NOT NULL,
    opacity REAL NOT NULL,
    width REAL NOT NULL,
    geometry BLOB NOT NULL,
    contents TEXT NOT NULL,
    author TEXT NOT NULL,
    created TEXT NOT NULL,
    modified TEXT NOT NULL,
    hidden INTEGER NOT NULL CHECK (hidden IN (0, 1)),
    editable INTEGER NOT NULL CHECK (editable IN (0, 1)),
    pdf_ref TEXT NULL,
    pdf_index INTEGER NULL CHECK (pdf_index IS NULL OR pdf_index >= 0),
    pdf_name TEXT NOT NULL,
    font_size REAL NOT NULL,
    pdf_hidden INTEGER NOT NULL CHECK (pdf_hidden IN (0, 1)),
    reply_to TEXT NOT NULL,
    pdf_not_drawn INTEGER NOT NULL CHECK (pdf_not_drawn IN (0, 1)),
    fill INTEGER NOT NULL,
    dash TEXT NOT NULL,
    frame INTEGER NOT NULL,
    cloud REAL NOT NULL,
    line_ends TEXT NOT NULL,
    text_look TEXT NOT NULL,
    locked INTEGER NOT NULL CHECK (locked IN (0, 1)),
    subject TEXT NOT NULL,
    status TEXT NOT NULL CHECK (status IN ('', 'accepted', 'rejected', 'cancelled', 'completed', 'deferred', 'future')),
    status_by TEXT NOT NULL,
    status_at TEXT NOT NULL,
    checked INTEGER NOT NULL CHECK (checked IN (0, 1)),
    checked_by TEXT NOT NULL,
    checked_at TEXT NOT NULL,
    storage_state TEXT NOT NULL CHECK (storage_state IN (
        'embedded', 'local_only', 'pending_embed', 'local_override', 'locally_hidden', 'conflict')),
    updated_utc_ms INTEGER NOT NULL DEFAULT (unixepoch('subsec') * 1000),
    deleted_utc_ms INTEGER NULL,
    PRIMARY KEY (document_id, annotation_id),
    CHECK ((storage_state IN ('local_only', 'pending_embed')) = (pdf_ref IS NULL AND pdf_index IS NULL))
);
CREATE INDEX annotations_page ON annotations(document_id, page_index, draw_order) WHERE deleted_utc_ms IS NULL;
CREATE TABLE annotation_pdf_versions (
    document_id TEXT NOT NULL,
    annotation_id TEXT NOT NULL CHECK (length(annotation_id) > 0),
    page_index INTEGER NOT NULL CHECK (page_index >= 0),
    draw_order INTEGER NOT NULL CHECK (draw_order >= 0),
    kind TEXT NOT NULL CHECK (kind IN ('ink', 'highlight', 'underline', 'strikeout', 'squiggly', 'note',
        'freeText', 'line', 'arrow', 'rectangle', 'ellipse', 'polygon', 'polyline', 'caret', 'other')),
    color INTEGER NOT NULL,
    opacity REAL NOT NULL,
    width REAL NOT NULL,
    geometry BLOB NOT NULL,
    contents TEXT NOT NULL,
    author TEXT NOT NULL,
    created TEXT NOT NULL,
    modified TEXT NOT NULL,
    hidden INTEGER NOT NULL CHECK (hidden IN (0, 1)),
    editable INTEGER NOT NULL CHECK (editable IN (0, 1)),
    pdf_ref TEXT NULL,
    pdf_index INTEGER NULL CHECK (pdf_index IS NULL OR pdf_index >= 0),
    pdf_name TEXT NOT NULL,
    font_size REAL NOT NULL,
    pdf_hidden INTEGER NOT NULL CHECK (pdf_hidden IN (0, 1)),
    reply_to TEXT NOT NULL,
    pdf_not_drawn INTEGER NOT NULL CHECK (pdf_not_drawn IN (0, 1)),
    fill INTEGER NOT NULL,
    dash TEXT NOT NULL,
    frame INTEGER NOT NULL,
    cloud REAL NOT NULL,
    line_ends TEXT NOT NULL,
    text_look TEXT NOT NULL,
    locked INTEGER NOT NULL CHECK (locked IN (0, 1)),
    subject TEXT NOT NULL,
    status TEXT NOT NULL CHECK (status IN ('', 'accepted', 'rejected', 'cancelled', 'completed', 'deferred', 'future')),
    status_by TEXT NOT NULL,
    status_at TEXT NOT NULL,
    checked INTEGER NOT NULL CHECK (checked IN (0, 1)),
    checked_by TEXT NOT NULL,
    checked_at TEXT NOT NULL,
    PRIMARY KEY (document_id, annotation_id),
    FOREIGN KEY (document_id, annotation_id) REFERENCES annotations(document_id, annotation_id) ON DELETE CASCADE,
    CHECK (pdf_ref IS NOT NULL OR pdf_index IS NOT NULL)
);
)sql";

        const std::array<const char*, 6> migrations{migration1, migration2, migration3,
                                                    migration4, migration5, migration6};
        // An earlier Atlas cannot read what comes now. Without room for the copy the upgrade goes on: it is whole or not at all.
        if (version > 0 && version < currentSchemaVersion) (void)keepBeforeUpgrade(databasePath, version);
        while (version < currentSchemaVersion) {
            applyMigration(db, version + 1, migrations.at(static_cast<std::size_t>(version)));
            ++version;
        }
        if (storedApplicationId == 0) {
            execute(db, ("PRAGMA application_id = " + std::to_string(applicationId)).c_str());
        }
        execute(db, "PRAGMA journal_mode = WAL");
        execute(db, "PRAGMA synchronous = FULL");
        } catch (const ProfileError&) {
            sqlite3_close_v2(db);
            db = nullptr;
            throw;
        } catch (const std::exception& error) {
            const int code = sqlite3_errcode(db) & 0xff;
            sqlite3_close_v2(db);
            db = nullptr;
            throw ProfileError(code == SQLITE_CORRUPT || code == SQLITE_NOTADB  ? ProfileProblem::damaged
                                   : code == SQLITE_BUSY || code == SQLITE_LOCKED ? ProfileProblem::busy
                                                                                  : ProfileProblem::unusable,
                               error.what());
        }
    }

    ~Impl() {
        if (db != nullptr) sqlite3_close_v2(db);
    }

    sqlite3* db{};
    mutable std::mutex mutex;
};

SqliteLibraryIndex::SqliteLibraryIndex(std::filesystem::path databasePath)
    : impl_{std::make_unique<Impl>(databasePath)} {
    // Before 2.0.0-beta.4 a newly found file was stored without the number of
    // the scan that found it (0). Such a row was seen by its folder's last
    // completed scan at the latest, so it gets that number; the effective
    // availability (below) can then tell a present file from a missing one.
    // Idempotent: rows written from now on carry their scan number.
    std::scoped_lock lock{impl_->mutex};
    execute(impl_->db,
        "UPDATE document_locations SET last_seen_scan_generation = "
        "(SELECT r.last_completed_scan_generation FROM library_roots r WHERE r.root_id = document_locations.root_id) "
        "WHERE last_seen_scan_generation = 0 AND EXISTS (SELECT 1 FROM library_roots r "
        "WHERE r.root_id = document_locations.root_id AND r.last_completed_scan_generation > 0)");
}

SqliteLibraryIndex::~SqliteLibraryIndex() = default;

int SqliteLibraryIndex::schemaVersion() const {
    std::scoped_lock lock{impl_->mutex};
    return static_cast<int>(scalarInteger(impl_->db, "PRAGMA user_version"));
}

void SqliteLibraryIndex::registerRoot(LibraryRootRecord root) {
    if (root.id.empty() || root.source.empty()) {
        throw std::invalid_argument("A library root needs an ID and a source path.");
    }
    std::scoped_lock lock{impl_->mutex};
    Statement statement{impl_->db,
        "INSERT INTO library_roots(root_id, source_path, availability) VALUES(?1, ?2, ?3) "
        "ON CONFLICT(root_id) DO UPDATE SET availability = excluded.availability "
        "WHERE library_roots.source_path = excluded.source_path"};
    statement.bindText(1, root.id);
    statement.bindText(2, pathToUtf8(root.source));
    statement.bindText(3, rootAvailabilityName(root.availability));
    statement.run();
    if (sqlite3_changes(impl_->db) != 1) {
        throw std::runtime_error("A library-root ID cannot be silently reassigned to a different path.");
    }
}

void SqliteLibraryIndex::setRootAvailability(std::string rootId, LibraryRootAvailability availability) {
    std::scoped_lock lock{impl_->mutex};
    Statement statement{impl_->db, "UPDATE library_roots SET availability = ?2 WHERE root_id = ?1"};
    statement.bindText(1, rootId);
    statement.bindText(2, rootAvailabilityName(availability));
    statement.run();
    if (sqlite3_changes(impl_->db) != 1) {
        throw std::invalid_argument("The requested library root does not exist.");
    }
}

std::vector<LibraryRootRecord> SqliteLibraryIndex::roots() const {
    std::scoped_lock lock{impl_->mutex};
    Statement statement{impl_->db,
        "SELECT root_id, source_path, availability, scan_generation, last_completed_scan_utc_ms, last_completed_scan_generation "
        "FROM library_roots WHERE root_id NOT LIKE 'atlas:%' ORDER BY root_id"};
    std::vector<LibraryRootRecord> result;
    for (;;) {
        const int step = sqlite3_step(statement.get());
        if (step == SQLITE_DONE) break;
        if (step != SQLITE_ROW) fail(impl_->db, "Reading library roots", step);
        const auto* id = sqlite3_column_text(statement.get(), 0);
        const auto* path = sqlite3_column_text(statement.get(), 1);
        const auto* availability = sqlite3_column_text(statement.get(), 2);
        result.push_back({
            id == nullptr ? std::string{} : std::string{reinterpret_cast<const char*>(id)},
            pathFromUtf8(path),
            parseRootAvailability(availability),
            sqlite3_column_int64(statement.get(), 3),
            sqlite3_column_type(statement.get(), 4) == SQLITE_NULL
                ? std::nullopt
                : std::optional<std::int64_t>{sqlite3_column_int64(statement.get(), 4)},
            sqlite3_column_int64(statement.get(), 5),
        });
    }
    return result;
}

void SqliteLibraryIndex::removeRoot(const std::string& rootId) {
    if (rootId.empty() || rootId.starts_with("atlas:")) throw std::invalid_argument("This is not a library folder.");
    std::scoped_lock lock{impl_->mutex};
    transaction(impl_->db, [&] {
        const auto run = [&](const char* sql) {
            Statement statement{impl_->db, sql};
            statement.bindText(1, rootId);
            statement.run();
        };
        ensureBuiltInRoots(impl_->db);
        execute(impl_->db, "CREATE TEMP TABLE IF NOT EXISTS leaving(document_id TEXT PRIMARY KEY)");
        execute(impl_->db, "DELETE FROM temp.leaving");
        run("INSERT INTO temp.leaving SELECT DISTINCT document_id FROM document_locations WHERE root_id = ?1");
        run("DELETE FROM reconciliation_proposals WHERE previous_root_id = ?1 OR candidate_root_id = ?1");
        // To the innermost other folder that holds the file.
        run("UPDATE OR IGNORE document_locations AS l SET (root_id, last_seen_scan_generation) = "
            "(SELECT r.root_id, r.last_completed_scan_generation FROM library_roots r "
            " WHERE r.root_id <> ?1 AND r.root_id NOT LIKE 'atlas:%' "
            " AND substr(l.source_path, 1, length(rtrim(r.source_path, '/')) + 1) = rtrim(r.source_path, '/') || '/' "
            " ORDER BY length(r.source_path) DESC LIMIT 1) "
            "WHERE l.root_id = ?1 AND EXISTS (SELECT 1 FROM library_roots r "
            " WHERE r.root_id <> ?1 AND r.root_id NOT LIKE 'atlas:%' "
            " AND substr(l.source_path, 1, length(rtrim(r.source_path, '/')) + 1) = rtrim(r.source_path, '/') || '/')");
        run("UPDATE OR IGNORE document_locations AS l SET root_id = 'atlas:opened-files', last_seen_scan_generation = 0 "
            "WHERE l.root_id = ?1 "
            "AND NOT EXISTS (SELECT 1 FROM document_locations o WHERE o.document_id = l.document_id "
            " AND o.root_id NOT IN (?1, 'atlas:removed-books')) "
            "AND EXISTS (SELECT 1 FROM documents d WHERE d.document_id = l.document_id "
            " AND (d.is_favorite = 1 OR d.last_opened_utc_ms IS NOT NULL "
            "  OR EXISTS (SELECT 1 FROM bookmark_overlays b WHERE b.document_id = d.document_id) "
            "  OR EXISTS (SELECT 1 FROM annotation_sets a WHERE a.document_id = d.document_id)))");
        run("DELETE FROM document_locations WHERE root_id = ?1");
        execute(impl_->db, "DELETE FROM document_locations AS mark WHERE mark.root_id = 'atlas:removed-books' "
                           "AND mark.document_id IN (SELECT document_id FROM temp.leaving) AND NOT EXISTS "
                           "(SELECT 1 FROM document_locations o WHERE o.document_id = mark.document_id AND o.root_id <> 'atlas:removed-books')");
        execute(impl_->db, "DELETE FROM reconciliation_proposals WHERE document_id IN (SELECT document_id FROM temp.leaving) "
                           "AND document_id NOT IN (SELECT document_id FROM document_locations)");
        execute(impl_->db, "DELETE FROM documents WHERE document_id IN (SELECT document_id FROM temp.leaving) "
                           "AND document_id NOT IN (SELECT document_id FROM document_locations)");
        run("DELETE FROM library_roots WHERE root_id = ?1");
        if (sqlite3_changes(impl_->db) != 1) throw std::invalid_argument("The requested library folder does not exist.");
    });
}

std::vector<std::filesystem::path> SqliteLibraryIndex::filesOfRoot(const std::string& rootId) const {
    std::scoped_lock lock{impl_->mutex};
    Statement statement{impl_->db, "SELECT source_path FROM document_locations WHERE root_id = ?1"};
    statement.bindText(1, rootId);
    std::vector<std::filesystem::path> files;
    for (int step = sqlite3_step(statement.get()); step != SQLITE_DONE; step = sqlite3_step(statement.get())) {
        if (step != SQLITE_ROW) fail(impl_->db, "Reading a folder's files", step);
        files.push_back(pathFromUtf8(sqlite3_column_text(statement.get(), 0)));
    }
    return files;
}

std::vector<std::pair<std::filesystem::path, std::filesystem::path>> SqliteLibraryIndex::moveRoot(
    const std::string& rootId, const std::filesystem::path& to) {
    if (rootId.empty() || rootId.starts_with("atlas:") || to.empty()) throw std::invalid_argument("This is not a library folder.");
    std::vector<std::pair<std::filesystem::path, std::filesystem::path>> opened;
    std::scoped_lock lock{impl_->mutex};
    transaction(impl_->db, [&] {
        // ?2 the new place; the old one is read from the folder itself.
        const std::string place = "rtrim(?2, '/') || substr(l.source_path, 1 + length((SELECT rtrim(source_path, '/') FROM library_roots WHERE root_id = ?1)))";
        const std::string free = "l.root_id = ?1 AND NOT EXISTS (SELECT 1 FROM document_locations o WHERE o.source_path = " + place
            + " COLLATE NOCASE AND o.root_id <> ?1)";
        const auto bind = [&](Statement& statement) {
            statement.bindText(1, rootId);
            statement.bindText(2, pathToUtf8(to));
        };
        const auto run = [&](const std::string& sql) {
            Statement statement{impl_->db, sql.c_str()};
            bind(statement);
            statement.run();
        };
        {
            const std::string sql = "SELECT l.source_path, " + place + " FROM document_locations l JOIN documents d USING (document_id) "
                                   "WHERE d.last_opened_utc_ms IS NOT NULL AND " + free;
            Statement statement{impl_->db, sql.c_str()};
            bind(statement);
            for (int step = sqlite3_step(statement.get()); step != SQLITE_DONE; step = sqlite3_step(statement.get())) {
                if (step != SQLITE_ROW) fail(impl_->db, "Reading the opened books of a folder", step);
                const auto path = [&](int column) { return pathFromUtf8(sqlite3_column_text(statement.get(), column)); };
                opened.emplace_back(path(0), path(1));
            }
        }
        run("UPDATE document_locations AS l SET source_path = " + place + " WHERE " + free);
        {
            Statement statement{impl_->db, "DELETE FROM reconciliation_proposals WHERE previous_root_id = ?1 OR candidate_root_id = ?1"};
            statement.bindText(1, rootId);
            statement.run();
        }
        run("UPDATE library_roots SET source_path = ?2 WHERE root_id = ?1");
        if (sqlite3_changes(impl_->db) != 1) throw std::invalid_argument("The requested library folder does not exist.");
    });
    return opened;
}

std::int64_t SqliteLibraryIndex::beginRootScan(std::string rootId) {
    if (rootId.empty()) throw std::invalid_argument("A library root ID is required to begin a scan.");
    std::scoped_lock lock{impl_->mutex};
    Statement statement{impl_->db,
        "UPDATE library_roots SET scan_generation = scan_generation + 1 "
        "WHERE root_id = ?1 AND scan_generation < 9223372036854775807 RETURNING scan_generation"};
    statement.bindText(1, rootId);
    const int step = sqlite3_step(statement.get());
    if (step == SQLITE_DONE) {
        throw std::invalid_argument("The requested library root does not exist or exhausted its scan generation.");
    }
    if (step != SQLITE_ROW) fail(impl_->db, "Beginning a library-root scan", step);
    const auto generation = sqlite3_column_int64(statement.get(), 0);
    const int completionStep = sqlite3_step(statement.get());
    if (completionStep != SQLITE_DONE) fail(impl_->db, "Completing the library-root scan start", completionStep);
    return generation;
}

bool SqliteLibraryIndex::markExistingLocationSeen(
    std::string rootId,
    const std::filesystem::path& source,
    std::int64_t scanGeneration) {
    return observeLocation(std::move(rootId), source, scanGeneration, std::nullopt).state
        != IndexedLocationObservationState::unlinked;
}

IndexedLocationObservation SqliteLibraryIndex::observeLocation(
    std::string rootId,
    const std::filesystem::path& source,
    std::int64_t scanGeneration,
    std::optional<std::string> filesystemIdentity) {
    if (rootId.empty() || source.empty() || scanGeneration <= 0) {
        throw std::invalid_argument("A root, source path and positive scan generation are required.");
    }
    if (filesystemIdentity && filesystemIdentity->empty()) {
        throw std::invalid_argument("A supplied filesystem identity cannot be empty.");
    }
    std::scoped_lock lock{impl_->mutex};

    Statement generationStatement{impl_->db,
        "SELECT scan_generation FROM library_roots WHERE root_id = ?1"};
    generationStatement.bindText(1, rootId);
    const int generationStep = sqlite3_step(generationStatement.get());
    if (generationStep == SQLITE_DONE) throw std::invalid_argument("The requested library root does not exist.");
    if (generationStep != SQLITE_ROW) fail(impl_->db, "Reading the library-root scan generation", generationStep);
    if (sqlite3_column_int64(generationStatement.get(), 0) != scanGeneration) {
        throw std::runtime_error("This scan was superseded by a newer library-root scan.");
    }

    const auto sourceText = pathToUtf8(source);
    Statement location{impl_->db,
        "SELECT document_id, filesystem_identity FROM document_locations "
        "WHERE root_id = ?1 AND source_path = ?2"};
    location.bindText(1, rootId);
    location.bindText(2, sourceText);
    const int locationStep = sqlite3_step(location.get());
    if (locationStep == SQLITE_DONE) {
        return {IndexedLocationObservationState::unlinked, {}};
    }
    if (locationStep != SQLITE_ROW) fail(impl_->db, "Reading an indexed location observation", locationStep);
    const auto* documentValue = sqlite3_column_text(location.get(), 0);
    const auto* identityValue = sqlite3_column_text(location.get(), 1);
    const std::string documentId = documentValue == nullptr
        ? std::string{}
        : std::string{reinterpret_cast<const char*>(documentValue)};
    const std::string storedIdentity = identityValue == nullptr
        ? std::string{}
        : std::string{reinterpret_cast<const char*>(identityValue)};

    if (filesystemIdentity && !storedIdentity.empty() && storedIdentity != *filesystemIdentity) {
        return {IndexedLocationObservationState::replaced, documentId};
    }

    const bool initializeIdentity = filesystemIdentity && storedIdentity.empty();
    Statement update{impl_->db,
        "UPDATE document_locations SET last_seen_scan_generation = ?3, "
        "filesystem_identity = CASE WHEN filesystem_identity IS NULL THEN ?4 ELSE filesystem_identity END "
        "WHERE root_id = ?1 AND source_path = ?2"};
    update.bindText(1, rootId);
    update.bindText(2, sourceText);
    update.bindInteger(3, scanGeneration);
    if (filesystemIdentity) update.bindText(4, *filesystemIdentity);
    else update.bindNull(4);
    update.run();
    if (sqlite3_changes(impl_->db) != 1) {
        throw std::runtime_error("The indexed location changed while recording a scan observation.");
    }
    return {
        initializeIdentity
            ? IndexedLocationObservationState::identityInitialized
            : IndexedLocationObservationState::unchanged,
        documentId,
    };
}

void SqliteLibraryIndex::waitForDisk(bool wait) {
    std::scoped_lock lock{impl_->mutex};
    execute(impl_->db, wait ? "PRAGMA synchronous = FULL" : "PRAGMA synchronous = NORMAL");
    if (wait) execute(impl_->db, "PRAGMA wal_checkpoint(PASSIVE)");
}

void SqliteLibraryIndex::finishRootScan(
    std::string rootId,
    std::int64_t scanGeneration,
    LibraryRootAvailability availability,
    std::optional<std::int64_t> completedAtUtcMs) {
    if (rootId.empty() || scanGeneration <= 0) {
        throw std::invalid_argument("A root and positive scan generation are required.");
    }
    if (availability == LibraryRootAvailability::available) {
        if (!completedAtUtcMs || *completedAtUtcMs < 0) {
            throw std::invalid_argument("A completed root scan needs a nonnegative UTC timestamp.");
        }
    } else if (completedAtUtcMs) {
        throw std::invalid_argument("Only a completed root scan may update its completion timestamp.");
    }

    std::scoped_lock lock{impl_->mutex};
    Statement statement{impl_->db,
        "UPDATE library_roots SET availability = ?3, "
        "last_completed_scan_utc_ms = CASE WHEN ?4 IS NULL THEN last_completed_scan_utc_ms ELSE ?4 END, "
        "last_completed_scan_generation = CASE WHEN ?4 IS NULL THEN last_completed_scan_generation ELSE ?2 END "
        "WHERE root_id = ?1 AND scan_generation = ?2"};
    statement.bindText(1, rootId);
    statement.bindInteger(2, scanGeneration);
    statement.bindText(3, rootAvailabilityName(availability));
    if (completedAtUtcMs) statement.bindInteger(4, *completedAtUtcMs);
    else statement.bindNull(4);
    statement.run();
    if (sqlite3_changes(impl_->db) != 1) {
        throw std::runtime_error("This scan was superseded or its library root no longer exists.");
    }
}

void SqliteLibraryIndex::upsertRecord(LibraryRecord record, std::string rootId) {
    if (record.id.empty() || record.source.empty()) {
        throw std::invalid_argument("A library record needs a stable document ID and source path.");
    }
    std::scoped_lock lock{impl_->mutex};
    const auto sourcePath = pathToUtf8(record.source);

    execute(impl_->db, "BEGIN IMMEDIATE");
    try {
        Statement recordStatement{impl_->db,
            "INSERT INTO documents(document_id, title, author, file_name, availability) "
            "VALUES(?1, ?2, ?3, ?4, ?5) ON CONFLICT(document_id) DO UPDATE SET "
            "title = excluded.title, author = excluded.author, file_name = excluded.file_name, availability = excluded.availability"};
        recordStatement.bindText(1, record.id);
        recordStatement.bindText(2, record.title);
        recordStatement.bindText(3, record.author);
        recordStatement.bindText(4, pathToUtf8(record.source.filename()));
        recordStatement.bindText(5, availabilityName(record.availability));
        recordStatement.run();

        if (!rootId.empty()) {
            Statement locationStatement{impl_->db,
                // A location added now was observed now: stamp it with the folder's current scan.
                "INSERT INTO document_locations(document_id, root_id, source_path, last_seen_scan_generation) "
                "VALUES(?1, ?2, ?3, (SELECT scan_generation FROM library_roots WHERE root_id = ?2)) "
                "ON CONFLICT(root_id, source_path) DO UPDATE SET source_path = excluded.source_path "
                "WHERE document_locations.document_id = excluded.document_id"};
            locationStatement.bindText(1, record.id);
            locationStatement.bindText(2, rootId);
            locationStatement.bindText(3, sourcePath);
            locationStatement.run();
            if (sqlite3_changes(impl_->db) != 1) {
                throw std::runtime_error("This path is already linked to a different book; identity reconciliation is required.");
            }
        }
        execute(impl_->db, "COMMIT");
    } catch (...) {
        sqlite3_exec(impl_->db, "ROLLBACK", nullptr, nullptr, nullptr);
        throw;
    }
}

std::vector<LibraryRecord> SqliteLibraryIndex::allRecords() const {
    std::scoped_lock lock{impl_->mutex};
    Statement statement{impl_->db,
        "SELECT d.document_id, d.title, d.author, " ATLAS_EFFECTIVE_AVAILABILITY ", "
        "(SELECT l.source_path FROM document_locations l WHERE l.document_id = d.document_id "
        " ORDER BY l.location_id LIMIT 1) "
        "FROM documents d WHERE " ATLAS_LISTED " ORDER BY d.file_name COLLATE NOCASE, d.document_id"};
    std::vector<LibraryRecord> result;
    for (;;) {
        const int step = sqlite3_step(statement.get());
        if (step == SQLITE_DONE) break;
        if (step != SQLITE_ROW) fail(impl_->db, "Reading all library records", step);
        const auto* id = sqlite3_column_text(statement.get(), 0);
        const auto* title = sqlite3_column_text(statement.get(), 1);
        const auto* author = sqlite3_column_text(statement.get(), 2);
        const auto* availability = sqlite3_column_text(statement.get(), 3);
        const auto* path = sqlite3_column_text(statement.get(), 4);
        result.push_back({
            id == nullptr ? std::string{} : std::string{reinterpret_cast<const char*>(id)},
            pathFromUtf8(path),
            title == nullptr ? std::string{} : std::string{reinterpret_cast<const char*>(title)},
            author == nullptr ? std::string{} : std::string{reinterpret_cast<const char*>(author)},
            parseAvailability(availability),
        });
    }
    return result;
}

std::vector<LibraryRecord> SqliteLibraryIndex::recordsForRoot(std::string rootId) const {
    if (rootId.empty()) return allRecords();
    std::scoped_lock lock{impl_->mutex};
    Statement statement{impl_->db,
        "SELECT DISTINCT d.document_id, d.title, d.author, " ATLAS_EFFECTIVE_AVAILABILITY ", l.source_path "
        "FROM documents d JOIN document_locations l ON l.document_id = d.document_id "
        "WHERE " ATLAS_INSIDE_ROOT(1) " AND " ATLAS_LISTED " ORDER BY d.file_name COLLATE NOCASE, d.document_id"};
    statement.bindText(1, rootId);
    std::vector<LibraryRecord> result;
    for (;;) {
        const int step = sqlite3_step(statement.get());
        if (step == SQLITE_DONE) break;
        if (step != SQLITE_ROW) fail(impl_->db, "Reading records for a library root", step);
        const auto* id = sqlite3_column_text(statement.get(), 0);
        const auto* title = sqlite3_column_text(statement.get(), 1);
        const auto* author = sqlite3_column_text(statement.get(), 2);
        const auto* availability = sqlite3_column_text(statement.get(), 3);
        const auto* path = sqlite3_column_text(statement.get(), 4);
        result.push_back({
            id == nullptr ? std::string{} : std::string{reinterpret_cast<const char*>(id)},
            pathFromUtf8(path),
            title == nullptr ? std::string{} : std::string{reinterpret_cast<const char*>(title)},
            author == nullptr ? std::string{} : std::string{reinterpret_cast<const char*>(author)},
            parseAvailability(availability),
        });
    }
    return result;
}

std::vector<IndexedLocationRecord> SqliteLibraryIndex::locationsByFilesystemIdentity(
    std::string filesystemIdentity) const {
    if (filesystemIdentity.empty()) return {};
    std::scoped_lock lock{impl_->mutex};
    Statement statement{impl_->db,
        "SELECT document_id, root_id, source_path, filesystem_identity, last_seen_scan_generation "
        "FROM document_locations WHERE filesystem_identity = ?1 ORDER BY location_id"};
    statement.bindText(1, filesystemIdentity);
    std::vector<IndexedLocationRecord> result;
    for (;;) {
        const int step = sqlite3_step(statement.get());
        if (step == SQLITE_DONE) break;
        if (step != SQLITE_ROW) fail(impl_->db, "Reading locations by filesystem identity", step);
        const auto text = [&](int column) {
            const auto* value = sqlite3_column_text(statement.get(), column);
            return value == nullptr ? std::string{} : std::string{reinterpret_cast<const char*>(value)};
        };
        result.push_back({
            text(0), text(1), pathFromUtf8(sqlite3_column_text(statement.get(), 2)), text(3),
            sqlite3_column_int64(statement.get(), 4),
        });
    }
    return result;
}

void SqliteLibraryIndex::setLocationFilesystemIdentity(
    std::string documentId,
    std::string rootId,
    const std::filesystem::path& source,
    std::string filesystemIdentity) {
    if (documentId.empty() || rootId.empty() || source.empty() || filesystemIdentity.empty()) {
        throw std::invalid_argument("A document, root, source path and filesystem identity are required.");
    }
    std::scoped_lock lock{impl_->mutex};
    Statement statement{impl_->db,
        "UPDATE document_locations SET filesystem_identity = ?4 "
        "WHERE document_id = ?1 AND root_id = ?2 AND source_path = ?3"};
    statement.bindText(1, documentId);
    statement.bindText(2, rootId);
    statement.bindText(3, pathToUtf8(source));
    statement.bindText(4, filesystemIdentity);
    statement.run();
    if (sqlite3_changes(impl_->db) != 1) {
        throw std::invalid_argument("The requested document location does not exist.");
    }
}

ReconciliationProposalRecord SqliteLibraryIndex::proposeReconciliation(
    std::string proposalId,
    std::string documentId,
    std::string previousRootId,
    const std::filesystem::path& previousSource,
    std::string candidateRootId,
    const std::filesystem::path& candidateSource,
    std::int64_t candidateScanGeneration,
    std::string candidateFilesystemIdentity) {
    if (proposalId.empty() || documentId.empty() || previousRootId.empty() || previousSource.empty()
        || candidateRootId.empty() || candidateSource.empty() || candidateScanGeneration <= 0) {
        throw std::invalid_argument("A complete reconciliation proposal is required.");
    }

    std::scoped_lock lock{impl_->mutex};
    Statement previous{impl_->db,
        "SELECT l.filesystem_identity, l.last_seen_scan_generation, r.availability, "
        "r.last_completed_scan_generation "
        "FROM document_locations l JOIN library_roots r ON r.root_id = l.root_id "
        "WHERE l.document_id = ?1 AND l.root_id = ?2 AND l.source_path = ?3"};
    previous.bindText(1, documentId);
    previous.bindText(2, previousRootId);
    previous.bindText(3, pathToUtf8(previousSource));
    const int previousStep = sqlite3_step(previous.get());
    if (previousStep == SQLITE_DONE) throw std::invalid_argument("The previous document location does not exist.");
    if (previousStep != SQLITE_ROW) fail(impl_->db, "Reading the previous document location", previousStep);
    const auto* previousFilesystemValue = sqlite3_column_text(previous.get(), 0);
    const std::string previousFilesystemIdentity = previousFilesystemValue == nullptr
        ? std::string{}
        : std::string{reinterpret_cast<const char*>(previousFilesystemValue)};
    const auto lastSeenGeneration = sqlite3_column_int64(previous.get(), 1);
    const auto previousRootAvailability = parseRootAvailability(sqlite3_column_text(previous.get(), 2));
    const auto previousCompletedGeneration = sqlite3_column_int64(previous.get(), 3);

    Statement candidateRoot{impl_->db,
        "SELECT availability, scan_generation, last_completed_scan_generation "
        "FROM library_roots WHERE root_id = ?1"};
    candidateRoot.bindText(1, candidateRootId);
    const int candidateRootStep = sqlite3_step(candidateRoot.get());
    if (candidateRootStep == SQLITE_DONE) throw std::invalid_argument("The candidate library root does not exist.");
    if (candidateRootStep != SQLITE_ROW) fail(impl_->db, "Reading the candidate library root", candidateRootStep);
    const auto candidateAvailability = parseRootAvailability(sqlite3_column_text(candidateRoot.get(), 0));
    const auto candidateCurrentGeneration = sqlite3_column_int64(candidateRoot.get(), 1);
    const auto candidateCompletedGeneration = sqlite3_column_int64(candidateRoot.get(), 2);
    if (candidateCurrentGeneration != candidateScanGeneration
        || candidateCompletedGeneration < candidateScanGeneration
        || candidateAvailability != LibraryRootAvailability::available) {
        throw std::runtime_error("The candidate must come from the current successfully completed root scan.");
    }

    PreviousLocationState previousState = PreviousLocationState::available;
    if (previousRootAvailability == LibraryRootAvailability::offline) {
        previousState = PreviousLocationState::rootOffline;
    } else if (previousRootAvailability != LibraryRootAvailability::available) {
        previousState = PreviousLocationState::scanIncomplete;
    } else if (previousCompletedGeneration > lastSeenGeneration) {
        previousState = PreviousLocationState::missingAfterCompleteScan;
    }

    std::optional<bool> sameFilesystemIdentity;
    if (!previousFilesystemIdentity.empty() && !candidateFilesystemIdentity.empty()) {
        sameFilesystemIdentity = previousFilesystemIdentity == candidateFilesystemIdentity;
    }
    const auto resolution = reconcileDocumentIdentity({
        .samePath = previousRootId == candidateRootId && previousSource == candidateSource,
        .previousLocation = previousState,
        .sameFilesystemIdentity = sameFilesystemIdentity,
    });

    Statement insert{impl_->db,
        "INSERT INTO reconciliation_proposals("
        "proposal_id, document_id, previous_root_id, previous_source_path, "
        "candidate_root_id, candidate_source_path, candidate_scan_generation, "
        "candidate_filesystem_identity, decision, may_relink_automatically) "
        "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10)"};
    insert.bindText(1, proposalId);
    insert.bindText(2, documentId);
    insert.bindText(3, previousRootId);
    insert.bindText(4, pathToUtf8(previousSource));
    insert.bindText(5, candidateRootId);
    insert.bindText(6, pathToUtf8(candidateSource));
    insert.bindInteger(7, candidateScanGeneration);
    insert.bindText(8, candidateFilesystemIdentity);
    insert.bindText(9, identityDecisionName(resolution.decision));
    insert.bindInteger(10, resolution.mayRelinkAutomatically ? 1 : 0);
    insert.run();

    return {
        std::move(proposalId), std::move(documentId), std::move(previousRootId), previousSource,
        std::move(candidateRootId), candidateSource, candidateScanGeneration, resolution.decision,
        resolution.mayRelinkAutomatically, ReconciliationProposalState::pending,
    };
}

std::vector<ReconciliationProposalRecord> SqliteLibraryIndex::reconciliationProposals() const {
    std::scoped_lock lock{impl_->mutex};
    Statement statement{impl_->db,
        "SELECT proposal_id, document_id, previous_root_id, previous_source_path, "
        "candidate_root_id, candidate_source_path, candidate_scan_generation, decision, "
        "may_relink_automatically, state FROM reconciliation_proposals "
        "ORDER BY created_utc_ms, proposal_id"};
    std::vector<ReconciliationProposalRecord> result;
    for (;;) {
        const int step = sqlite3_step(statement.get());
        if (step == SQLITE_DONE) break;
        if (step != SQLITE_ROW) fail(impl_->db, "Reading reconciliation proposals", step);
        const auto text = [&](int column) {
            const auto* value = sqlite3_column_text(statement.get(), column);
            return value == nullptr ? std::string{} : std::string{reinterpret_cast<const char*>(value)};
        };
        result.push_back({
            text(0), text(1), text(2), pathFromUtf8(sqlite3_column_text(statement.get(), 3)),
            text(4), pathFromUtf8(sqlite3_column_text(statement.get(), 5)),
            sqlite3_column_int64(statement.get(), 6),
            parseIdentityDecision(sqlite3_column_text(statement.get(), 7)),
            sqlite3_column_int(statement.get(), 8) != 0,
            parseProposalState(sqlite3_column_text(statement.get(), 9)),
        });
    }
    return result;
}

void SqliteLibraryIndex::applyReconciliation(std::string proposalId) {
    if (proposalId.empty()) throw std::invalid_argument("A reconciliation proposal ID is required.");
    std::scoped_lock lock{impl_->mutex};
    execute(impl_->db, "BEGIN IMMEDIATE");
    try {
        Statement proposal{impl_->db,
            "SELECT p.document_id, p.previous_root_id, p.previous_source_path, "
            "p.candidate_root_id, p.candidate_source_path, p.candidate_scan_generation, "
            "p.candidate_filesystem_identity, p.decision, p.may_relink_automatically, p.state, "
            "l.filesystem_identity, l.last_seen_scan_generation, previous_root.availability, "
            "previous_root.last_completed_scan_generation, candidate_root.availability, "
            "candidate_root.scan_generation, candidate_root.last_completed_scan_generation "
            "FROM reconciliation_proposals p "
            "JOIN document_locations l ON l.document_id = p.document_id "
            " AND l.root_id = p.previous_root_id AND l.source_path = p.previous_source_path "
            "JOIN library_roots previous_root ON previous_root.root_id = p.previous_root_id "
            "JOIN library_roots candidate_root ON candidate_root.root_id = p.candidate_root_id "
            "WHERE p.proposal_id = ?1"};
        proposal.bindText(1, proposalId);
        const int step = sqlite3_step(proposal.get());
        if (step == SQLITE_DONE) throw std::invalid_argument("The reconciliation proposal or previous location no longer exists.");
        if (step != SQLITE_ROW) fail(impl_->db, "Reading the reconciliation proposal", step);
        const auto text = [&](int column) {
            const auto* value = sqlite3_column_text(proposal.get(), column);
            return value == nullptr ? std::string{} : std::string{reinterpret_cast<const char*>(value)};
        };
        const auto documentId = text(0);
        const auto previousRootId = text(1);
        const auto previousSource = text(2);
        const auto candidateRootId = text(3);
        const auto candidateSourceText = text(4);
        const auto candidateSource = pathFromUtf8(
            reinterpret_cast<const unsigned char*>(candidateSourceText.c_str()));
        const auto candidateGeneration = sqlite3_column_int64(proposal.get(), 5);
        const auto candidateFilesystemIdentity = text(6);
        const auto decision = parseIdentityDecision(sqlite3_column_text(proposal.get(), 7));
        const bool mayRelink = sqlite3_column_int(proposal.get(), 8) != 0;
        const auto state = parseProposalState(sqlite3_column_text(proposal.get(), 9));
        const auto previousFilesystemIdentity = text(10);
        const auto previousLastSeen = sqlite3_column_int64(proposal.get(), 11);
        const auto previousAvailability = parseRootAvailability(sqlite3_column_text(proposal.get(), 12));
        const auto previousCompletedGeneration = sqlite3_column_int64(proposal.get(), 13);
        const auto candidateAvailability = parseRootAvailability(sqlite3_column_text(proposal.get(), 14));
        const auto candidateCurrentGeneration = sqlite3_column_int64(proposal.get(), 15);
        const auto candidateCompletedGeneration = sqlite3_column_int64(proposal.get(), 16);

        if (state != ReconciliationProposalState::pending
            || decision != IdentityDecision::confidentMove || !mayRelink
            || previousAvailability != LibraryRootAvailability::available
            || previousCompletedGeneration <= previousLastSeen
            || candidateAvailability != LibraryRootAvailability::available
            || candidateCurrentGeneration != candidateGeneration
            || candidateCompletedGeneration < candidateGeneration
            || previousFilesystemIdentity.empty()
            || previousFilesystemIdentity != candidateFilesystemIdentity) {
            throw std::runtime_error("The reconciliation proposal is not a currently proven safe move.");
        }

        Statement move{impl_->db,
            "UPDATE document_locations SET root_id = ?2, source_path = ?3, "
            "last_seen_scan_generation = ?4, filesystem_identity = ?5 "
            "WHERE document_id = ?1 AND root_id = ?6 AND source_path = ?7"};
        move.bindText(1, documentId);
        move.bindText(2, candidateRootId);
        move.bindText(3, candidateSourceText);
        move.bindInteger(4, candidateGeneration);
        move.bindText(5, candidateFilesystemIdentity);
        move.bindText(6, previousRootId);
        move.bindText(7, previousSource);
        move.run();
        if (sqlite3_changes(impl_->db) != 1) {
            throw std::runtime_error("The move target conflicts with another indexed location.");
        }

        Statement document{impl_->db, "UPDATE documents SET file_name = ?2 WHERE document_id = ?1"};
        document.bindText(1, documentId);
        document.bindText(2, pathToUtf8(candidateSource.filename()));
        document.run();

        Statement applied{impl_->db,
            "UPDATE reconciliation_proposals SET state = 'applied' "
            "WHERE proposal_id = ?1 AND state = 'pending'"};
        applied.bindText(1, proposalId);
        applied.run();
        if (sqlite3_changes(impl_->db) != 1) throw std::runtime_error("The reconciliation proposal changed concurrently.");
        withdrawProposals(impl_->db, documentId); // the others were about the place it left
        execute(impl_->db, "COMMIT");
    } catch (...) {
        sqlite3_exec(impl_->db, "ROLLBACK", nullptr, nullptr, nullptr);
        throw;
    }
}

void SqliteLibraryIndex::dismissReconciliation(std::string proposalId) {
    if (proposalId.empty()) throw std::invalid_argument("A reconciliation proposal ID is required.");
    std::scoped_lock lock{impl_->mutex};
    Statement statement{impl_->db,
        "UPDATE reconciliation_proposals SET state = 'dismissed' "
        "WHERE proposal_id = ?1 AND state = 'pending'"};
    statement.bindText(1, proposalId);
    statement.run();
    if (sqlite3_changes(impl_->db) != 1) {
        throw std::runtime_error("Only a pending reconciliation proposal can be dismissed.");
    }
}

void SqliteLibraryIndex::setFavorite(std::string documentId, bool favorite) {
    std::scoped_lock lock{impl_->mutex};
    Statement statement{impl_->db, "UPDATE documents SET is_favorite = ?2 WHERE document_id = ?1"};
    statement.bindText(1, documentId);
    statement.bindInteger(2, favorite ? 1 : 0);
    statement.run();
    if (sqlite3_changes(impl_->db) != 1) {
        throw std::invalid_argument("The requested library record does not exist.");
    }
}

void SqliteLibraryIndex::recordOpened(std::string documentId, std::int64_t openedAtUtcMs) {
    if (openedAtUtcMs < 0) throw std::invalid_argument("The open time must be a nonnegative UTC timestamp.");
    std::scoped_lock lock{impl_->mutex};
    Statement statement{impl_->db, "UPDATE documents SET last_opened_utc_ms = ?2 WHERE document_id = ?1"};
    statement.bindText(1, documentId);
    statement.bindInteger(2, openedAtUtcMs);
    statement.run();
    if (sqlite3_changes(impl_->db) != 1) {
        throw std::invalid_argument("The requested library record does not exist.");
    }
    showBooks(impl_->db, "document_id = ?1", documentId);
}

void SqliteLibraryIndex::takeOutBook(const std::string& documentId) {
    std::scoped_lock lock{impl_->mutex};
    transaction(impl_->db, [&] {
        ensureBuiltInRoots(impl_->db);
        Statement mark{impl_->db, "INSERT OR IGNORE INTO document_locations(document_id, root_id, source_path) "
                                  "SELECT document_id, 'atlas:removed-books', ':' || document_id FROM documents WHERE document_id = ?1"};
        mark.bindText(1, documentId);
        mark.run();
        withdrawProposals(impl_->db, documentId);
    });
}

void SqliteLibraryIndex::showBooksIn(const std::filesystem::path& folder) {
    std::scoped_lock lock{impl_->mutex};
    showBooks(impl_->db, "document_id IN (SELECT document_id FROM document_locations "
                         "WHERE substr(source_path, 1, length(rtrim(?1, '/')) + 1) = rtrim(?1, '/') || '/')", pathToUtf8(folder));
}

bool SqliteLibraryIndex::holdsWork(const std::string& documentId) const {
    std::scoped_lock lock{impl_->mutex};
    Statement statement{impl_->db,
        "SELECT EXISTS (SELECT 1 FROM bookmark_nodes n WHERE n.document_id = ?1 AND n.deleted_utc_ms IS NULL AND (n.storage_state <> 'embedded' "
        " OR n.description <> '' OR EXISTS (SELECT 1 FROM bookmark_node_tags t WHERE t.node_id = n.node_id))) "
        "OR EXISTS (SELECT 1 FROM annotations a WHERE a.document_id = ?1 AND a.deleted_utc_ms IS NULL AND a.storage_state <> 'embedded')"};
    statement.bindText(1, documentId);
    return sqlite3_step(statement.get()) == SQLITE_ROW && sqlite3_column_int(statement.get(), 0) != 0;
}

std::vector<std::string> SqliteLibraryIndex::documentsAtPath(const std::filesystem::path& source) const {
    std::scoped_lock lock{impl_->mutex};
    const auto key = pathToUtf8(source);
    std::vector<std::string> result;
    for (const char* sql : {"SELECT DISTINCT document_id FROM document_locations WHERE source_path = ?1 "
                            "AND root_id <> 'atlas:replaced-files' ORDER BY document_id",
                            "SELECT DISTINCT document_id FROM document_locations WHERE source_path = ?1 COLLATE NOCASE "
                            "AND root_id <> 'atlas:replaced-files' ORDER BY document_id"}) {
        Statement statement{impl_->db, sql};
        statement.bindText(1, key);
        for (;;) {
            const int step = sqlite3_step(statement.get());
            if (step == SQLITE_DONE) break;
            if (step != SQLITE_ROW) fail(impl_->db, "Finding a document by path", step);
            result.emplace_back(reinterpret_cast<const char*>(sqlite3_column_text(statement.get(), 0)));
        }
        if (!result.empty()) break;
    }
    return result;
}

void SqliteLibraryIndex::registerOpenedFile(std::string documentId, const std::filesystem::path& source,
                                            const std::string& filesystemIdentity) {
    {
        std::scoped_lock lock{impl_->mutex};
        ensureBuiltInRoots(impl_->db);
    }
    upsertRecord({documentId, source, {}, {}, atlas::document::Availability::available},
                 std::string{openedFilesRootId});
    if (!filesystemIdentity.empty()) noteFileIdentity(documentId, source, filesystemIdentity);
}

void SqliteLibraryIndex::noteFileIdentity(const std::string& documentId, const std::filesystem::path& source,
                                          const std::string& filesystemIdentity) {
    if (filesystemIdentity.empty()) return;
    std::scoped_lock lock{impl_->mutex};
    Statement statement{impl_->db,
        "UPDATE document_locations SET filesystem_identity = ?3 WHERE document_id = ?1 "
        "AND source_path = ?2 COLLATE NOCASE AND filesystem_identity IS NOT ?3"};
    statement.bindText(1, documentId);
    statement.bindText(2, pathToUtf8(source));
    statement.bindText(3, filesystemIdentity);
    statement.run();
}

void SqliteLibraryIndex::moveBook(const std::string& documentId, const std::filesystem::path& source,
                                  const std::string& filesystemIdentity) {
    std::scoped_lock lock{impl_->mutex};
    transaction(impl_->db, [&] {
        ensureBuiltInRoots(impl_->db);
        // The next scan of its folder takes it in from there.
        Statement forget{impl_->db, "DELETE FROM document_locations WHERE document_id = ?1"};
        forget.bindText(1, documentId);
        forget.run();
        Statement place{impl_->db,
            "INSERT INTO document_locations(document_id, root_id, source_path, filesystem_identity) "
            "VALUES(?1, 'atlas:opened-files', ?2, ?3)"};
        place.bindText(1, documentId);
        place.bindText(2, pathToUtf8(source));
        place.bindText(3, filesystemIdentity);
        place.run();
        Statement document{impl_->db, "UPDATE documents SET file_name = ?2, availability = 'available' WHERE document_id = ?1"};
        document.bindText(1, documentId);
        document.bindText(2, pathToUtf8(source.filename()));
        document.run();
        withdrawProposals(impl_->db, documentId);
    });
}

void SqliteLibraryIndex::separateBook(const std::string& documentId, const std::filesystem::path& source,
                                      const std::string& newDocumentId, const std::string& filesystemIdentity) {
    std::scoped_lock lock{impl_->mutex};
    transaction(impl_->db, [&] {
        ensureBuiltInRoots(impl_->db);
        const auto path = pathToUtf8(source);
        Statement created{impl_->db, "INSERT INTO documents(document_id, file_name) VALUES(?1, ?2)"};
        created.bindText(1, newDocumentId);
        created.bindText(2, pathToUtf8(source.filename()));
        created.run();
        // A copy of the place for the earlier book, then the place itself for the new one.
        Statement kept{impl_->db,
            "INSERT INTO document_locations(document_id, root_id, last_seen_scan_generation, source_path) "
            "SELECT document_id, 'atlas:replaced-files', 1, source_path || CASE WHEN EXISTS (SELECT 1 FROM document_locations other "
            " WHERE other.root_id = 'atlas:replaced-files' AND other.source_path = document_locations.source_path) "
            " THEN ' (' || location_id || ')' ELSE '' END "
            "FROM document_locations WHERE document_id = ?1 AND source_path = ?2 COLLATE NOCASE ORDER BY location_id LIMIT 1"};
        kept.bindText(1, documentId);
        kept.bindText(2, path);
        kept.run();
        if (sqlite3_changes(impl_->db) != 1) throw std::invalid_argument("The book is not at this place.");
        Statement taken{impl_->db,
            "UPDATE document_locations SET document_id = ?3, filesystem_identity = ?4 "
            "WHERE document_id = ?1 AND source_path = ?2 COLLATE NOCASE AND root_id <> 'atlas:replaced-files'"};
        taken.bindText(1, documentId);
        taken.bindText(2, path);
        taken.bindText(3, newDocumentId);
        if (filesystemIdentity.empty()) taken.bindNull(4);
        else taken.bindText(4, filesystemIdentity);
        taken.run();
        withdrawProposals(impl_->db, documentId);
    });
}

void SqliteLibraryIndex::keepOneRecord(const std::string& keepId, const std::filesystem::path& source) {
    std::scoped_lock lock{impl_->mutex};
    const auto path = pathToUtf8(source);
    std::vector<std::string> others;
    {
        Statement statement{impl_->db,
            "SELECT DISTINCT document_id FROM document_locations WHERE source_path = ?1 COLLATE NOCASE "
            "AND root_id <> 'atlas:replaced-files' AND document_id <> ?2"};
        statement.bindText(1, path);
        statement.bindText(2, keepId);
        while (sqlite3_step(statement.get()) == SQLITE_ROW)
            others.emplace_back(reinterpret_cast<const char*>(sqlite3_column_text(statement.get(), 0)));
    }
    transaction(impl_->db, [&] {
        for (const auto& other : others) {
            Statement facts{impl_->db,
                "UPDATE documents SET is_favorite = max(is_favorite, (SELECT is_favorite FROM documents WHERE document_id = ?2)), "
                "last_opened_utc_ms = max(coalesce(last_opened_utc_ms, 0), (SELECT coalesce(last_opened_utc_ms, 0) FROM documents "
                "WHERE document_id = ?2)) WHERE document_id = ?1"};
            facts.bindText(1, keepId);
            facts.bindText(2, other);
            facts.run();
            Statement never{impl_->db, "UPDATE documents SET last_opened_utc_ms = NULL WHERE document_id = ?1 AND last_opened_utc_ms = 0"};
            never.bindText(1, keepId);
            never.run();
            for (const char* sql : {"DELETE FROM document_locations WHERE document_id = ?1",
                                    "DELETE FROM reconciliation_proposals WHERE document_id = ?1",
                                    "DELETE FROM annotations WHERE document_id = ?1",
                                    "DELETE FROM annotation_sets WHERE document_id = ?1",
                                    "DELETE FROM bookmark_base_snapshots WHERE document_id = ?1",
                                    "UPDATE bookmark_nodes SET parent_id = NULL WHERE document_id = ?1",
                                    "DELETE FROM bookmark_nodes WHERE document_id = ?1",
                                    "DELETE FROM bookmark_overlays WHERE document_id = ?1",
                                    "DELETE FROM documents WHERE document_id = ?1"}) {
                Statement gone{impl_->db, sql};
                gone.bindText(1, other);
                gone.run();
            }
        }
    });
}

void SqliteLibraryIndex::acceptReplacement(const std::string& rootId, const std::filesystem::path& source,
                                           std::int64_t scanGeneration, const std::string& filesystemIdentity) {
    std::scoped_lock lock{impl_->mutex};
    Statement statement{impl_->db,
        "UPDATE document_locations SET filesystem_identity = ?4, last_seen_scan_generation = ?3 "
        "WHERE root_id = ?1 AND source_path = ?2 RETURNING document_id"};
    statement.bindText(1, rootId);
    statement.bindText(2, pathToUtf8(source));
    statement.bindInteger(3, scanGeneration);
    statement.bindText(4, filesystemIdentity);
    if (sqlite3_step(statement.get()) != SQLITE_ROW) return;
    const std::string documentId{reinterpret_cast<const char*>(sqlite3_column_text(statement.get(), 0))};
    statement.run();
    withdrawProposals(impl_->db, documentId);
}

bool SqliteLibraryIndex::needsInspection(const std::string& documentId, std::int64_t sizeBytes, std::int64_t modifiedUtcMs) const {
    if (sizeBytes < 0 || modifiedUtcMs < 0) return false;
    std::scoped_lock lock{impl_->mutex};
    Statement statement{impl_->db,
        "SELECT file_size_bytes IS NOT ?2 OR modified_utc_ms IS NOT ?3 FROM documents WHERE document_id = ?1"};
    statement.bindText(1, documentId);
    statement.bindInteger(2, sizeBytes);
    statement.bindInteger(3, modifiedUtcMs);
    return sqlite3_step(statement.get()) == SQLITE_ROW && sqlite3_column_int(statement.get(), 0) != 0;
}

void SqliteLibraryIndex::recordInspection(const std::string& documentId, const std::string& title, const std::string& author,
                                          atlas::document::Availability availability, std::int64_t sizeBytes,
                                          std::int64_t modifiedUtcMs) {
    std::scoped_lock lock{impl_->mutex};
    Statement statement{impl_->db,
        "UPDATE documents SET title = ?2, author = ?3, availability = ?4, file_size_bytes = ?5, modified_utc_ms = ?6 "
        "WHERE document_id = ?1"};
    statement.bindText(1, documentId);
    statement.bindText(2, title);
    statement.bindText(3, author);
    statement.bindText(4, availabilityName(availability));
    if (sizeBytes < 0 || modifiedUtcMs < 0) {
        statement.bindNull(5);
        statement.bindNull(6);
    } else {
        statement.bindInteger(5, sizeBytes);
        statement.bindInteger(6, modifiedUtcMs);
    }
    statement.run();
}

bool SqliteLibraryIndex::refreshProposal(const std::string& rootId, const std::filesystem::path& source,
                                         const std::string& filesystemIdentity, std::int64_t scanGeneration) {
    std::scoped_lock lock{impl_->mutex};
    const auto run = [&](const char* sql) {
        Statement statement{impl_->db, sql};
        statement.bindText(1, rootId);
        statement.bindText(2, pathToUtf8(source));
        statement.bindText(3, filesystemIdentity);
        statement.bindInteger(4, scanGeneration);
        statement.run();
        return sqlite3_changes(impl_->db);
    };
    if (run("UPDATE reconciliation_proposals SET candidate_scan_generation = ?4 WHERE state = 'pending' "
            "AND candidate_root_id = ?1 AND candidate_source_path = ?2 AND candidate_filesystem_identity = ?3") > 0) return true;
    run("UPDATE reconciliation_proposals SET state = 'dismissed' WHERE state = 'pending' "
        "AND candidate_root_id = ?1 AND candidate_source_path = ?2 AND candidate_filesystem_identity <> ?3 AND ?4 > 0");
    return false;
}

std::string SqliteLibraryIndex::adoptOpenedFile(
    std::string rootId, const std::filesystem::path& source, std::int64_t scanGeneration) {
    if (rootId.empty() || source.empty() || scanGeneration <= 0) return {};
    std::scoped_lock lock{impl_->mutex};
    const auto sourceText = pathToUtf8(source);
    Statement statement{impl_->db,
        "UPDATE document_locations SET root_id = ?1, source_path = ?2, last_seen_scan_generation = ?3 "
        "WHERE location_id = (SELECT location_id FROM document_locations "
        " WHERE root_id = 'atlas:opened-files' AND source_path = ?2 COLLATE NOCASE ORDER BY location_id LIMIT 1) "
        "RETURNING document_id"};
    statement.bindText(1, rootId);
    statement.bindText(2, sourceText);
    statement.bindInteger(3, scanGeneration);
    const int step = sqlite3_step(statement.get());
    if (step == SQLITE_DONE) return {};
    if (step != SQLITE_ROW) fail(impl_->db, "Taking an opened file into its folder", step);
    std::string documentId{reinterpret_cast<const char*>(sqlite3_column_text(statement.get(), 0))};
    if (const int end = sqlite3_step(statement.get()); end != SQLITE_DONE) fail(impl_->db, "Taking an opened file into its folder", end);
    return documentId;
}

std::vector<IndexedLocationRecord> SqliteLibraryIndex::openedFiles() const {
    std::scoped_lock lock{impl_->mutex};
    Statement statement{impl_->db,
        "SELECT document_id, root_id, source_path, filesystem_identity, last_seen_scan_generation "
        "FROM document_locations WHERE root_id = 'atlas:opened-files' ORDER BY location_id"};
    std::vector<IndexedLocationRecord> result;
    for (;;) {
        const int step = sqlite3_step(statement.get());
        if (step == SQLITE_DONE) break;
        if (step != SQLITE_ROW) fail(impl_->db, "Reading opened files", step);
        const auto text = [&](int column) {
            const auto* value = sqlite3_column_text(statement.get(), column);
            return value == nullptr ? std::string{} : std::string{reinterpret_cast<const char*>(value)};
        };
        result.push_back({
            text(0), text(1), pathFromUtf8(sqlite3_column_text(statement.get(), 2)), text(3),
            sqlite3_column_int64(statement.get(), 4),
        });
    }
    return result;
}

void SqliteLibraryIndex::setDocumentAvailability(
    std::string documentId, atlas::document::Availability availability) {
    std::scoped_lock lock{impl_->mutex};
    Statement statement{impl_->db, "UPDATE documents SET availability = ?2 WHERE document_id = ?1"};
    statement.bindText(1, documentId);
    statement.bindText(2, availabilityName(availability));
    statement.run();
}

std::vector<LibraryRecord> SqliteLibraryIndex::favorites() const {
    std::scoped_lock lock{impl_->mutex};
    Statement statement{impl_->db,
        "SELECT d.document_id, d.title, d.author, " ATLAS_EFFECTIVE_AVAILABILITY ", "
        "(SELECT l.source_path FROM document_locations l WHERE l.document_id = d.document_id ORDER BY l.location_id LIMIT 1) "
        "FROM documents d WHERE d.is_favorite = 1 AND " ATLAS_LISTED " ORDER BY d.file_name COLLATE NOCASE, d.document_id"};
    std::vector<LibraryRecord> result;
    for (;;) {
        const int step = sqlite3_step(statement.get());
        if (step == SQLITE_DONE) break;
        if (step != SQLITE_ROW) fail(impl_->db, "Reading favorites", step);
        const auto* id = sqlite3_column_text(statement.get(), 0);
        const auto* title = sqlite3_column_text(statement.get(), 1);
        const auto* author = sqlite3_column_text(statement.get(), 2);
        const auto* availability = sqlite3_column_text(statement.get(), 3);
        const auto* path = sqlite3_column_text(statement.get(), 4);
        result.push_back({
            id == nullptr ? std::string{} : std::string{reinterpret_cast<const char*>(id)},
            pathFromUtf8(path),
            title == nullptr ? std::string{} : std::string{reinterpret_cast<const char*>(title)},
            author == nullptr ? std::string{} : std::string{reinterpret_cast<const char*>(author)},
            parseAvailability(availability),
        });
    }
    return result;
}

} // namespace atlas::index
