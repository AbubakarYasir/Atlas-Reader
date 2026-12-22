#include "app/bookmarks/SqliteBookmarkOverlay.h"

#include "app/storage/SqliteProfile.h"
#include "core/bookmarks/OverlayTreeIndex.h"

#include <algorithm>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace atlas::bookmarks {
namespace {

using storage::execute;
using storage::scalar;
using storage::Statement;
using storage::Transaction;

constexpr int minimumSchemaVersion = 6; // migration 6 adds how a title looks

[[nodiscard]] StorageState storedState(const std::string& name) {
    const auto state = parseStateName(name);
    if (!state) throw std::runtime_error("The profile contains an unknown bookmark state.");
    return *state;
}

// The style is kept as a PDF writes it: 1 italic, 2 bold.
[[nodiscard]] TitleLook lookFrom(std::int64_t color, std::int64_t style) {
    return {static_cast<std::uint32_t>(color), (style & 2) != 0, (style & 1) != 0};
}
[[nodiscard]] int styleOf(const TitleLook& look) { return (look.italic ? 1 : 0) | (look.bold ? 2 : 0); }

[[nodiscard]] bool sameContent(const BookmarkNode& a, const BookmarkNode& b) {
    return a.parentId == b.parentId && a.position == b.position && a.title == b.title && a.location == b.location && a.look == b.look &&
           a.description == b.description && a.tags == b.tags && a.state == b.state && a.baseKey == b.baseKey &&
           a.conflict.has_value() == b.conflict.has_value() &&
           (!a.conflict || (a.conflict->reason == b.conflict->reason && a.conflict->previous == b.conflict->previous &&
                            a.conflict->observedSourceRevision == b.conflict->observedSourceRevision));
}

// Hidden nodes and conflicts may move only because their siblings moved.
[[nodiscard]] bool onlyPositionChanged(const BookmarkNode& a, const BookmarkNode& b) {
    BookmarkNode copy = b;
    copy.position = a.position;
    return sameContent(a, copy);
}

[[nodiscard]] bool sameBase(const BaseSnapshot& a, const BaseSnapshot& b) {
    if (a.sourceRevision != b.sourceRevision || a.nodes.size() != b.nodes.size()) return false;
    const auto sorted = [](const BaseSnapshot& base) {
        std::vector<const BaseNode*> nodes;
        nodes.reserve(base.nodes.size());
        for (const auto& node : base.nodes) nodes.push_back(&node);
        std::sort(nodes.begin(), nodes.end(), [](const BaseNode* x, const BaseNode* y) { return x->key < y->key; });
        return nodes;
    };
    const auto left = sorted(a);
    const auto right = sorted(b);
    for (std::size_t i = 0; i < left.size(); ++i) {
        const auto& x = *left[i];
        const auto& y = *right[i];
        if (x.key != y.key || x.parentKey != y.parentKey || x.position != y.position || x.title != y.title ||
            x.location != y.location || x.look != y.look) {
            return false;
        }
    }
    return true;
}

} // namespace

struct SqliteBookmarkOverlay::Impl final {
    sqlite3* db{};
    mutable std::mutex mutex;
    std::function<void(std::string_view)> faultHook;

    // The last checked tree per document, valid only while the stored revision
    // is unchanged. Every write anywhere bumps the revision, so a stale entry is
    // detected inside the write transaction and simply reloaded.
    struct Checked final {
        std::int64_t revision{};
        OverlayTreeIndex tree; // nodes without notes and tags
    };
    std::unordered_map<std::string, Checked> checked;

    void step(std::string_view name) const {
        if (faultHook) faultHook(name);
    }

    [[nodiscard]] std::int64_t revision(std::string_view documentId) const {
        Statement statement{db, "SELECT revision FROM bookmark_overlays WHERE document_id = ?1"};
        statement.text(1, documentId);
        return statement.row() ? statement.int64(0) : 0;
    }

    void ensureOverlayRow(std::string_view documentId) const {
        Statement statement{db, "INSERT INTO bookmark_overlays(document_id, revision) VALUES (?1, 0) "
                                "ON CONFLICT(document_id) DO NOTHING"};
        statement.text(1, documentId);
        statement.run();
    }

    [[nodiscard]] std::int64_t bumpRevision(std::string_view documentId) const {
        Statement update{db, "UPDATE bookmark_overlays SET revision = revision + 1, "
                             "updated_utc_ms = unixepoch('subsec') * 1000 WHERE document_id = ?1"};
        update.text(1, documentId);
        update.run();
        return revision(documentId);
    }

    [[nodiscard]] std::optional<BaseSnapshot> base(std::string_view documentId) const {
        Statement snapshot{db, "SELECT source_revision FROM bookmark_base_snapshots WHERE document_id = ?1"};
        snapshot.text(1, documentId);
        if (!snapshot.row()) return std::nullopt;
        BaseSnapshot result;
        result.sourceRevision = snapshot.string(0);
        Statement nodes{db, "SELECT base_key, parent_base_key, position, title, location, title_color, title_style FROM bookmark_base_nodes "
                            "WHERE document_id = ?1 ORDER BY parent_base_key, position"};
        nodes.text(1, documentId);
        while (nodes.row()) {
            BaseNode node;
            node.key = nodes.string(0);
            node.parentKey = nodes.optionalString(1);
            node.position = static_cast<std::uint32_t>(nodes.int64(2));
            node.title = nodes.string(3);
            node.location = nodes.optionalString(4).value_or(std::string{});
            node.look = lookFrom(nodes.int64(5), nodes.int64(6));
            result.nodes.push_back(std::move(node));
        }
        return result;
    }

    // Live nodes without notes and tags: what a change needs to check the tree,
    // the states and "no false Embedded". Changed nodes arrive complete.
    [[nodiscard]] std::vector<BookmarkNode> structure(std::string_view documentId) const {
        std::vector<BookmarkNode> result;
        Statement nodes{db,
            "SELECT node_id, parent_id, position, title, location, storage_state, base_key, local_revision, "
            "conflict_reason, conflict_previous_state, conflict_source_revision, title_color, title_style "
            "FROM bookmark_nodes WHERE document_id = ?1 AND deleted_utc_ms IS NULL"};
        nodes.text(1, documentId);
        while (nodes.row()) {
            BookmarkNode node;
            node.id = nodes.string(0);
            node.documentId = std::string{documentId};
            node.parentId = nodes.optionalString(1);
            node.position = static_cast<std::uint32_t>(nodes.int64(2));
            node.title = nodes.string(3);
            node.location = nodes.optionalString(4).value_or(std::string{});
            node.look = lookFrom(nodes.int64(11), nodes.int64(12));
            node.state = storedState(nodes.string(5));
            node.baseKey = nodes.optionalString(6);
            node.localRevision = nodes.int64(7);
            if (!nodes.isNull(8)) {
                const auto reason = parseConflictReasonName(nodes.string(8));
                if (!reason) throw std::runtime_error("The profile contains an unknown bookmark conflict.");
                node.conflict = ConflictInfo{*reason, storedState(nodes.string(9)),
                                             nodes.optionalString(10).value_or(std::string{})};
            }
            result.push_back(std::move(node));
        }
        return result;
    }

    // Notes and tags of one node, to compare a changed node with what is stored.
    void fillNotes(BookmarkNode& node) const {
        node.tags.clear();
        Statement description{db, "SELECT description FROM bookmark_nodes WHERE node_id = ?1"};
        description.text(1, node.id);
        if (description.row()) node.description = description.string(0);
        Statement tags{db, "SELECT tag FROM bookmark_node_tags WHERE node_id = ?1 ORDER BY position"};
        tags.text(1, node.id);
        while (tags.row()) node.tags.push_back(tags.string(0));
    }

    [[nodiscard]] std::vector<BookmarkNode> liveNodes(std::string_view documentId) const {
        std::vector<BookmarkNode> result;
        std::unordered_map<std::string, std::size_t> indexById;
        Statement nodes{db,
            "SELECT node_id, parent_id, position, title, location, description, storage_state, base_key, "
            "local_revision, conflict_reason, conflict_previous_state, conflict_source_revision, title_color, title_style "
            "FROM bookmark_nodes WHERE document_id = ?1 AND deleted_utc_ms IS NULL ORDER BY parent_id, position"};
        nodes.text(1, documentId);
        while (nodes.row()) {
            BookmarkNode node;
            node.id = nodes.string(0);
            node.documentId = std::string{documentId};
            node.parentId = nodes.optionalString(1);
            node.position = static_cast<std::uint32_t>(nodes.int64(2));
            node.title = nodes.string(3);
            node.location = nodes.optionalString(4).value_or(std::string{});
            node.look = lookFrom(nodes.int64(12), nodes.int64(13));
            node.description = nodes.string(5);
            node.state = storedState(nodes.string(6));
            node.baseKey = nodes.optionalString(7);
            node.localRevision = nodes.int64(8);
            if (!nodes.isNull(9)) {
                const auto reason = parseConflictReasonName(nodes.string(9));
                if (!reason) throw std::runtime_error("The profile contains an unknown bookmark conflict.");
                node.conflict = ConflictInfo{*reason, storedState(nodes.string(10)),
                                             nodes.optionalString(11).value_or(std::string{})};
            }
            indexById.emplace(node.id, result.size());
            result.push_back(std::move(node));
        }
        Statement tags{db, "SELECT t.node_id, t.tag FROM bookmark_node_tags t JOIN bookmark_nodes n "
                           "ON n.node_id = t.node_id WHERE n.document_id = ?1 AND n.deleted_utc_ms IS NULL "
                           "ORDER BY t.node_id, t.position"};
        tags.text(1, documentId);
        while (tags.row()) {
            const auto found = indexById.find(tags.string(0));
            if (found != indexById.end()) result[found->second].tags.push_back(tags.string(1));
        }
        return result;
    }

};

namespace {

void writeBaseNodes(sqlite3* db, std::string_view documentId, const BaseSnapshot& base) {
    Statement node{db,
        "INSERT INTO bookmark_base_nodes(document_id, base_key, parent_base_key, position, title, location, title_color, title_style) "
        "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8)"};
    for (const auto& source : base.nodes) {
        node.reset();
        node.text(1, documentId);
        node.text(2, source.key);
        node.optionalText(3, source.parentKey);
        node.integer(4, source.position);
        node.text(5, source.title);
        node.textOrNull(6, source.location);
        node.integer(7, source.look.color);
        node.integer(8, styleOf(source.look));
        node.run();
    }
}

// Prepared once per transaction; writes a node and replaces its tags.
class NodeWriter final {
public:
    explicit NodeWriter(sqlite3* db)
        : upsert_{db,
              "INSERT INTO bookmark_nodes(node_id, document_id, parent_id, position, title, location, description, "
              "storage_state, base_key, local_revision, conflict_reason, conflict_previous_state, "
              "conflict_source_revision, title_color, title_style) "
              "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, ?14, ?15) "
              "ON CONFLICT(node_id) DO UPDATE SET parent_id = excluded.parent_id, position = excluded.position, "
              "title = excluded.title, location = excluded.location, description = excluded.description, "
              "storage_state = excluded.storage_state, base_key = excluded.base_key, "
              "local_revision = excluded.local_revision, conflict_reason = excluded.conflict_reason, "
              "conflict_previous_state = excluded.conflict_previous_state, "
              "conflict_source_revision = excluded.conflict_source_revision, "
              "title_color = excluded.title_color, title_style = excluded.title_style, "
              "updated_utc_ms = unixepoch('subsec') * 1000, deleted_utc_ms = NULL"},
          clearTags_{db, "DELETE FROM bookmark_node_tags WHERE node_id = ?1"},
          tag_{db, "INSERT INTO bookmark_node_tags(node_id, position, tag) VALUES (?1, ?2, ?3)"} {}

    void write(const BookmarkNode& node) {
        upsert_.reset();
        upsert_.text(1, node.id);
        upsert_.text(2, node.documentId);
        upsert_.optionalText(3, node.parentId);
        upsert_.integer(4, node.position);
        upsert_.text(5, node.title);
        upsert_.textOrNull(6, node.location);
        upsert_.text(7, node.description);
        upsert_.text(8, stateName(node.state));
        upsert_.optionalText(9, node.baseKey);
        upsert_.integer(10, node.localRevision);
        if (node.conflict) {
            upsert_.text(11, conflictReasonName(node.conflict->reason));
            upsert_.text(12, stateName(node.conflict->previous));
            upsert_.text(13, node.conflict->observedSourceRevision);
        } else {
            upsert_.null(11);
            upsert_.null(12);
            upsert_.null(13);
        }
        upsert_.integer(14, node.look.color);
        upsert_.integer(15, styleOf(node.look));
        upsert_.run();

        clearTags_.reset();
        clearTags_.text(1, node.id);
        clearTags_.run();
        for (std::size_t i = 0; i < node.tags.size(); ++i) {
            tag_.reset();
            tag_.text(1, node.id);
            tag_.integer(2, static_cast<std::int64_t>(i));
            tag_.text(3, node.tags[i]);
            tag_.run();
        }
    }

private:
    Statement upsert_;
    Statement clearTags_;
    Statement tag_;
};

} // namespace

SqliteBookmarkOverlay::SqliteBookmarkOverlay(const std::filesystem::path& databasePath)
    : impl_{std::make_unique<Impl>()} {
    impl_->db = storage::openProfile(databasePath, minimumSchemaVersion);
}

SqliteBookmarkOverlay::~SqliteBookmarkOverlay() {
    if (impl_ && impl_->db != nullptr) sqlite3_close_v2(impl_->db);
}

void SqliteBookmarkOverlay::setFaultHookForTesting(std::function<void(std::string_view)> hook) {
    std::lock_guard lock{impl_->mutex};
    impl_->faultHook = std::move(hook);
}

OverlaySnapshot SqliteBookmarkOverlay::load(std::string_view documentId) const {
    std::lock_guard lock{impl_->mutex};
    // One read transaction so revision, base and nodes come from the same moment.
    execute(impl_->db, "BEGIN");
    try {
        OverlaySnapshot snapshot;
        snapshot.revision = impl_->revision(documentId);
        snapshot.base = impl_->base(documentId);
        snapshot.nodes = impl_->liveNodes(documentId);
        execute(impl_->db, "COMMIT");
        return snapshot;
    } catch (...) {
        sqlite3_exec(impl_->db, "ROLLBACK", nullptr, nullptr, nullptr);
        throw;
    }
}

SqliteBookmarkOverlay::SourceFacts SqliteBookmarkOverlay::sourceFacts(std::string_view documentId) const {
    std::lock_guard lock{impl_->mutex};
    Statement statement{impl_->db, "SELECT file_id, page_count FROM bookmark_base_snapshots WHERE document_id = ?1"};
    statement.text(1, documentId);
    if (!statement.row()) return {};
    return {statement.string(0), static_cast<int>(statement.int64(1))};
}

void SqliteBookmarkOverlay::noteSourceFacts(std::string_view documentId, const SourceFacts& facts) {
    std::lock_guard lock{impl_->mutex};
    Statement statement{impl_->db, "UPDATE bookmark_base_snapshots SET file_id = ?2, page_count = ?3 WHERE document_id = ?1 "
                                   "AND (file_id <> ?2 OR page_count <> ?3)"};
    statement.text(1, documentId);
    statement.text(2, facts.fileId);
    statement.integer(3, facts.pageCount);
    statement.run();
}

BaseAdoption SqliteBookmarkOverlay::adoptBase(std::string_view documentId, const BaseSnapshot& base) {
    if (auto problem = validateBase(base); !problem.empty()) throw OverlayRuleViolation{problem};
    std::lock_guard lock{impl_->mutex};
    Transaction transaction{impl_->db};

    if (const auto stored = impl_->base(documentId)) {
        return sameBase(*stored, base) ? BaseAdoption::unchanged : BaseAdoption::needsReconcile;
    }

    impl_->ensureOverlayRow(documentId);
    {
        Statement snapshot{impl_->db,
            "INSERT INTO bookmark_base_snapshots(document_id, source_revision) VALUES (?1, ?2)"};
        snapshot.text(1, documentId);
        snapshot.text(2, base.sourceRevision);
        snapshot.run();
        writeBaseNodes(impl_->db, documentId, base);
    }

    // Local nodes made before the outline was first read stay, after it.
    auto existing = impl_->liveNodes(documentId);
    const auto embeddedRoots = static_cast<std::uint32_t>(
        std::count_if(base.nodes.begin(), base.nodes.end(), [](const BaseNode& n) { return !n.parentKey; }));
    auto embedded = embeddedNodesFromBase(documentId, base);
    std::vector<BookmarkNode> combined = embedded;
    NodeWriter writer{impl_->db};
    for (auto& node : existing) {
        if (!node.parentId && embeddedRoots > 0) {
            node.position += embeddedRoots;
            ++node.localRevision;
            writer.write(node);
        }
        combined.push_back(node);
    }
    if (auto problem = validateTree(combined); !problem.empty()) throw OverlayRuleViolation{problem};
    if (auto problem = validateAgainstBase(combined, base); !problem.empty()) throw OverlayRuleViolation{problem};
    for (const auto& node : embedded) writer.write(node);
    (void)impl_->bumpRevision(documentId);

    impl_->step("adoptBase:beforeCommit");
    impl_->checked.erase(std::string{documentId});
    transaction.commit();
    return BaseAdoption::adopted;
}

std::int64_t SqliteBookmarkOverlay::apply(std::string_view documentId, std::int64_t expectedRevision,
                                          const OverlayChangeSet& change) {
    std::lock_guard lock{impl_->mutex};
    Transaction transaction{impl_->db};

    const auto current = impl_->revision(documentId);
    if (current != expectedRevision) {
        throw OverlayRevisionConflict{"The bookmark overlay changed since it was loaded."};
    }
    if (change.upserts.empty() && change.removals.empty() && change.restores.empty()) return current;
    impl_->ensureOverlayRow(documentId);

    const std::string key{documentId};
    auto cached = impl_->checked.find(key);
    if (cached == impl_->checked.end() || cached->second.revision != current) {
        Impl::Checked fresh{current, OverlayTreeIndex{key, impl_->structure(documentId), impl_->base(documentId)}};
        cached = impl_->checked.insert_or_assign(key, std::move(fresh)).first;
    }
    OverlayTreeIndex& tree = cached->second.tree;

    std::unordered_set<std::string_view> touched;
    for (const auto& id : change.removals) {
        if (!touched.insert(id).second) throw OverlayRuleViolation{"duplicateChange"};
        const auto* found = tree.find(id);
        if (found == nullptr) throw OverlayRuleViolation{"unknownNode"};
        // A node that is in the PDF is hidden in Atlas, never silently dropped.
        if (found->baseKey) throw OverlayRuleViolation{"sourceNodeMustBeHidden"};
    }

    std::vector<BookmarkNode> prepared;
    prepared.reserve(change.upserts.size());
    std::unordered_set<std::string_view> restoring;
    for (const auto& id : change.restores) {
        if (!restoring.insert(id).second) throw OverlayRuleViolation{"duplicateChange"};
    }
    Statement owner{impl_->db,
        "SELECT document_id, deleted_utc_ms IS NOT NULL, local_revision FROM bookmark_nodes WHERE node_id = ?1"};
    for (const auto& requested : change.upserts) {
        if (!touched.insert(requested.id).second) throw OverlayRuleViolation{"duplicateChange"};
        if (requested.documentId != documentId) throw OverlayRuleViolation{"wrongDocument"};
        if (auto problem = validateNode(requested); !problem.empty()) throw OverlayRuleViolation{problem};

        BookmarkNode next = requested;
        if (const auto* stored = tree.find(requested.id); stored != nullptr) {
            BookmarkNode previous = *stored;
            impl_->fillNotes(previous);
            if (!isOrdinaryStateChange(previous.state, next.state)) throw OverlayRuleViolation{"illegalTransition"};
            const bool keepLocalFromConflict =
                previous.state == StorageState::conflict && next.state == StorageState::localOnly && !next.baseKey;
            if (next.baseKey != previous.baseKey && !keepLocalFromConflict) {
                throw OverlayRuleViolation{"baseKeyChanged"};
            }
            const bool frozen = previous.state == StorageState::locallyHidden ||
                                previous.state == StorageState::conflict;
            if (frozen && next.state == previous.state && !onlyPositionChanged(previous, next)) {
                throw OverlayRuleViolation{"editWhileHiddenOrConflict"};
            }
            next.localRevision = previous.localRevision + (sameContent(previous, next) ? 0 : 1);
        } else {
            owner.reset();
            owner.text(1, requested.id);
            std::int64_t revisionBase = 0;
            if (owner.row()) {
                // A retired ID comes back only as an explicit restore of the same
                // document's removed local node (undo of a removal).
                const bool restorable = restoring.erase(requested.id) == 1 && owner.string(0) == documentId &&
                                        owner.int64(1) != 0;
                if (!restorable) throw OverlayRuleViolation{"idInUse"};
                revisionBase = owner.int64(2);
            } else if (restoring.contains(requested.id)) {
                throw OverlayRuleViolation{"restoreWithoutTombstone"};
            }
            if (next.state != StorageState::localOnly && next.state != StorageState::pendingEmbed) {
                throw OverlayRuleViolation{"newNodeState"};
            }
            next.localRevision = revisionBase + 1;
        }
        prepared.push_back(std::move(next));
    }
    if (!restoring.empty()) throw OverlayRuleViolation{"restoreWithoutRecord"};

    // Only what the change touches is checked; on refusal the tree is unchanged.
    std::vector<BookmarkNode> structural = prepared;
    for (auto& node : structural) {
        node.description.clear();
        node.tags.clear();
    }
    if (auto problem = tree.apply(structural, change.removals); !problem.empty()) {
        throw OverlayRuleViolation{problem};
    }
    try {
#ifndef NDEBUG
        // Debug builds prove the incremental verdict against the full rules.
        const auto all = tree.nodes();
        if (!validateStructure(all).empty() || !validateAgainstBase(all, tree.base()).empty()) {
            throw std::logic_error("Incremental overlay validation accepted a change the full rules refuse.");
        }
#endif
        {
            Statement retire{impl_->db, "UPDATE bookmark_nodes SET deleted_utc_ms = unixepoch('subsec') * 1000, "
                                        "updated_utc_ms = unixepoch('subsec') * 1000 WHERE node_id = ?1"};
            for (const auto& id : change.removals) {
                retire.reset();
                retire.text(1, id);
                retire.run();
            }
        }
        {
            NodeWriter writer{impl_->db};
            for (const auto& node : prepared) writer.write(node);
        }
        const auto next = impl_->bumpRevision(documentId);
        impl_->step("apply:beforeCommit");
        transaction.commit();
        cached->second.revision = next;
        return next;
    } catch (...) {
        impl_->checked.erase(key); // the tree may be ahead of the database
        throw;
    }
}

namespace {
// Replaces a document's base snapshot and writes its nodes (safe save and
// reconcile). Runs inside the caller's transaction.
template <typename Impl>
void replaceBaseAndNodes(Impl& impl, std::string_view documentId, const BaseSnapshot& base,
                         const std::vector<BookmarkNode>& prepared, const std::vector<std::string>& removed) {
    // The new base replaces the old one.
    {
        Statement clear{impl.db, "DELETE FROM bookmark_base_nodes WHERE document_id = ?1"};
        clear.text(1, documentId);
        clear.run();
        Statement snapshot{impl.db,
            "INSERT INTO bookmark_base_snapshots(document_id, source_revision) VALUES (?1, ?2) "
            "ON CONFLICT(document_id) DO UPDATE SET source_revision = excluded.source_revision, "
            "captured_utc_ms = unixepoch('subsec') * 1000"};
        snapshot.text(1, documentId);
        snapshot.text(2, base.sourceRevision);
        snapshot.run();
        writeBaseNodes(impl.db, documentId, base);
    }
    {
        // Base keys are renumbered; move the old ones aside first so the
        // unique (document, base key) index never sees two live owners.
        Statement aside{impl.db, "UPDATE bookmark_nodes SET base_key = '~' || base_key WHERE document_id = ?1 "
                                   "AND base_key IS NOT NULL AND deleted_utc_ms IS NULL"};
        aside.text(1, documentId);
        aside.run();
        Statement retire{impl.db, "UPDATE bookmark_nodes SET deleted_utc_ms = unixepoch('subsec') * 1000, "
                                    "updated_utc_ms = unixepoch('subsec') * 1000 WHERE node_id = ?1"};
        for (const auto& id : removed) {
            retire.reset();
            retire.text(1, id);
            retire.run();
        }
        NodeWriter writer{impl.db};
        for (const auto& node : prepared) writer.write(node);
    }
}
} // namespace

std::int64_t SqliteBookmarkOverlay::commitSave(std::string_view documentId, std::int64_t expectedRevision,
                                               const SaveCommit& commit) {
    const auto& proof = commit.proof;
    if (!proof.written || !proof.validated || !proof.reopened || !proof.reindexed || proof.sourceRevisionAfterWrite.empty())
        throw OverlayRuleViolation{"proofIncomplete"};
    if (commit.base.sourceRevision != proof.sourceRevisionAfterWrite) throw OverlayRuleViolation{"proofMismatch"};
    if (auto problem = validateBase(commit.base); !problem.empty()) throw OverlayRuleViolation{problem};
    for (const auto& node : commit.nodes) {
        if (node.documentId != documentId) throw OverlayRuleViolation{"wrongDocument"};
        if (auto problem = validateNode(node); !problem.empty()) throw OverlayRuleViolation{problem};
    }
    if (auto problem = validateTree(commit.nodes); !problem.empty()) throw OverlayRuleViolation{problem};
    if (auto problem = validateAgainstBase(commit.nodes, commit.base); !problem.empty())
        throw OverlayRuleViolation{problem};

    std::lock_guard lock{impl_->mutex};
    Transaction transaction{impl_->db};
    if (impl_->revision(documentId) != expectedRevision) {
        throw OverlayRevisionConflict{"The bookmark overlay changed since it was loaded."};
    }
    impl_->ensureOverlayRow(documentId);

    // Every live node is either kept (in `nodes`) or removed from the PDF.
    std::unordered_map<std::string, BookmarkNode> previous;
    for (auto& node : impl_->liveNodes(documentId)) previous.emplace(node.id, std::move(node));
    std::unordered_set<std::string> accounted;
    std::vector<BookmarkNode> prepared;
    prepared.reserve(commit.nodes.size());
    for (const auto& node : commit.nodes) {
        const auto found = previous.find(node.id);
        if (found == previous.end() || !accounted.insert(node.id).second) throw OverlayRuleViolation{"unknownNode"};
        const BookmarkNode& before = found->second;
        const bool stays = before.state == node.state &&
                           (node.state == StorageState::embedded || node.state == StorageState::locallyHidden);
        const bool embeds = node.state == StorageState::embedded &&
                            transition(before.state, StorageEvent::embedVerified, &proof).allowed;
        if (!stays && !embeds) throw OverlayRuleViolation{"illegalTransition"};
        BookmarkNode next = node;
        next.localRevision = before.localRevision + (sameContent(before, node) ? 0 : 1);
        prepared.push_back(std::move(next));
    }
    for (const auto& id : commit.removed) {
        const auto found = previous.find(id);
        if (found == previous.end() || !accounted.insert(id).second || !found->second.baseKey ||
            found->second.state != StorageState::locallyHidden)
            throw OverlayRuleViolation{"unknownNode"};
    }
    if (accounted.size() != previous.size()) throw OverlayRuleViolation{"nodeNotAccounted"};

    replaceBaseAndNodes(*impl_, documentId, commit.base, prepared, commit.removed);
    const auto next = impl_->bumpRevision(documentId);
    impl_->step("commitSave:beforeCommit");
    impl_->checked.erase(std::string{documentId});
    transaction.commit();
    return next;
}

std::int64_t SqliteBookmarkOverlay::commitReconcile(std::string_view documentId, std::int64_t expectedRevision,
                                                    const ReconcileCommit& commit) {
    if (auto problem = validateBase(commit.base); !problem.empty()) throw OverlayRuleViolation{problem};
    for (const auto& node : commit.nodes) {
        if (node.documentId != documentId) throw OverlayRuleViolation{"wrongDocument"};
        if (auto problem = validateNode(node); !problem.empty()) throw OverlayRuleViolation{problem};
    }
    if (auto problem = validateTree(commit.nodes); !problem.empty()) throw OverlayRuleViolation{problem};
    if (auto problem = validateAgainstBase(commit.nodes, commit.base); !problem.empty())
        throw OverlayRuleViolation{problem};

    std::lock_guard lock{impl_->mutex};
    Transaction transaction{impl_->db};
    if (impl_->revision(documentId) != expectedRevision) {
        throw OverlayRevisionConflict{"The bookmark overlay changed since it was loaded."};
    }
    impl_->ensureOverlayRow(documentId);
    std::unordered_map<std::string, BookmarkNode> previous;
    for (auto& node : impl_->liveNodes(documentId)) previous.emplace(node.id, std::move(node));
    std::unordered_set<std::string> accounted;
    std::vector<BookmarkNode> prepared;
    prepared.reserve(commit.nodes.size());
    Statement owner{impl_->db, "SELECT 1 FROM bookmark_nodes WHERE node_id = ?1"};
    for (const auto& node : commit.nodes) {
        if (!accounted.insert(node.id).second) throw OverlayRuleViolation{"duplicateChange"};
        BookmarkNode next = node;
        const auto found = previous.find(node.id);
        if (found == previous.end()) {
            // New only as an Embedded mirror of the PDF (checked against the base above).
            owner.reset();
            owner.text(1, node.id);
            if (owner.row()) throw OverlayRuleViolation{"idInUse"};
            if (node.state != StorageState::embedded) throw OverlayRuleViolation{"newNodeState"};
            next.localRevision = 1;
        } else {
            const BookmarkNode& before = found->second;
            const bool same = before.state == node.state;
            const bool conflicted = node.state == StorageState::conflict &&
                                    transition(before.state, StorageEvent::detectConflict).allowed;
            if (!same && !conflicted) throw OverlayRuleViolation{"illegalTransition"};
            next.localRevision = before.localRevision + (sameContent(before, node) ? 0 : 1);
        }
        prepared.push_back(std::move(next));
    }
    for (const auto& id : commit.removed) {
        const auto found = previous.find(id);
        if (found == previous.end() || !accounted.insert(id).second || !found->second.baseKey ||
            (found->second.state != StorageState::embedded && found->second.state != StorageState::locallyHidden))
            throw OverlayRuleViolation{"unknownNode"};
    }
    for (const auto& [id, _] : previous) {
        if (!accounted.contains(id)) throw OverlayRuleViolation{"nodeNotAccounted"};
    }
    replaceBaseAndNodes(*impl_, documentId, commit.base, prepared, commit.removed);
    const auto next = impl_->bumpRevision(documentId);
    impl_->step("commitReconcile:beforeCommit");
    impl_->checked.erase(std::string{documentId});
    transaction.commit();
    return next;
}

std::vector<std::string> SqliteBookmarkOverlay::documentsWithLocalWork() const {
    std::lock_guard lock{impl_->mutex};
    Statement statement{impl_->db, "SELECT DISTINCT document_id FROM bookmark_nodes WHERE deleted_utc_ms IS NULL "
                                   "AND storage_state <> 'embedded' ORDER BY document_id"};
    std::vector<std::string> result;
    while (statement.row()) result.push_back(statement.string(0));
    return result;
}

} // namespace atlas::bookmarks
