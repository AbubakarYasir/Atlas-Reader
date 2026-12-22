#include "app/annotations/SqliteAnnotationStore.h"

#include "app/storage/SqliteProfile.h"
#include "core/annotations/GeometryCodec.h"

#include <algorithm>
#include <array>
#include <limits>
#include <mutex>
#include <optional>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace atlas::annotations {
namespace {

using storage::execute;
using storage::Statement;
using storage::Transaction;

constexpr int minimumSchemaVersion = 6; // migration 6 adds the annotation tables

constexpr std::array<std::pair<StorageState, std::string_view>, 6> stateNames{{
    {StorageState::embedded, "embedded"},
    {StorageState::localOnly, "local_only"},
    {StorageState::pendingEmbed, "pending_embed"},
    {StorageState::localOverride, "local_override"},
    {StorageState::locallyHidden, "locally_hidden"},
    {StorageState::conflict, "conflict"},
}};

[[nodiscard]] std::string_view stateName(StorageState state) {
    for (const auto& [value, name] : stateNames) {
        if (value == state) return name;
    }
    throw StoreRuleViolation{"unknownState"};
}

[[nodiscard]] StorageState storedState(std::string_view stored) {
    for (const auto& [value, name] : stateNames) {
        if (name == stored) return value;
    }
    throw std::runtime_error("The profile contains an unknown annotation state.");
}

[[nodiscard]] bool isAtlasOnly(StorageState state) noexcept {
    return state == StorageState::localOnly || state == StorageState::pendingEmbed;
}

// reply_to holds the one a comment belongs to, as /IRT does in a PDF: the one it answers, or
// with this before it the one its group is named after.
constexpr std::string_view groupMark = "group:";

// The columns both tables share, in the order bindShared and readShared use.
constexpr const char* sharedColumns =
    "document_id, annotation_id, page_index, draw_order, kind, color, opacity, width, geometry, contents, author, "
    "created, modified, hidden, editable, pdf_ref, pdf_index, pdf_name, font_size, pdf_hidden, reply_to, pdf_not_drawn, "
    "fill, dash, frame, cloud, line_ends, text_look, locked, subject, status, status_by, status_at, checked, checked_by, checked_at";
constexpr int sharedColumnCount = 36;

void bindShared(Statement& statement, std::string_view documentId, const Annotation& a) {
    statement.text(1, documentId);
    statement.text(2, a.id);
    statement.integer(3, a.page);
    statement.integer(4, a.order);
    statement.text(5, kindName(a.kind));
    statement.integer(6, a.color);
    statement.real(7, a.opacity);
    statement.real(8, a.width);
    statement.blob(9, encodeGeometry(a));
    statement.text(10, a.contents);
    statement.text(11, a.author);
    statement.text(12, a.created);
    statement.text(13, a.modified);
    statement.integer(14, a.hidden ? 1 : 0);
    statement.integer(15, a.editable ? 1 : 0);
    statement.textOrNull(16, a.pdfRef);
    if (a.pdfIndex) statement.integer(17, *a.pdfIndex);
    else statement.null(17);
    statement.text(18, a.pdfName);
    statement.real(19, a.fontSize);
    statement.integer(20, a.hiddenInPdf ? 1 : 0);
    statement.text(21, a.group.empty() ? a.replyTo : std::string{groupMark} + a.group);
    statement.integer(22, a.notDrawn ? 1 : 0);
    statement.integer(23, a.fill);
    statement.text(24, dashText(a.dash));
    statement.integer(25, a.frame);
    statement.real(26, a.cloud);
    statement.text(27, std::string{lineEndName(a.fromEnd)} + ' ' + lineEndName(a.toEnd));
    statement.text(28, textLookText(a.text));
    statement.integer(29, a.locked ? 1 : 0);
    statement.text(30, a.subject);
    statement.text(31, a.review.status);
    statement.text(32, a.review.statusBy);
    statement.text(33, a.review.statusAt);
    statement.integer(34, a.review.checked ? 1 : 0);
    statement.text(35, a.review.checkedBy);
    statement.text(36, a.review.checkedAt);
}

[[nodiscard]] std::uint32_t unsigned32(std::int64_t value) {
    if (value < 0 || value > std::numeric_limits<std::uint32_t>::max()) {
        throw std::runtime_error("The profile contains a damaged annotation.");
    }
    return static_cast<std::uint32_t>(value);
}

[[nodiscard]] Annotation readShared(const Statement& row) {
    Annotation a;
    a.id = row.string(1);
    a.page = unsigned32(row.int64(2));
    a.order = row.int64(3);
    a.color = unsigned32(row.int64(5));
    a.opacity = static_cast<float>(row.real(6));
    a.width = static_cast<float>(row.real(7));
    if (!kindFromName(row.string(4), a.kind) || !decodeGeometry(row.bytes(8), a)) {
        throw std::runtime_error("The profile contains a damaged annotation.");
    }
    a.contents = row.string(9);
    a.author = row.string(10);
    a.created = row.string(11);
    a.modified = row.string(12);
    a.hidden = row.int64(13) != 0;
    a.editable = row.int64(14) != 0;
    a.pdfRef = row.string(15);
    if (!row.isNull(16)) a.pdfIndex = unsigned32(row.int64(16));
    a.pdfName = row.string(17);
    a.fontSize = static_cast<float>(row.real(18));
    a.hiddenInPdf = row.int64(19) != 0;
    const std::string belongs = row.string(20);
    if (belongs.starts_with(groupMark)) a.group = belongs.substr(groupMark.size());
    else a.replyTo = belongs;
    a.notDrawn = row.int64(21) != 0;
    a.fill = unsigned32(row.int64(22));
    if (auto dash = dashFromText(row.string(23))) a.dash = std::move(*dash);
    else throw std::runtime_error("The profile contains a damaged annotation.");
    a.frame = unsigned32(row.int64(24));
    a.cloud = static_cast<float>(row.real(25));
    const std::string ends = row.string(26);
    const std::size_t gap = std::min(ends.find(' '), ends.size());
    const auto fromEnd = lineEndFromName(std::string_view{ends}.substr(0, gap));
    const auto toEnd = lineEndFromName(std::string_view{ends}.substr(std::min(gap + 1, ends.size())));
    auto look = textLookFromText(row.string(27));
    if (!fromEnd || !toEnd || !look) throw std::runtime_error("The profile contains a damaged annotation.");
    a.fromEnd = *fromEnd;
    a.toEnd = *toEnd;
    a.text = std::move(*look);
    a.locked = row.int64(28) != 0;
    a.subject = row.string(29);
    a.review = {row.string(30), row.string(31), row.string(32), row.int64(33) != 0, row.string(34), row.string(35)};
    return a;
}

} // namespace

struct SqliteAnnotationStore::Impl final {
    sqlite3* db{};
    mutable std::mutex mutex;
    std::function<void(std::string_view)> faultHook;

    [[nodiscard]] std::int64_t revision(std::string_view documentId) const {
        Statement statement{db, "SELECT revision FROM annotation_sets WHERE document_id = ?1"};
        statement.text(1, documentId);
        return statement.row() ? statement.int64(0) : 0;
    }

    void expectRevision(std::string_view documentId, std::int64_t expected) const {
        if (revision(documentId) != expected) {
            throw StoreRevisionConflict{"The annotations changed since they were loaded."};
        }
    }

    void ensureSet(std::string_view documentId) const {
        Statement statement{db, "INSERT INTO annotation_sets(document_id, revision) VALUES (?1, 0) "
                                "ON CONFLICT(document_id) DO NOTHING"};
        statement.text(1, documentId);
        statement.run();
    }

    [[nodiscard]] std::int64_t bumpRevision(std::string_view documentId) const {
        Statement statement{db, "UPDATE annotation_sets SET revision = revision + 1, "
                                "updated_utc_ms = unixepoch('subsec') * 1000 WHERE document_id = ?1"};
        statement.text(1, documentId);
        statement.run();
        return revision(documentId);
    }

    [[nodiscard]] std::vector<Annotation> live(std::string_view documentId, std::vector<std::string>* damaged = nullptr) const {
        Statement statement{db, (std::string{"SELECT "} + sharedColumns + ", storage_state FROM annotations "
                                 "WHERE document_id = ?1 AND deleted_utc_ms IS NULL ORDER BY page_index, draw_order")
                                    .c_str()};
        statement.text(1, documentId);
        std::vector<Annotation> result;
        while (statement.row()) {
            try {
                Annotation a = readShared(statement);
                a.state = storedState(statement.string(sharedColumnCount));
                result.push_back(std::move(a));
            } catch (const std::exception&) {
                if (damaged == nullptr) throw;
                damaged->push_back(statement.string(1));
            }
        }
        return result;
    }

    [[nodiscard]] std::vector<Annotation> pdfVersions(std::string_view documentId, std::vector<std::string>& damaged) const {
        Statement statement{db, (std::string{"SELECT "} + sharedColumns +
                                 " FROM annotation_pdf_versions WHERE document_id = ?1 ORDER BY annotation_id")
                                    .c_str()};
        statement.text(1, documentId);
        std::vector<Annotation> result;
        while (statement.row()) {
            try {
                result.push_back(readShared(statement));
                result.back().state = StorageState::embedded;
            } catch (const std::exception&) {
                damaged.push_back(statement.string(1));
            }
        }
        return result;
    }

    void step(std::string_view name) const {
        if (faultHook) faultHook(name);
    }
};

namespace {

// Reads and writes single rows with statements prepared once per transaction.
class Rows final {
public:
    Rows(sqlite3* db, std::string_view documentId)
        : documentId_{documentId},
          find_{db, (std::string{"SELECT "} + sharedColumns +
                     ", storage_state, deleted_utc_ms IS NOT NULL FROM annotations "
                     "WHERE document_id = ?1 AND annotation_id = ?2")
                        .c_str()},
          findVersion_{db, (std::string{"SELECT "} + sharedColumns +
                            " FROM annotation_pdf_versions WHERE document_id = ?1 AND annotation_id = ?2")
                               .c_str()},
          write_{db, (std::string{"INSERT INTO annotations("} + sharedColumns +
                      ", storage_state) VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, ?14, ?15, "
                      "?16, ?17, ?18, ?19, ?20, ?21, ?22, ?23, ?24, ?25, ?26, ?27, ?28, ?29, ?30, ?31, ?32, ?33, ?34, ?35, ?36, ?37) ON CONFLICT(document_id, annotation_id) DO UPDATE SET "
                      "page_index = excluded.page_index, draw_order = excluded.draw_order, kind = excluded.kind, "
                      "color = excluded.color, opacity = excluded.opacity, width = excluded.width, "
                      "geometry = excluded.geometry, contents = excluded.contents, author = excluded.author, "
                      "created = excluded.created, modified = excluded.modified, hidden = excluded.hidden, "
                      "editable = excluded.editable, pdf_ref = excluded.pdf_ref, pdf_index = excluded.pdf_index, "
                      "pdf_name = excluded.pdf_name, font_size = excluded.font_size, pdf_hidden = excluded.pdf_hidden, "
                      "reply_to = excluded.reply_to, pdf_not_drawn = excluded.pdf_not_drawn, "
                      "fill = excluded.fill, dash = excluded.dash, frame = excluded.frame, cloud = excluded.cloud, "
                      "line_ends = excluded.line_ends, text_look = excluded.text_look, locked = excluded.locked, subject = excluded.subject, "
                    "status = excluded.status, status_by = excluded.status_by, status_at = excluded.status_at, "
                    "checked = excluded.checked, checked_by = excluded.checked_by, checked_at = excluded.checked_at, "
                      "storage_state = excluded.storage_state, updated_utc_ms = unixepoch('subsec') * 1000, "
                      "deleted_utc_ms = NULL")
                         .c_str()},
          writeVersion_{db, (std::string{"INSERT INTO annotation_pdf_versions("} + sharedColumns +
                             ") VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, ?14, ?15, ?16, ?17, "
                             "?18, ?19, ?20, ?21, ?22, ?23, ?24, ?25, ?26, ?27, ?28, ?29, ?30, ?31, ?32, ?33, ?34, ?35, ?36)")
                                .c_str()},
          dropVersion_{db, "DELETE FROM annotation_pdf_versions WHERE document_id = ?1 AND annotation_id = ?2"},
          retire_{db, "UPDATE annotations SET deleted_utc_ms = unixepoch('subsec') * 1000 "
                      "WHERE document_id = ?1 AND annotation_id = ?2"},
          erase_{db, "DELETE FROM annotations WHERE document_id = ?1 AND annotation_id = ?2"} {}

    struct Found final {
        Annotation annotation;
        bool deleted{false};
    };

    [[nodiscard]] std::optional<Found> find(std::string_view id) {
        key(find_, id);
        if (!find_.row()) return std::nullopt;
        Found found{readShared(find_), find_.int64(sharedColumnCount + 1) != 0};
        found.annotation.state = storedState(find_.string(sharedColumnCount));
        return found;
    }
    [[nodiscard]] std::optional<Annotation> version(std::string_view id) {
        key(findVersion_, id);
        if (!findVersion_.row()) return std::nullopt;
        return readShared(findVersion_);
    }
    void write(const Annotation& annotation) {
        write_.reset();
        bindShared(write_, documentId_, annotation);
        write_.text(sharedColumnCount + 1, stateName(annotation.state));
        write_.run();
    }
    void writeVersion(const Annotation& annotation) {
        writeVersion_.reset();
        bindShared(writeVersion_, documentId_, annotation);
        writeVersion_.run();
    }
    void dropVersion(std::string_view id) { run(dropVersion_, id); }
    void retire(std::string_view id) { run(retire_, id); }
    void erase(std::string_view id) { run(erase_, id); }

private:
    void key(Statement& statement, std::string_view id) {
        statement.reset();
        statement.text(1, documentId_);
        statement.text(2, id);
    }
    void run(Statement& statement, std::string_view id) {
        key(statement, id);
        statement.run();
    }

    std::string_view documentId_;
    Statement find_;
    Statement findVersion_;
    Statement write_;
    Statement writeVersion_;
    Statement dropVersion_;
    Statement retire_;
    Statement erase_;
};

} // namespace

SqliteAnnotationStore::SqliteAnnotationStore(const std::filesystem::path& databasePath)
    : impl_{std::make_unique<Impl>()} {
    impl_->db = storage::openProfile(databasePath, minimumSchemaVersion);
}

SqliteAnnotationStore::~SqliteAnnotationStore() {
    if (impl_->db != nullptr) sqlite3_close_v2(impl_->db);
}

void SqliteAnnotationStore::setFaultHookForTesting(std::function<void(std::string_view)> hook) {
    std::lock_guard lock{impl_->mutex};
    impl_->faultHook = std::move(hook);
}

StoreSnapshot SqliteAnnotationStore::load(std::string_view documentId) const {
    std::lock_guard lock{impl_->mutex};
    // One read transaction, so the revision and the rows come from the same moment.
    execute(impl_->db, "BEGIN");
    try {
        StoreSnapshot snapshot;
        {
            Statement set{impl_->db, "SELECT revision, source_revision, source_file_id, source_page_count, reader_version "
                                     "FROM annotation_sets WHERE document_id = ?1"};
            set.text(1, documentId);
            if (set.row()) {
                snapshot.stored.revision = set.int64(0);
                snapshot.source = {set.string(1), set.string(2), unsigned32(set.int64(3)), unsigned32(set.int64(4))};
                snapshot.stored.sourceRevision = snapshot.source.revision;
            }
        }
        snapshot.stored.annotations = impl_->live(documentId, &snapshot.damaged);
        snapshot.stored.pdfVersions = impl_->pdfVersions(documentId, snapshot.damagedVersions);
        execute(impl_->db, "COMMIT");
        return snapshot;
    } catch (...) {
        sqlite3_exec(impl_->db, "ROLLBACK", nullptr, nullptr, nullptr);
        throw;
    }
}

std::int64_t SqliteAnnotationStore::apply(std::string_view documentId, std::int64_t expectedRevision,
                                          const AnnotationChange& change) {
    std::lock_guard lock{impl_->mutex};
    Transaction transaction{impl_->db};
    impl_->expectRevision(documentId, expectedRevision);
    if (change.empty()) return expectedRevision;
    impl_->ensureSet(documentId);

    std::int64_t revision = 0;
    {
        Rows rows{impl_->db, documentId};
        std::unordered_set<std::string_view> touched;
        std::set<std::uint32_t> pages;
        const std::unordered_set<std::string_view> restores{change.restores.begin(), change.restores.end()};

        for (const std::string& id : change.removals) {
            if (!touched.insert(id).second) throw StoreRuleViolation{"duplicateChange"};
            const auto stored = rows.find(id);
            // Drawn and removed again before the first write reached the store.
            if (!stored || stored->deleted) continue;
            if (!isAtlasOnly(stored->annotation.state)) throw StoreRuleViolation{"sourceMustBeHidden"};
            rows.retire(id);
        }
        for (const Annotation& next : change.upserts) {
            if (!touched.insert(next.id).second) throw StoreRuleViolation{"duplicateChange"};
            if (std::string problem = validate(next); !problem.empty()) throw StoreRuleViolation{problem};
            if (next.order < 0 || next.order >= AnnotationEditor::maxOrder) throw StoreRuleViolation{"invalidOrder"};
            if (isAtlasOnly(next.state) == isFromPdf(next)) throw StoreRuleViolation{"sourceChanged"};
            pages.insert(next.page);

            const auto stored = rows.find(next.id);
            if (!stored || stored->deleted) {
                if (!isAtlasOnly(next.state)) throw StoreRuleViolation{"unknownAnnotation"};
                if (stored && !restores.contains(next.id)) throw StoreRuleViolation{"retiredId"};
                rows.write(next);
                continue;
            }
            const Annotation& previous = stored->annotation;
            if (previous.state == StorageState::conflict || next.state == StorageState::conflict) {
                throw StoreRuleViolation{"resolveFirst"};
            }
            if (!sameFamily(next.kind, previous.kind) || next.page != previous.page) throw StoreRuleViolation{"kindOrPageChanged"};
            if (next.pdfRef != previous.pdfRef || next.pdfIndex != previous.pdfIndex) {
                throw StoreRuleViolation{"sourceChanged"};
            }
            if (isFromPdf(next)) {
                const auto version =
                    previous.state == StorageState::embedded ? std::optional{previous} : rows.version(next.id);
                if (next.state == StorageState::embedded) {
                    // Only what the PDF really has may be called embedded.
                    if (!version || !matchesPdf(next, *version)) throw StoreRuleViolation{"falseEmbedded"};
                    rows.dropVersion(next.id);
                } else if (previous.state == StorageState::embedded) {
                    rows.writeVersion(previous);
                }
            }
            rows.write(next);
        }

        Statement clash{impl_->db, "SELECT 1 FROM annotations WHERE document_id = ?1 AND page_index = ?2 "
                                   "AND deleted_utc_ms IS NULL GROUP BY draw_order HAVING count(*) > 1 LIMIT 1"};
        for (const std::uint32_t page : pages) {
            clash.reset();
            clash.text(1, documentId);
            clash.integer(2, page);
            if (clash.row()) throw StoreRuleViolation{"duplicateOrder"};
        }
        clash.reset();
        revision = impl_->bumpRevision(documentId);
    }
    impl_->step("apply:beforeCommit");
    transaction.commit();
    return revision;
}

std::int64_t SqliteAnnotationStore::replace(std::string_view documentId, std::int64_t expectedRevision,
                                            const ReplaceCommit& commit) {
    if (commit.source.revision.empty()) throw StoreRuleViolation{"missingSourceRevision"};
    {
        // The editor's own rules decide, so a stored set can always be opened.
        AnnotationEditor check{std::string{documentId}};
        const auto loaded = check.load({commit.annotations, commit.pdfVersions, commit.source.revision, 0});
        if (!loaded.ok) throw StoreRuleViolation{loaded.rejected.front().reason};
    }
    std::unordered_set<std::string_view> versions;
    for (const Annotation& version : commit.pdfVersions) versions.insert(version.id);
    std::unordered_map<std::string_view, const Annotation*> kept;
    for (const Annotation& a : commit.annotations) {
        kept.emplace(a.id, &a);
        const bool changed = a.state == StorageState::localOverride || a.state == StorageState::locallyHidden;
        if (changed && !versions.contains(a.id)) throw StoreRuleViolation{"missingPdfVersion"};
    }

    std::lock_guard lock{impl_->mutex};
    Transaction transaction{impl_->db};
    impl_->expectRevision(documentId, expectedRevision);
    impl_->ensureSet(documentId);
    std::int64_t revision = 0;
    {
        Rows rows{impl_->db, documentId};
        for (const Annotation& a : impl_->live(documentId)) {
            if (kept.contains(a.id)) continue;
            // Only what the PDF had, untouched, or what the reader deleted may go.
            const bool chosen = a.state == StorageState::conflict
                                && std::find(commit.discarded.begin(), commit.discarded.end(), a.id) != commit.discarded.end();
            if (!chosen && a.state != StorageState::embedded && a.state != StorageState::locallyHidden) {
                throw StoreRuleViolation{"wouldLoseWork"};
            }
            rows.erase(a.id);
        }
        Statement clear{impl_->db, "DELETE FROM annotation_pdf_versions WHERE document_id = ?1"};
        clear.text(1, documentId);
        clear.run();
        for (const Annotation& a : commit.annotations) {
            if (const auto stored = rows.find(a.id); stored && stored->deleted) throw StoreRuleViolation{"retiredId"};
            rows.write(a);
        }
        for (const Annotation& version : commit.pdfVersions) {
            if (kept.at(version.id)->state != StorageState::embedded) rows.writeVersion(version);
        }
        Statement source{impl_->db, "UPDATE annotation_sets SET source_revision = ?2, source_file_id = ?3, "
                                    "source_page_count = ?4, reader_version = ?5 WHERE document_id = ?1"};
        source.text(1, documentId);
        source.text(2, commit.source.revision);
        source.text(3, commit.source.fileId);
        source.integer(4, commit.source.pageCount);
        source.integer(5, commit.source.readerVersion);
        source.run();
        revision = impl_->bumpRevision(documentId);
    }
    impl_->step("replace:beforeCommit");
    transaction.commit();
    return revision;
}

void SqliteAnnotationStore::setAside(std::string_view documentId, const std::vector<std::string>& rows,
                                     const std::vector<std::string>& versions, const std::vector<std::string>& samePlace) {
    std::lock_guard lock{impl_->mutex};
    Transaction transaction{impl_->db};
    const auto each = [&](const char* sql, const std::vector<std::string>& ids) {
        Statement statement{impl_->db, sql};
        for (const std::string& id : ids) {
            statement.reset();
            statement.text(1, documentId);
            statement.text(2, id);
            statement.run();
        }
    };
    each("UPDATE annotations SET deleted_utc_ms = unixepoch('subsec') * 1000 WHERE document_id = ?1 AND annotation_id = ?2", rows);
    each("DELETE FROM annotation_pdf_versions WHERE document_id = ?1 AND annotation_id = ?2", versions);
    each("UPDATE annotations SET draw_order = (SELECT max(draw_order) + 1 FROM annotations WHERE document_id = ?1) "
         "WHERE document_id = ?1 AND annotation_id = ?2", samePlace);
    {
        Statement again{impl_->db, "UPDATE annotation_sets SET source_revision = '' WHERE document_id = ?1"};
        again.text(1, documentId);
        again.run();
    }
    static_cast<void>(impl_->bumpRevision(documentId));
    transaction.commit();
}

std::vector<std::string> SqliteAnnotationStore::documentsWithLocalWork() const {
    std::lock_guard lock{impl_->mutex};
    Statement statement{impl_->db, "SELECT DISTINCT document_id FROM annotations WHERE deleted_utc_ms IS NULL "
                                   "AND storage_state <> 'embedded' ORDER BY document_id"};
    std::vector<std::string> result;
    while (statement.row()) result.push_back(statement.string(0));
    return result;
}

} // namespace atlas::annotations
