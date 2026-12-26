#include "core/bookmarks/Reconcile.h"

#include "core/bookmarks/LocationEnvelope.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <map>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace atlas::bookmarks {
namespace {

int pageOf(const std::string& location) {
    if (location.empty()) return -1;
    if (uriOf(location)) return -1;
    const auto place = placeOf(location);
    return place ? static_cast<int>(place->pageIndex) : -2;
}

// Whether both point to the same spot. A PDF rounds what Atlas wrote, and some
// destinations have no height at all.
bool samePlace(const std::string& a, const std::string& b) {
    if (a == b) return true;
    if (a.empty() || b.empty()) return false;
    const auto x = placeOf(a);
    const auto y = placeOf(b);
    return x && y && x->pageIndex == y->pageIndex && (!x->top || !y->top || std::abs(*x->top - *y->top) < 0.01);
}

// Base nodes in reading order (depth first).
std::vector<const BaseNode*> readingOrder(const BaseSnapshot& base) {
    std::unordered_map<std::string, std::vector<const BaseNode*>> children;
    for (const auto& node : base.nodes) children[node.parentKey.value_or("")].push_back(&node);
    for (auto& [_, list] : children) {
        std::sort(list.begin(), list.end(), [](const BaseNode* a, const BaseNode* b) { return a->position < b->position; });
    }
    std::vector<const BaseNode*> out;
    out.reserve(base.nodes.size());
    std::vector<std::pair<const std::vector<const BaseNode*>*, std::size_t>> stack;
    if (const auto top = children.find(""); top != children.end()) stack.emplace_back(&top->second, 0);
    while (!stack.empty() && out.size() <= base.nodes.size()) {
        auto& [list, next] = stack.back();
        if (next >= list->size()) {
            stack.pop_back();
            continue;
        }
        const BaseNode* node = (*list)[next++];
        out.push_back(node);
        if (const auto kids = children.find(node->key); kids != children.end()) stack.emplace_back(&kids->second, 0);
    }
    return out;
}

// The same file, read again by an Atlas that reads more of a bookmark: every one is
// where it was, also those a title and a page do not tell apart.
bool sameBookmarks(const BaseSnapshot& a, const BaseSnapshot& b) {
    if (a.sourceRevision != b.sourceRevision || a.nodes.size() != b.nodes.size()) return false;
    std::unordered_map<std::string_view, const BaseNode*> known;
    for (const auto& node : a.nodes) known.emplace(node.key, &node);
    return std::ranges::all_of(b.nodes, [&](const BaseNode& node) {
        const auto found = known.find(node.key);
        return found != known.end() && found->second->title == node.title && found->second->parentKey == node.parentKey &&
               found->second->position == node.position;
    });
}

// Old base key → new base key: title and page in reading order, then title.
std::unordered_map<std::string, std::string> matchOutlines(const std::vector<const BaseNode*>& before,
                                                           const std::vector<const BaseNode*>& after, bool& ambiguous) {
    std::unordered_map<std::string, std::string> matched;
    std::vector<bool> used(after.size(), false);
    const auto pass = [&](auto signature) {
        std::map<decltype(signature(*after.front())), std::deque<std::size_t>> candidates;
        for (std::size_t i = 0; i < after.size(); ++i) {
            if (!used[i]) candidates[signature(*after[i])].push_back(i);
        }
        std::map<decltype(signature(*before.front())), std::size_t> oldCounts;
        for (const BaseNode* node : before)
            if (!matched.contains(node->key)) ++oldCounts[signature(*node)];
        for (const BaseNode* node : before) {
            if (matched.contains(node->key)) continue;
            const auto signatureValue = signature(*node);
            const auto found = candidates.find(signatureValue);
            // Ordering is not identity: two identical headings may swap places.
            if (found == candidates.end() || found->second.size() != 1 || oldCounts[signatureValue] != 1) continue;
            const std::size_t index = found->second.front();
            used[index] = true;
            matched.emplace(node->key, after[index]->key);
        }
    };
    if (before.empty() || after.empty()) return matched;
    pass([](const BaseNode& n) { return std::pair{n.title, n.location}; });
    pass([](const BaseNode& n) { return std::pair{n.title, pageOf(n.location)}; });
    pass([](const BaseNode& n) { return n.title; });
    // A renamed bookmark: same (matched) parent and same destination page.
    std::map<std::pair<std::string, int>, std::deque<std::size_t>> byPlace;
    for (std::size_t i = 0; i < after.size(); ++i) {
        if (!used[i]) byPlace[{after[i]->parentKey.value_or("~"), pageOf(after[i]->location)}].push_back(i);
    }
    std::map<std::pair<std::string, int>, std::size_t> oldPlaces;
    for (const BaseNode* node : before) {
        if (matched.contains(node->key)) continue;
        if (node->parentKey && !matched.contains(*node->parentKey)) continue;
        const auto parent = node->parentKey ? matched.at(*node->parentKey) : "~";
        ++oldPlaces[{parent, pageOf(node->location)}];
    }
    for (const BaseNode* node : before) {
        if (matched.contains(node->key)) continue;
        std::string parent = "~";
        if (node->parentKey) {
            const auto found = matched.find(*node->parentKey);
            if (found == matched.end()) continue;
            parent = found->second;
        }
        auto candidates = byPlace.find({parent, pageOf(node->location)});
        if (candidates == byPlace.end()) continue;
        while (!candidates->second.empty() && used[candidates->second.front()]) candidates->second.pop_front();
        if (candidates->second.empty()) continue;
        if (candidates->second.size() != 1 || oldPlaces[{parent, pageOf(node->location)}] != 1) {
            ambiguous = true;
            continue;
        }
        const std::size_t index = candidates->second.front();
        candidates->second.pop_front();
        used[index] = true;
        matched.emplace(node->key, after[index]->key);
    }
    return matched;
}

} // namespace

bool looksLikeAnotherBook(const PdfFacts& before, const PdfFacts& now) {
    const bool idsKnown = !before.fileId.empty() && !now.fileId.empty();
    if (idsKnown && before.fileId == now.fileId) return false;
    const bool pagesDiffer = before.pageCount > 0 && now.pageCount > 0 && before.pageCount != now.pageCount;
    const std::size_t had = before.outline ? before.outline->nodes.size() : 0;
    const std::size_t has = now.outline ? now.outline->nodes.size() : 0;
    // A title such as "Introduction" is in many books: a third of the shorter outline has to fit.
    bool outlinesFit = false;
    if (had > 0 && has > 0) {
        std::unordered_map<std::string_view, std::size_t> titles;
        for (const auto& node : before.outline->nodes) ++titles[node.title];
        std::size_t common = 0;
        for (const auto& node : now.outline->nodes) {
            const auto found = titles.find(node.title);
            if (found == titles.end() || found->second == 0) continue;
            --found->second;
            ++common;
        }
        outlinesFit = common * 3 >= std::min(had, has);
    }
    if (outlinesFit) return false;
    if (pagesDiffer) return true;
    // Gaining an outline is how a program improves a book; losing all of a known one is not.
    return idsKnown && had > 0;
}

ReconcileResult reconcile(std::string_view documentId, const std::vector<BookmarkNode>& overlay,
                          const BaseSnapshot& oldBase, const BaseSnapshot& newBase) {
    ReconcileResult result;
    const auto before = readingOrder(oldBase);
    const auto after = readingOrder(newBase);
    bool ambiguous = false;
    std::unordered_map<std::string, std::string> oldToNew;
    if (sameBookmarks(oldBase, newBase)) {
        for (const auto& node : oldBase.nodes) oldToNew.emplace(node.key, node.key);
    } else {
        oldToNew = matchOutlines(before, after, ambiguous);
    }
    if (ambiguous) { result.refusal = "ambiguousMatch"; return result; }
    std::unordered_map<std::string, std::string> newToOld;
    for (const auto& [o, n] : oldToNew) newToOld.emplace(n, o);
    std::unordered_map<std::string, const BaseNode*> oldByKey;
    for (const auto& node : oldBase.nodes) oldByKey.emplace(node.key, &node);
    std::unordered_map<std::string, const BaseNode*> newByKey;
    std::unordered_map<std::string, std::size_t> newIndex;
    for (std::size_t i = 0; i < after.size(); ++i) {
        newByKey.emplace(after[i]->key, after[i]);
        newIndex.emplace(after[i]->key, i);
    }

    std::unordered_map<std::string, const BookmarkNode*> byId;
    std::unordered_map<std::string, const BookmarkNode*> byOldKey;
    for (const auto& node : overlay) {
        byId.emplace(node.id, &node);
        if (node.baseKey) byOldKey.emplace(*node.baseKey, &node);
    }
    // Reading order of the overlay as it was, for keeping sibling order.
    std::unordered_map<std::string, std::size_t> oldOrder;
    {
        std::unordered_map<std::string, std::vector<const BookmarkNode*>> kids;
        for (const auto& node : overlay) kids[node.parentId.value_or("")].push_back(&node);
        for (auto& [_, list] : kids) {
            std::sort(list.begin(), list.end(), [](auto* a, auto* b) { return a->position < b->position; });
        }
        std::vector<const BookmarkNode*> stack;
        if (const auto top = kids.find(""); top != kids.end()) {
            for (auto it = top->second.rbegin(); it != top->second.rend(); ++it) stack.push_back(*it);
        }
        while (!stack.empty() && oldOrder.size() <= overlay.size()) {
            const auto* node = stack.back();
            stack.pop_back();
            oldOrder.emplace(node->id, oldOrder.size());
            if (const auto k = kids.find(node->id); k != kids.end()) {
                for (auto it = k->second.rbegin(); it != k->second.rend(); ++it) stack.push_back(*it);
            }
        }
    }

    // The reader's own bookmarks and changes that the PDF may already hold: a copy
    // saved by Atlas was put in this file's place, or a save was cut off.
    std::unordered_map<std::string, std::vector<const BookmarkNode*>> mineByTitle;
    for (const auto& node : overlay) {
        const bool own = !node.baseKey && (node.state == StorageState::localOnly || node.state == StorageState::pendingEmbed);
        const bool changed = node.baseKey && node.state == StorageState::localOverride && !oldToNew.contains(*node.baseKey);
        if (own || changed) mineByTitle[node.title].push_back(&node);
    }
    for (auto& [_, list] : mineByTitle)
        std::sort(list.begin(), list.end(), [&](auto* a, auto* b) { return oldOrder.at(a->id) < oldOrder.at(b->id); });

    std::unordered_map<std::string, BookmarkNode> next;       // by id
    std::unordered_map<std::string, std::string> idForNewKey; // new base key → node id
    std::unordered_set<std::string> followsPdf;               // placed where the PDF puts them

    // Nodes the PDF still has (or newly has).
    for (const BaseNode* source : after) {
        const auto oldKey = newToOld.find(source->key);
        const BookmarkNode* mine =
            oldKey == newToOld.end() ? nullptr
                                     : (byOldKey.contains(oldKey->second) ? byOldKey.at(oldKey->second) : nullptr);
        const std::optional<std::string> parentId =
            source->parentKey ? std::optional{idForNewKey.at(*source->parentKey)} : std::nullopt;
        const auto nowInPdf = [&](BookmarkNode node) {
            node.title = source->title;
            node.location = source->location;
            node.look = source->look;
            node.state = StorageState::embedded;
            node.baseKey = source->key;
            node.conflict.reset();
            idForNewKey.emplace(source->key, node.id);
            followsPdf.insert(node.id);
            next.emplace(node.id, std::move(node));
        };
        if (mine == nullptr) {
            if (const auto same = mineByTitle.find(source->title); same != mineByTitle.end()) {
                const auto found = std::find_if(same->second.begin(), same->second.end(), [&](const BookmarkNode* node) {
                    return node->parentId == parentId && node->look == source->look && samePlace(node->location, source->location);
                });
                if (found != same->second.end()) {
                    nowInPdf(**found);
                    same->second.erase(found);
                    continue;
                }
            }
            BookmarkNode node;
            node.id = newBookmarkId();
            while (byId.contains(node.id) || next.contains(node.id)) node.id = newBookmarkId();
            node.documentId = std::string{documentId};
            node.title = source->title;
            node.location = source->location;
            node.look = source->look;
            node.state = StorageState::embedded;
            node.baseKey = source->key;
            idForNewKey.emplace(source->key, node.id);
            followsPdf.insert(node.id);
            next.emplace(node.id, std::move(node));
            ++result.added;
            continue;
        }
        const BaseNode* was = oldByKey.at(oldKey->second);
        const std::optional<std::string> wasParentNow =
            was->parentKey && oldToNew.contains(*was->parentKey) ? std::optional{oldToNew.at(*was->parentKey)} : std::nullopt;
        // Earlier versions did not keep a bookmark's address; that is no change in the PDF.
        const bool learned = was->location.empty() && uriOf(source->location).has_value();
        const bool pdfChanged = was->title != source->title || (was->location != source->location && !learned) ||
                                wasParentNow != source->parentKey || (was->parentKey.has_value() && !wasParentNow);
        BookmarkNode node = *mine;
        node.baseKey = source->key;
        // A look the reader did not choose follows the PDF. It is never worth a question.
        const bool lookArrived = was->look != source->look && node.look == source->look;
        if (node.look == was->look) node.look = source->look;
        if (learned && node.location.empty()) node.location = source->location;
        switch (mine->state) {
        case StorageState::embedded:
            if (pdfChanged) ++result.updated;
            node.title = source->title;
            node.location = source->location;
            node.look = source->look;
            followsPdf.insert(node.id);
            break;
        case StorageState::localOverride:
            if ((pdfChanged || lookArrived) && node.look == source->look && node.title == source->title && node.parentId == parentId && samePlace(node.location, source->location)) {
                nowInPdf(std::move(node)); // the PDF now says what the reader said
                continue;
            }
            if (pdfChanged) {
                node.state = StorageState::conflict;
                node.conflict = ConflictInfo{ConflictReason::sourceChanged, StorageState::localOverride, newBase.sourceRevision};
                ++result.conflicts;
            }
            break;
        default: // hidden and conflicts keep their state and their local fields
            break;
        }
        idForNewKey.emplace(source->key, node.id);
        next.emplace(node.id, std::move(node));
    }
    // Nodes the PDF no longer has.
    for (const auto& node : overlay) {
        if (next.contains(node.id)) continue;
        if (!node.baseKey) {
            next.emplace(node.id, node); // the reader's own
            continue;
        }
        const bool holdsResearch = !node.description.empty() || !node.tags.empty();
        if (!holdsResearch && (node.state == StorageState::embedded || node.state == StorageState::locallyHidden)) {
            result.removed.push_back(node.id);
            if (node.state == StorageState::embedded) ++result.removedFromPdf;
            continue;
        }
        BookmarkNode kept = node; // local work (or notes and tags) on a bookmark the PDF dropped
        kept.baseKey.reset();
        if (kept.state != StorageState::conflict) {
            kept.conflict = ConflictInfo{ConflictReason::sourceRemoved, kept.state, newBase.sourceRevision};
            kept.state = StorageState::conflict;
            ++result.conflicts;
        } else if (kept.conflict) {
            kept.conflict->reason = ConflictReason::sourceRemoved;
        }
        next.emplace(kept.id, std::move(kept));
    }

    // Parents: PDF-placed nodes go under the node for their PDF parent; the
    // rest keep theirs, or the nearest surviving ancestor.
    for (auto& [id, node] : next) {
        if (followsPdf.contains(id)) {
            const BaseNode* source = newByKey.at(*node.baseKey);
            node.parentId = source->parentKey ? std::optional{idForNewKey.at(*source->parentKey)} : std::nullopt;
            continue;
        }
        std::optional<std::string> parent = node.parentId;
        std::size_t guard = 0;
        while (parent && !next.contains(*parent) && guard++ <= OverlayLimits::maxDepth) {
            const auto found = byId.find(*parent);
            parent = found == byId.end() ? std::nullopt : found->second->parentId;
        }
        node.parentId = parent && next.contains(*parent) ? parent : std::nullopt;
    }

    // Sibling order: as before; new PDF bookmarks after their PDF neighbour;
    // PDF-placed nodes in the PDF's order among themselves.
    std::unordered_map<std::string, std::vector<std::string>> groups;
    std::vector<std::string> fresh;
    for (const auto& [id, node] : next) {
        if (oldOrder.contains(id)) groups[node.parentId.value_or("")].push_back(id);
        else fresh.push_back(id);
    }
    for (auto& [_, list] : groups) {
        std::sort(list.begin(), list.end(), [&](const std::string& a, const std::string& b) { return oldOrder.at(a) < oldOrder.at(b); });
    }
    std::sort(fresh.begin(), fresh.end(), [&](const std::string& a, const std::string& b) {
        return newIndex.at(*next.at(a).baseKey) < newIndex.at(*next.at(b).baseKey);
    });
    for (const auto& id : fresh) {
        auto& list = groups[next.at(id).parentId.value_or("")];
        // After the closest earlier PDF bookmark already in this group.
        const std::size_t mine = newIndex.at(*next.at(id).baseKey);
        std::size_t at = 0;
        for (std::size_t i = 0; i < list.size(); ++i) {
            const auto& other = next.at(list[i]);
            if (other.baseKey && newIndex.contains(*other.baseKey) && newIndex.at(*other.baseKey) < mine) at = i + 1;
        }
        list.insert(list.begin() + static_cast<std::ptrdiff_t>(at), id);
    }
    for (auto& [_, list] : groups) {
        std::vector<std::size_t> slots;
        std::vector<std::string> placed;
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (next.at(list[i]).state == StorageState::embedded) {
                slots.push_back(i);
                placed.push_back(list[i]);
            }
        }
        std::sort(placed.begin(), placed.end(), [&](const std::string& a, const std::string& b) {
            return newIndex.at(*next.at(a).baseKey) < newIndex.at(*next.at(b).baseKey);
        });
        for (std::size_t k = 0; k < slots.size(); ++k) list[slots[k]] = placed[k];
        for (std::size_t i = 0; i < list.size(); ++i) {
            auto& node = next.at(list[i]);
            if (node.position != i) node.position = static_cast<std::uint32_t>(i);
        }
    }

    result.nodes.reserve(next.size());
    for (auto& [_, node] : next) result.nodes.push_back(std::move(node));
    std::sort(result.nodes.begin(), result.nodes.end(), [](const BookmarkNode& a, const BookmarkNode& b) {
        return a.parentId.value_or("") != b.parentId.value_or("") ? a.parentId.value_or("") < b.parentId.value_or("")
                                                                  : a.position < b.position;
    });
    if (auto problem = validateTree(result.nodes); !problem.empty()) result.refusal = "cannotMerge:" + problem;
    else if (auto mismatch = validateAgainstBase(result.nodes, newBase); !mismatch.empty())
        result.refusal = "cannotMerge:" + mismatch;
    return result;
}

} // namespace atlas::bookmarks
