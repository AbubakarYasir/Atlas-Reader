#include "core/bookmarks/BookmarkEditor.h"

#include "core/EditStamp.h"

#include "core/bookmarks/LocationEnvelope.h"

#include <algorithm>
#include <iterator>
#include <unordered_set>

namespace atlas::bookmarks {
namespace {

using S = StorageState;

[[nodiscard]] bool sameNode(const BookmarkNode& a, const BookmarkNode& b) {
    const auto sameConflict = [](const std::optional<ConflictInfo>& x, const std::optional<ConflictInfo>& y) {
        if (x.has_value() != y.has_value()) return false;
        return !x || (x->reason == y->reason && x->previous == y->previous &&
                      x->observedSourceRevision == y->observedSourceRevision);
    };
    return a.id == b.id && a.documentId == b.documentId && a.parentId == b.parentId && a.position == b.position &&
           a.title == b.title && a.location == b.location && a.look == b.look && a.description == b.description && a.tags == b.tags &&
           a.state == b.state && a.baseKey == b.baseKey && sameConflict(a.conflict, b.conflict);
}

[[nodiscard]] bool sameOptional(const std::optional<BookmarkNode>& a, const std::optional<BookmarkNode>& b) {
    if (a.has_value() != b.has_value()) return false;
    return !a || sameNode(*a, *b);
}

[[nodiscard]] bool frozen(const BookmarkNode& node) {
    return node.state == S::locallyHidden || node.state == S::conflict;
}

[[nodiscard]] std::string frozenReason(const BookmarkNode& node) {
    return node.state == S::conflict ? "resolveFirst" : "unhideFirst";
}

} // namespace

std::string_view editKindName(EditKind kind) {
    switch (kind) {
    case EditKind::create: return "create";
    case EditKind::rename: return "rename";
    case EditKind::setLocation: return "setLocation";
    case EditKind::setNotes: return "setNotes";
    case EditKind::move: return "move";
    case EditKind::remove: return "remove";
    case EditKind::hide: return "hide";
    case EditKind::unhide: return "unhide";
    case EditKind::requestEmbed: return "requestEmbed";
    case EditKind::cancelEmbed: return "cancelEmbed";
    case EditKind::autoCreate: return "autoCreate";
    case EditKind::resolve: return "resolve";
    case EditKind::setLook: return "setLook";
    case EditKind::properties: return "properties";
    case EditKind::revert: return "revert";
    }
    return "unknown";
}

BookmarkEditor::BookmarkEditor(std::string documentId, std::vector<BookmarkNode> nodes,
                               std::optional<BaseSnapshot> base, std::int64_t revision)
    : documentId_(std::move(documentId)) {
    reset(std::move(nodes), std::move(base), revision);
}

void BookmarkEditor::reset(std::vector<BookmarkNode> nodes, std::optional<BaseSnapshot> base, std::int64_t revision) {
    revision_ = revision;
    base_ = std::move(base);
    baseByKey_.clear();
    if (base_) {
        baseByKey_.reserve(base_->nodes.size());
        for (const auto& node : base_->nodes) baseByKey_.emplace(node.key, &node);
    }
    nodes_.clear();
    nodes_.reserve(nodes.size());
    for (auto& node : nodes) {
        auto id = node.id;
        nodes_.emplace(std::move(id), std::move(node));
    }
    undo_.clear();
    redo_.clear();
    pending_.reset();
    rebuildIndex();
}

std::string BookmarkEditor::groupKey(const std::optional<std::string>& parent) {
    return parent.value_or(std::string{});
}

void BookmarkEditor::rebuildIndex() {
    children_.clear();
    children_[std::string{}];
    for (const auto& [id, node] : nodes_) children_[groupKey(node.parentId)].push_back(id);
    for (auto& [group, ids] : children_) {
        std::sort(ids.begin(), ids.end(), [this](const std::string& a, const std::string& b) {
            return nodes_.at(a).position < nodes_.at(b).position;
        });
    }
}

const BookmarkNode* BookmarkEditor::find(std::string_view id) const {
    const auto found = nodes_.find(std::string{id});
    return found == nodes_.end() ? nullptr : &found->second;
}

const std::vector<std::string>& BookmarkEditor::children(const std::optional<std::string>& parent) const {
    static const std::vector<std::string> none;
    const auto found = children_.find(groupKey(parent));
    return found == children_.end() ? none : found->second;
}

std::vector<const BookmarkNode*> BookmarkEditor::inOrder() const {
    std::vector<const BookmarkNode*> out;
    out.reserve(nodes_.size());
    std::vector<std::pair<const std::vector<std::string>*, std::size_t>> stack{{&children(std::nullopt), 0}};
    while (!stack.empty()) {
        auto& [list, next] = stack.back();
        if (next >= list->size()) {
            stack.pop_back();
            continue;
        }
        const auto& id = (*list)[next++];
        const auto& node = nodes_.at(id);
        out.push_back(&node);
        const auto found = children_.find(id);
        if (found != children_.end() && !found->second.empty()) stack.emplace_back(&found->second, 0);
    }
    return out;
}

std::vector<std::string> BookmarkEditor::breadcrumb(std::string_view id) const {
    std::vector<std::string> titles;
    const BookmarkNode* node = find(id);
    while (node != nullptr && titles.size() <= OverlayLimits::maxDepth) {
        titles.push_back(node->title);
        node = node->parentId ? find(*node->parentId) : nullptr;
    }
    std::reverse(titles.begin(), titles.end());
    return titles;
}

bool BookmarkEditor::matchesBase(const BookmarkNode& node) const {
    if (!node.baseKey) return false;
    const auto found = baseByKey_.find(*node.baseKey);
    if (found == baseByKey_.end()) return false;
    const BaseNode& source = *found->second;
    if (node.title != source.title || node.look != source.look || node.location != source.location) return false;
    std::optional<std::string> parentBaseKey;
    if (node.parentId) {
        const auto* parent = find(*node.parentId);
        if (parent == nullptr) return false;
        parentBaseKey = parent->baseKey;
    }
    if (parentBaseKey != source.parentKey) return false;
    // Relative order among the Embedded siblings must match the PDF.
    const auto& siblings = children(node.parentId);
    std::optional<std::uint32_t> before;
    std::optional<std::uint32_t> after;
    bool passed = false;
    for (const auto& id : siblings) {
        if (id == node.id) {
            passed = true;
            continue;
        }
        const auto& sibling = nodes_.at(id);
        if (sibling.state != S::embedded || !sibling.baseKey) continue;
        const auto base = baseByKey_.find(*sibling.baseKey);
        if (base == baseByKey_.end()) continue;
        if (!passed) before = base->second->position;
        else if (!after) after = base->second->position;
    }
    return (!before || *before < source.position) && (!after || source.position < *after);
}

const BaseNode* BookmarkEditor::source(const BookmarkNode& node) const {
    if (!node.baseKey) return nullptr;
    const auto found = baseByKey_.find(*node.baseKey);
    return found == baseByKey_.end() ? nullptr : found->second;
}

std::vector<std::string> BookmarkEditor::outermost(const std::vector<std::string>& ids) const {
    const std::unordered_set<std::string> chosen{ids.begin(), ids.end()};
    std::unordered_set<std::string> covered; // chosen, or inside a chosen one
    std::vector<std::string> out;
    for (const auto* node : inOrder()) {
        const bool inside = node->parentId && covered.contains(*node->parentId);
        if (!inside && !chosen.contains(node->id)) continue;
        covered.insert(node->id);
        if (!inside) out.push_back(node->id);
    }
    return out;
}

std::size_t BookmarkEditor::heightOf(const std::string& id) const {
    std::size_t height = 0;
    std::vector<std::pair<std::string, std::size_t>> stack{{id, 1}};
    while (!stack.empty()) {
        auto [current, depth] = stack.back();
        stack.pop_back();
        height = std::max(height, depth);
        const auto kids = children_.find(current);
        if (kids == children_.end()) continue;
        for (const auto& child : kids->second) stack.emplace_back(child, depth + 1);
    }
    return height;
}

std::optional<std::vector<std::string>> BookmarkEditor::ownSubtree(const std::string& id) const {
    std::vector<std::string> subtree{id};
    for (std::size_t i = 0; i < subtree.size(); ++i) {
        const auto kids = children_.find(subtree[i]);
        if (kids == children_.end()) continue;
        for (const auto& child : kids->second) {
            if (isSource(nodes_.at(child))) return std::nullopt;
            subtree.push_back(child);
        }
    }
    return subtree;
}

void BookmarkEditor::settleSourceState(BookmarkNode& node) const {
    if (node.state != S::embedded && node.state != S::localOverride) return;
    node.state = matchesBase(node) ? S::embedded : S::localOverride;
}

bool BookmarkEditor::isAncestorOrSelf(std::string_view ancestor, std::string_view id) const {
    const BookmarkNode* node = find(id);
    std::size_t steps = 0;
    while (node != nullptr && steps++ <= OverlayLimits::maxDepth + 1) {
        if (node->id == ancestor) return true;
        node = node->parentId ? find(*node->parentId) : nullptr;
    }
    return false;
}

void BookmarkEditor::remember(std::unordered_map<std::string, std::optional<BookmarkNode>>& touched,
                              const std::string& id) const {
    if (touched.contains(id)) return;
    const auto found = nodes_.find(id);
    touched.emplace(id, found == nodes_.end() ? std::nullopt : std::optional<BookmarkNode>{found->second});
}

void BookmarkEditor::renumber(const std::string& group,
                              std::unordered_map<std::string, std::optional<BookmarkNode>>& touched) {
    const auto found = children_.find(group);
    if (found == children_.end()) return;
    for (std::size_t i = 0; i < found->second.size(); ++i) {
        auto& node = nodes_.at(found->second[i]);
        if (node.position != i) {
            remember(touched, node.id);
            node.position = static_cast<std::uint32_t>(i);
        }
    }
}

EditResult BookmarkEditor::refuse(std::string reason) const {
    EditResult result;
    result.reason = std::move(reason);
    return result;
}

EditResult BookmarkEditor::finish(EditKind kind, std::unordered_map<std::string, std::optional<BookmarkNode>>& before,
                                  std::string nodeId) {
    Entry entry;
    entry.kind = kind;
    entry.stamp = nextEditStamp();
    EditResult result;
    result.ok = true;
    result.nodeId = std::move(nodeId);
    for (auto& [id, previous] : before) {
        const auto current = nodes_.find(id);
        std::optional<BookmarkNode> after;
        if (current != nodes_.end()) after = current->second;
        if (sameOptional(previous, after)) continue;
        if (after) result.change.upserts.push_back(*after);
        else result.change.removals.push_back(id);
        entry.nodes.emplace_back(id, Snapshot{std::move(previous), std::move(after)});
    }
    // Stable order makes the change and the history deterministic.
    std::sort(result.change.upserts.begin(), result.change.upserts.end(),
              [](const BookmarkNode& a, const BookmarkNode& b) { return a.id < b.id; });
    std::sort(result.change.removals.begin(), result.change.removals.end());
    if (!entry.nodes.empty()) {
        pending_ = std::move(entry);
        pendingSource_ = PendingSource::command;
    }
    return result;
}

EditResult BookmarkEditor::create(const std::optional<std::string>& parent, std::size_t index, std::string title,
                                  std::string location, bool requestEmbed, TitleLook look) {
    if (pending_) return refuse("busy");
    if (parent) {
        const auto* owner = find(*parent);
        if (owner == nullptr) return refuse("unknownNode");
        if (frozen(*owner)) return refuse(frozenReason(*owner));
        if (breadcrumb(*parent).size() >= OverlayLimits::maxDepth) return refuse("tooDeep");
    }
    if (nodes_.size() >= OverlayLimits::maxNodesPerDocument) return refuse("tooManyNodes");

    BookmarkNode node;
    node.id = newBookmarkId();
    while (nodes_.contains(node.id)) node.id = newBookmarkId();
    node.documentId = documentId_;
    node.parentId = parent;
    node.title = std::move(title);
    node.location = std::move(location);
    node.look = look;
    node.state = requestEmbed ? S::pendingEmbed : S::localOnly;
    if (auto problem = validateNode(node); !problem.empty()) return refuse(problem);

    std::unordered_map<std::string, std::optional<BookmarkNode>> touched;
    remember(touched, node.id); // absent before
    const auto group = groupKey(parent);
    auto& list = children_[group];
    const auto at = std::min(index, list.size());
    const auto id = node.id;
    nodes_.emplace(id, std::move(node));
    list.insert(list.begin() + static_cast<std::ptrdiff_t>(at), id);
    nodes_.at(id).position = static_cast<std::uint32_t>(at);
    renumber(group, touched);
    return finish(EditKind::create, touched, id);
}

EditResult BookmarkEditor::rename(std::string_view id, std::string title) {
    if (pending_) return refuse("busy");
    const auto found = nodes_.find(std::string{id});
    if (found == nodes_.end()) return refuse("unknownNode");
    if (frozen(found->second)) return refuse(frozenReason(found->second));
    BookmarkNode next = found->second;
    next.title = std::move(title);
    if (auto problem = validateNode(next); !problem.empty()) return refuse(problem);
    std::unordered_map<std::string, std::optional<BookmarkNode>> touched;
    remember(touched, found->first);
    found->second = std::move(next);
    settleSourceState(found->second);
    return finish(EditKind::rename, touched, found->first);
}

EditResult BookmarkEditor::setLocation(std::string_view id, std::string location) {
    if (pending_) return refuse("busy");
    const auto found = nodes_.find(std::string{id});
    if (found == nodes_.end()) return refuse("unknownNode");
    if (frozen(found->second)) return refuse(frozenReason(found->second));
    BookmarkNode next = found->second;
    next.location = std::move(location);
    if (auto problem = validateNode(next); !problem.empty()) return refuse(problem);
    std::unordered_map<std::string, std::optional<BookmarkNode>> touched;
    remember(touched, found->first);
    found->second = std::move(next);
    settleSourceState(found->second);
    return finish(EditKind::setLocation, touched, found->first);
}

EditResult BookmarkEditor::setNotes(std::string_view id, std::string description, std::vector<std::string> tags) {
    if (pending_) return refuse("busy");
    const auto found = nodes_.find(std::string{id});
    if (found == nodes_.end()) return refuse("unknownNode");
    if (frozen(found->second)) return refuse(frozenReason(found->second));
    BookmarkNode next = found->second;
    next.description = std::move(description);
    next.tags = std::move(tags);
    if (auto problem = validateNode(next); !problem.empty()) return refuse(problem);
    std::unordered_map<std::string, std::optional<BookmarkNode>> touched;
    remember(touched, found->first);
    found->second = std::move(next); // notes are Atlas's own: the state does not change
    return finish(EditKind::setNotes, touched, found->first);
}

EditResult BookmarkEditor::move(std::string_view id, const std::optional<std::string>& parent, std::size_t index) {
    if (pending_) return refuse("busy");
    const auto found = nodes_.find(std::string{id});
    if (found == nodes_.end()) return refuse("unknownNode");
    if (frozen(found->second)) return refuse(frozenReason(found->second));
    if (parent) {
        const auto* owner = find(*parent);
        if (owner == nullptr) return refuse("unknownNode");
        if (frozen(*owner)) return refuse(frozenReason(*owner));
        if (isAncestorOrSelf(found->first, *parent)) return refuse("cycle");
        if (breadcrumb(*parent).size() + heightOf(found->first) > OverlayLimits::maxDepth) return refuse("tooDeep");
    }

    std::unordered_map<std::string, std::optional<BookmarkNode>> touched;
    const std::string nodeId = found->first;
    remember(touched, nodeId);
    const auto from = groupKey(found->second.parentId);
    const auto to = groupKey(parent);
    auto& source = children_[from];
    source.erase(std::find(source.begin(), source.end(), nodeId));
    auto& target = children_[to];
    const auto at = std::min(index, target.size());
    target.insert(target.begin() + static_cast<std::ptrdiff_t>(at), nodeId);
    found->second.parentId = parent;
    renumber(from, touched);
    if (to != from) renumber(to, touched);
    settleSourceState(nodes_.at(nodeId));
    return finish(EditKind::move, touched, nodeId);
}

EditResult BookmarkEditor::moveMany(const std::vector<std::string>& ids, std::string_view target, Placement placement) {
    if (pending_) return refuse("busy");
    const auto* goal = find(target);
    const auto roots = outermost(ids);
    if (goal == nullptr || roots.empty()) return refuse("unknownNode");
    const auto parent = placement == Placement::under ? std::optional{goal->id} : goal->parentId;
    if (parent) {
        if (const auto* owner = find(*parent); frozen(*owner)) return refuse(frozenReason(*owner));
    }
    const std::size_t above = parent ? breadcrumb(*parent).size() : 0;
    for (const auto& id : roots) {
        if (const auto& node = nodes_.at(id); frozen(node)) return refuse(frozenReason(node));
        if (parent && isAncestorOrSelf(id, *parent)) return refuse("cycle");
        if (above + heightOf(id) > OverlayLimits::maxDepth) return refuse("tooDeep");
    }
    const std::unordered_set<std::string> moving{roots.begin(), roots.end()};
    const auto to = groupKey(parent);
    // After the goal, or after the nearest one before it that stays when the goal moves too.
    std::string anchor;
    if (placement == Placement::after) {
        for (const auto& id : children_.at(to)) {
            if (!moving.contains(id)) anchor = id;
            if (id == goal->id) break;
        }
    }

    std::unordered_map<std::string, std::optional<BookmarkNode>> touched;
    std::unordered_set<std::string> groups{to};
    for (const auto& id : roots) {
        remember(touched, id);
        groups.insert(groupKey(nodes_.at(id).parentId));
    }
    for (const auto& group : groups) std::erase_if(children_[group], [&](const std::string& id) { return moving.contains(id); });
    auto& list = children_[to];
    auto at = placement == Placement::under ? list.end() : list.begin();
    if (!anchor.empty()) at = std::next(std::find(list.begin(), list.end(), anchor));
    list.insert(at, roots.begin(), roots.end());
    for (const auto& id : roots) {
        auto& node = nodes_.at(id);
        node.parentId = parent;
        if (node.state == S::embedded) node.state = S::localOverride; // settled below, one after the other
    }
    for (const auto& group : groups) renumber(group, touched);
    for (const auto& id : roots) settleSourceState(nodes_.at(id));
    return finish(EditKind::move, touched, roots.front());
}

EditResult BookmarkEditor::removeMany(const std::vector<std::string>& ids) {
    if (pending_) return refuse("busy");
    const auto roots = outermost(ids);
    if (roots.empty()) return refuse("unknownNode");
    std::vector<std::string> hide;
    std::vector<std::vector<std::string>> drop;
    for (const auto& id : roots) {
        const auto& node = nodes_.at(id);
        if (node.state == S::conflict) return refuse("resolveFirst");
        if (isSource(node)) {
            if (node.state != S::locallyHidden) hide.push_back(id);
            continue;
        }
        auto subtree = ownSubtree(id);
        if (!subtree) return refuse("containsSourceNodes");
        drop.push_back(std::move(*subtree));
    }
    if (hide.empty() && drop.empty()) return refuse("unchanged");
    std::unordered_map<std::string, std::optional<BookmarkNode>> touched;
    for (const auto& id : hide) {
        remember(touched, id);
        nodes_.at(id).state = S::locallyHidden;
    }
    std::unordered_set<std::string> groups;
    std::unordered_set<std::string> gone;
    for (const auto& subtree : drop) {
        groups.insert(groupKey(nodes_.at(subtree.front()).parentId));
        for (const auto& id : subtree) {
            remember(touched, id);
            gone.insert(id);
        }
    }
    for (const auto& id : gone) {
        children_.erase(id);
        nodes_.erase(id);
    }
    for (const auto& group : groups) {
        std::erase_if(children_[group], [&](const std::string& id) { return gone.contains(id); });
        renumber(group, touched);
    }
    return finish(EditKind::remove, touched, roots.front());
}

EditResult BookmarkEditor::setLook(const std::vector<std::string>& ids, const LookChange& look) {
    if (pending_) return refuse("busy");
    if (ids.empty()) return refuse("unknownNode");
    if (look.color && *look.color > 0xFFFFFF) return refuse("badColor");
    for (const auto& id : ids) {
        const auto* node = find(id);
        if (node == nullptr) return refuse("unknownNode");
        if (frozen(*node)) return refuse(frozenReason(*node));
    }
    std::unordered_map<std::string, std::optional<BookmarkNode>> touched;
    for (const auto& id : ids) {
        remember(touched, id);
        auto& node = nodes_.at(id);
        node.look = {look.color.value_or(node.look.color), look.bold.value_or(node.look.bold), look.italic.value_or(node.look.italic)};
        settleSourceState(node);
    }
    return finish(EditKind::setLook, touched, ids.front());
}

EditResult BookmarkEditor::removeKeepingChildren(std::string_view id) {
    if (pending_) return refuse("busy");
    const auto found = nodes_.find(std::string{id});
    if (found == nodes_.end()) return refuse("unknownNode");
    if (frozen(found->second)) return refuse(frozenReason(found->second));
    const std::string nodeId = found->first;
    const bool fromPdf = isSource(found->second);
    std::vector<std::string> inside;
    for (const auto& child : children(nodeId)) {
        const auto& node = nodes_.at(child);
        if (!frozen(node)) inside.push_back(child);
        else if (!fromPdf || node.state == S::conflict) return refuse(frozenReason(node));
        // A hidden one stays inside the bookmark that is hidden now.
    }
    if (inside.empty()) return remove(nodeId);

    std::unordered_map<std::string, std::optional<BookmarkNode>> touched;
    remember(touched, nodeId);
    const auto parent = found->second.parentId;
    const auto group = groupKey(parent);
    auto& siblings = children_[group];
    siblings.insert(std::next(std::find(siblings.begin(), siblings.end(), nodeId)), inside.begin(), inside.end());
    std::erase_if(children_[nodeId], [&](const std::string& child) { return std::find(inside.begin(), inside.end(), child) != inside.end(); });
    for (const auto& child : inside) {
        remember(touched, child);
        auto& node = nodes_.at(child);
        node.parentId = parent;
        if (node.state == S::embedded) node.state = S::localOverride; // settled below
    }
    if (fromPdf) {
        nodes_.at(nodeId).state = S::locallyHidden;
        renumber(nodeId, touched);
    } else {
        std::erase(siblings, nodeId);
        children_.erase(nodeId);
        nodes_.erase(nodeId);
    }
    renumber(group, touched);
    for (const auto& child : inside) settleSourceState(nodes_.at(child));
    return finish(EditKind::remove, touched, inside.front());
}

EditResult BookmarkEditor::sortBy(const std::unordered_map<std::string, double>& place) {
    if (pending_) return refuse("busy");
    std::unordered_map<std::string, std::optional<BookmarkNode>> touched;
    std::string first;
    for (auto& [group, siblings] : children_) {
        std::vector<std::pair<double, std::string>> order;
        double last = -1.0;
        for (const auto& id : siblings) {
            if (const auto at = place.find(id); at != place.end()) last = at->second;
            order.emplace_back(last, id);
        }
        if (std::ranges::is_sorted(order, {}, &std::pair<double, std::string>::first)) continue;
        std::ranges::stable_sort(order, {}, &std::pair<double, std::string>::first);
        for (std::size_t i = 0; i < order.size(); ++i) siblings[i] = order[i].second;
        for (const auto& id : siblings) {
            remember(touched, id);
            if (auto& node = nodes_.at(id); node.state == S::embedded) node.state = S::localOverride; // settled below
        }
        renumber(group, touched);
        for (const auto& id : siblings) settleSourceState(nodes_.at(id));
        first = siblings.front();
    }
    if (touched.empty()) return refuse("unchanged");
    return finish(EditKind::move, touched, first);
}

EditResult BookmarkEditor::remove(std::string_view id) {
    if (pending_) return refuse("busy");
    const auto found = nodes_.find(std::string{id});
    if (found == nodes_.end()) return refuse("unknownNode");
    if (isSource(found->second)) return setHidden(id, true); // the PDF keeps it; Atlas hides it
    if (frozen(found->second)) return refuse(frozenReason(found->second));

    const auto subtree = ownSubtree(found->first);
    if (!subtree) return refuse("containsSourceNodes");
    std::unordered_map<std::string, std::optional<BookmarkNode>> touched;
    for (const auto& member : *subtree) remember(touched, member);
    const std::string nodeId = found->first;
    const auto group = groupKey(found->second.parentId);
    auto& list = children_[group];
    list.erase(std::find(list.begin(), list.end(), nodeId));
    for (const auto& member : *subtree) {
        children_.erase(member);
        nodes_.erase(member);
    }
    renumber(group, touched);
    return finish(EditKind::remove, touched, nodeId);
}

EditResult BookmarkEditor::setHidden(std::string_view id, bool hidden) {
    if (pending_) return refuse("busy");
    const auto found = nodes_.find(std::string{id});
    if (found == nodes_.end()) return refuse("unknownNode");
    auto& node = found->second;
    if (!isSource(node)) return refuse("notFromPdf");
    if (node.state == S::conflict) return refuse("resolveFirst");
    if (hidden == (node.state == S::locallyHidden)) return refuse("unchanged");
    std::unordered_map<std::string, std::optional<BookmarkNode>> touched;
    remember(touched, found->first);
    if (hidden) {
        node.state = S::locallyHidden;
    } else {
        node.state = S::localOverride;
        settleSourceState(node);
    }
    return finish(hidden ? EditKind::hide : EditKind::unhide, touched, found->first);
}

EditResult BookmarkEditor::setEmbedRequested(std::string_view id, bool requested) {
    if (pending_) return refuse("busy");
    const auto found = nodes_.find(std::string{id});
    if (found == nodes_.end()) return refuse("unknownNode");
    auto& node = found->second;
    if (node.state != S::localOnly && node.state != S::pendingEmbed) return refuse("notLocal");
    const auto wanted = requested ? S::pendingEmbed : S::localOnly;
    if (node.state == wanted) return refuse("unchanged");
    std::unordered_map<std::string, std::optional<BookmarkNode>> touched;
    remember(touched, found->first);
    node.state = wanted;
    return finish(requested ? EditKind::requestEmbed : EditKind::cancelEmbed, touched, found->first);
}

EditResult BookmarkEditor::resolveConflict(std::string_view id, bool keepMine) {
    if (pending_) return refuse("busy");
    const auto found = nodes_.find(std::string{id});
    if (found == nodes_.end()) return refuse("unknownNode");
    if (found->second.state != S::conflict) return refuse("unchanged");
    std::unordered_map<std::string, std::optional<BookmarkNode>> touched;
    remember(touched, found->first);
    BookmarkNode& node = found->second;
    const BaseNode* source = this->source(node);
    if (keepMine || source == nullptr) {
        if (!keepMine) return refuse("notInPdf"); // nothing in the PDF to take
        node.conflict.reset();
        if (source != nullptr) {
            node.state = S::localOverride;
            settleSourceState(node); // equal to the PDF after all → Embedded
        } else {
            node.state = S::localOnly;
            node.baseKey.reset();
        }
        return finish(EditKind::resolve, touched, found->first);
    }
    // The PDF's version: its title, look and destination, under its PDF parent,
    // after the PDF sibling that precedes it.
    node.title = source->title;
    node.location = source->location;
    node.look = source->look;
    node.conflict.reset();
    std::optional<std::string> parent;
    if (source->parentKey) {
        for (const auto& [otherId, other] : nodes_) {
            if (other.baseKey && *other.baseKey == *source->parentKey) parent = otherId;
        }
        if (!parent) parent = node.parentId; // its PDF parent is not shown: stay put
    }
    const std::string nodeId = found->first;
    const auto from = groupKey(node.parentId);
    auto& oldList = children_[from];
    oldList.erase(std::find(oldList.begin(), oldList.end(), nodeId));
    node.parentId = parent;
    const auto to = groupKey(parent);
    auto& list = children_[to];
    std::size_t at = 0;
    for (std::size_t i = 0; i < list.size(); ++i) {
        const auto& sibling = nodes_.at(list[i]);
        if (sibling.baseKey && baseByKey_.contains(*sibling.baseKey) &&
            baseByKey_.at(*sibling.baseKey)->parentKey == source->parentKey &&
            baseByKey_.at(*sibling.baseKey)->position < source->position)
            at = i + 1;
    }
    list.insert(list.begin() + static_cast<std::ptrdiff_t>(at), nodeId);
    renumber(from, touched);
    if (to != from) renumber(to, touched);
    nodes_.at(nodeId).state = S::localOverride;
    settleSourceState(nodes_.at(nodeId)); // Embedded when it now equals the PDF's bookmark
    return finish(EditKind::resolve, touched, nodeId);
}

EditResult BookmarkEditor::revert() {
    if (pending_) return refuse("busy");
    std::unordered_map<std::string, std::optional<BookmarkNode>> touched;
    std::unordered_map<std::string, std::string> idOf; // by the PDF's key
    for (const auto& [id, node] : nodes_) {
        remember(touched, id);
        if (source(node) != nullptr) idOf.emplace(*node.baseKey, id);
    }
    std::erase_if(nodes_, [this](const auto& entry) { return source(entry.second) == nullptr; });
    for (auto& [id, node] : nodes_) {
        const BaseNode& saved = *source(node);
        node.title = saved.title;
        node.location = saved.location;
        node.look = saved.look;
        node.position = saved.position;
        node.conflict.reset();
        node.state = S::embedded;
        node.parentId.reset();
        if (saved.parentKey) {
            if (const auto parent = idOf.find(*saved.parentKey); parent != idOf.end()) node.parentId = parent->second;
        }
    }
    rebuildIndex();
    std::vector<std::string> groups;
    for (const auto& [group, ids] : children_) groups.push_back(group);
    for (const auto& group : groups) renumber(group, touched);
    for (auto& [id, node] : nodes_) settleSourceState(node);
    EditResult result = finish(EditKind::revert, touched, {});
    return result.change.empty() ? refuse("unchanged") : result;
}

EditResult BookmarkEditor::createBatch(std::vector<NewBookmark> items, BatchPlacement placement,
                                      const std::optional<std::string>& under) {
    if (pending_) return refuse("busy");
    if (items.empty()) return refuse("nothingToAdd");
    if (under) {
        const auto* owner = find(*under);
        if (owner == nullptr) return refuse("unknownNode");
        if (frozen(*owner)) return refuse(frozenReason(*owner));
        if (placement == BatchPlacement::replace) return refuse("replaceAtTopOnly");
    }
    if (nodes_.size() + items.size() > OverlayLimits::maxNodesPerDocument) return refuse("tooManyNodes");

    std::unordered_map<std::string, std::optional<BookmarkNode>> touched;
    const std::string top = groupKey(under);

    if (placement == BatchPlacement::replace) {
        // Hide every PDF bookmark and remove Atlas's own, wherever they sit. A
        // PDF bookmark inside one of Atlas's folders moves up to the folder's
        // place. Unsettled conflicts stay: they hold work not yet decided on.
        std::vector<std::string> mine;
        for (const auto* node : inOrder()) {
            if (isSource(*node)) {
                if (node->state != S::locallyHidden && node->state != S::conflict) {
                    remember(touched, node->id);
                    nodes_.at(node->id).state = S::locallyHidden;
                }
            } else if (!frozen(*node)) {
                mine.push_back(node->id);
            }
        }
        std::unordered_set<std::string> changed;
        for (const auto& id : mine) {
            remember(touched, id);
            const auto parent = nodes_.at(id).parentId;
            const auto group = groupKey(parent);
            const auto kids = children(id);
            for (const auto& child : kids) {
                remember(touched, child);
                nodes_.at(child).parentId = parent;
            }
            auto& list = children_[group];
            const auto at = list.erase(std::find(list.begin(), list.end(), id));
            list.insert(at, kids.begin(), kids.end());
            children_.erase(id);
            nodes_.erase(id);
            changed.erase(id);
            changed.insert(group);
        }
        for (const auto& group : changed) renumber(group, touched);
    }

    // Build the new nodes, then insert the top-level ones in one place.
    // Open headings by their requested level; a heading nests under the
    // nearest open one with a smaller level, so skipped levels close up and
    // headings of one level stay siblings ("1", "1.1.1", "1.1.2" → both under "1").
    std::vector<std::pair<std::uint32_t, std::string>> open; // (requested level, node id)
    std::vector<std::string> parents;                        // parents[depth] = open node at that depth
    std::string firstNew;
    std::vector<std::string> newTops;
    std::unordered_set<std::string> groups{top};
    // Undo what this command did so far, then refuse.
    const auto rollBack = [&](std::string why) {
        for (auto& [id, previous] : touched) {
            if (previous) nodes_.insert_or_assign(id, *previous);
            else nodes_.erase(id);
        }
        rebuildIndex();
        return refuse(std::move(why));
    };
    const std::size_t underDepth = under ? breadcrumb(*under).size() : 0;
    std::size_t rootDepth = underDepth; // how deep the current top item's parent is
    for (auto& item : items) {
        while (!open.empty() && open.back().first >= item.level) open.pop_back();
        const auto level = static_cast<std::uint32_t>(open.size());
        if (level == 0) rootDepth = item.attachTo ? breadcrumb(*item.attachTo).size() : underDepth;
        // Never flattened in silence: the reader would get another tree than the file's.
        if (rootDepth + level + 1 > OverlayLimits::maxDepth) return rollBack("tooDeep");
        BookmarkNode node;
        node.id = newBookmarkId();
        while (nodes_.contains(node.id) || touched.contains(node.id)) node.id = newBookmarkId();
        node.documentId = documentId_;
        if (level > 0) node.parentId = parents[level - 1];
        else node.parentId = item.attachTo ? item.attachTo : under;
        if (level == 0 && item.attachTo) {
            const auto* owner = find(*item.attachTo);
            if (owner == nullptr || frozen(*owner))
                return rollBack(owner == nullptr ? "unknownNode" : frozenReason(*owner));
        }
        node.title = std::move(item.title);
        node.location = std::move(item.location);
        node.description = std::move(item.description);
        node.tags = std::move(item.tags);
        node.look = item.look;
        node.state = S::localOnly;
        if (auto problem = validateNode(node); !problem.empty()) return rollBack(std::move(problem));
        remember(touched, node.id); // absent before
        parents.resize(level + 1);
        parents[level] = node.id;
        open.emplace_back(item.level, node.id);
        const auto group = groupKey(node.parentId);
        const auto id = node.id;
        if (firstNew.empty()) firstNew = id;
        nodes_.emplace(id, std::move(node));
        if (level == 0 && nodes_.at(id).parentId == under) newTops.push_back(id);
        else {
            children_[group].push_back(id);
            groups.insert(group);
        }
    }
    auto& list = children_[top];
    const auto at = placement == BatchPlacement::before ? list.begin() : list.end();
    list.insert(at, newTops.begin(), newTops.end());
    for (const auto& group : groups) renumber(group, touched);
    for (const auto& [id, _] : touched) {
        auto found = nodes_.find(id);
        if (found != nodes_.end()) settleSourceState(found->second);
    }
    return finish(EditKind::autoCreate, touched, firstNew); // the first new bookmark, in reading order
}

std::optional<EditKind> BookmarkEditor::undoKind() const {
    if (undo_.empty()) return std::nullopt;
    return undo_.back().kind;
}

std::optional<EditKind> BookmarkEditor::redoKind() const {
    if (redo_.empty()) return std::nullopt;
    return redo_.back().kind;
}

EditResult BookmarkEditor::replay(const Entry& entry, bool forward, PendingSource source) {
    EditResult result;
    // History is only valid if nothing else changed these nodes since.
    for (const auto& [id, snapshot] : entry.nodes) {
        const auto& expected = forward ? snapshot.before : snapshot.after;
        const auto current = nodes_.find(id);
        std::optional<BookmarkNode> now;
        if (current != nodes_.end()) now = current->second;
        if (!sameOptional(expected, now)) {
            undo_.clear();
            redo_.clear();
            return refuse("historyStale");
        }
    }
    // Update only the sibling lists the entry touches (no full rebuild).
    std::unordered_set<std::string> groups;
    for (const auto& [id, snapshot] : entry.nodes) {
        const auto& target = forward ? snapshot.after : snapshot.before;
        const auto current = nodes_.find(id);
        if (current != nodes_.end()) {
            const auto group = groupKey(current->second.parentId);
            auto& list = children_[group];
            list.erase(std::remove(list.begin(), list.end(), id), list.end());
            groups.insert(group);
        }
        if (target) {
            const bool existed = current != nodes_.end();
            nodes_.insert_or_assign(id, *target);
            result.change.upserts.push_back(*target);
            if (!existed) result.change.restores.push_back(id); // brought back from its tombstone
        } else {
            nodes_.erase(id);
            children_.erase(id);
            result.change.removals.push_back(id);
        }
    }
    for (const auto& [id, snapshot] : entry.nodes) {
        const auto& target = forward ? snapshot.after : snapshot.before;
        if (!target) continue;
        const auto group = groupKey(target->parentId);
        children_[group].push_back(id);
        groups.insert(group);
    }
    for (const auto& group : groups) {
        auto& list = children_[group];
        std::sort(list.begin(), list.end(), [this](const std::string& a, const std::string& b) {
            return nodes_.at(a).position < nodes_.at(b).position;
        });
    }
    result.ok = true;
    result.nodeId = entry.nodes.empty() ? std::string{} : entry.nodes.front().first;
    pending_ = entry;
    pendingSource_ = source;
    return result;
}

void BookmarkEditor::joinSteps(std::uint64_t after) {
    const auto first = std::ranges::find_if(undo_, [after](const Entry& entry) { return entry.stamp > after; });
    if (first == undo_.end()) return;
    for (auto next = std::next(first); next != undo_.end(); ++next) {
        for (auto& [id, snapshot] : next->nodes) {
            const auto known = std::ranges::find(first->nodes, id, [](const auto& node) -> const std::string& { return node.first; });
            if (known == first->nodes.end()) first->nodes.emplace_back(id, std::move(snapshot));
            else known->second.after = std::move(snapshot.after);
        }
        if (next->kind != first->kind) first->kind = EditKind::properties;
        first->stamp = next->stamp;
    }
    undo_.erase(std::next(first), undo_.end());
}

EditResult BookmarkEditor::undo() {
    if (pending_) return refuse("busy");
    if (undo_.empty()) return refuse("nothingToUndo");
    const Entry entry = undo_.back();
    return replay(entry, false, PendingSource::undo);
}

EditResult BookmarkEditor::redo() {
    if (pending_) return refuse("busy");
    if (redo_.empty()) return refuse("nothingToRedo");
    const Entry entry = redo_.back();
    return replay(entry, true, PendingSource::redo);
}

void BookmarkEditor::confirm(std::int64_t newRevision) {
    revision_ = newRevision;
    if (!pending_) return;
    switch (pendingSource_) {
    case PendingSource::command:
        undo_.push_back(std::move(*pending_));
        if (undo_.size() > maxHistory) undo_.erase(undo_.begin());
        redo_.clear();
        break;
    case PendingSource::undo:
        undo_.pop_back();
        redo_.push_back(std::move(*pending_));
        break;
    case PendingSource::redo:
        redo_.pop_back();
        undo_.push_back(std::move(*pending_));
        break;
    }
    pending_.reset();
}

void BookmarkEditor::discardPending() {
    pending_.reset();
}

} // namespace atlas::bookmarks
