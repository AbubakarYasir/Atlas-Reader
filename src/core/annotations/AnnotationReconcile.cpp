#include "core/annotations/AnnotationReconcile.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace atlas::annotations {
namespace {

constexpr double positionTolerance = 1e-4; // of a page: under a tenth of a point

// "12 0 R"; Atlas's IDs have no spaces.
bool isObjectRef(const std::string& text) { return text.find(' ') != std::string::npos; }

bool near(double a, double b, double tolerance = positionTolerance) { return std::abs(a - b) <= tolerance; }
bool near(Point a, Point b) { return near(a.x, b.x) && near(a.y, b.y); }
bool near(const Rect& a, const Rect& b) {
    return near(a.left, b.left) && near(a.top, b.top) && near(a.right, b.right) && near(a.bottom, b.bottom);
}

bool nearColor(std::uint32_t a, std::uint32_t b) {
    for (int shift = 0; shift < 32; shift += 8) {
        if (std::abs(static_cast<int>((a >> shift) & 0xFFu) - static_cast<int>((b >> shift) & 0xFFu)) > 1) return false;
    }
    return true;
}

// `there` has not heard yet what `mine` says of the comment.
bool reviewedBefore(const Review& there, const Review& mine) {
    return (there.status != mine.status && there.statusAt < mine.statusAt) || (there.checked != mine.checked && there.checkedAt < mine.checkedAt);
}

bool sameShapeOnAnyPage(const Annotation& a, const Annotation& b) {
    if (a.kind != b.kind || a.strokes.size() != b.strokes.size() || a.quads.size() != b.quads.size()
        || !near(a.rect, b.rect) || !near(a.from, b.from) || !near(a.to, b.to)
        || !near(a.turn, b.turn, 0.02)) {
        return false;
    }
    for (std::size_t i = 0; i < a.strokes.size(); ++i) {
        const auto& p = a.strokes[i].points;
        const auto& q = b.strokes[i].points;
        if (!std::equal(p.begin(), p.end(), q.begin(), q.end(), [](Point x, Point y) { return near(x, y); })) return false;
    }
    return std::equal(a.quads.begin(), a.quads.end(), b.quads.begin(), [](const Quad& x, const Quad& y) {
        return near(x.topLeft, y.topLeft) && near(x.topRight, y.topRight) && near(x.bottomRight, y.bottomRight)
               && near(x.bottomLeft, y.bottomLeft);
    });
}

bool sameShape(const Annotation& a, const Annotation& b) { return a.page == b.page && sameShapeOnAnyPage(a, b); }

using Pairs = std::vector<std::pair<std::size_t, std::size_t>>; // before, now

// The same name, once on each side, wherever it is in the book. Atlas gives its own
// ID as the name when it changes one that had none.
Pairs sameNames(const std::vector<const Annotation*>& before, const std::vector<Annotation>& now,
                const std::function<bool(std::size_t)>& openBefore, const std::function<bool(std::size_t)>& openNow) {
    struct Found final { std::size_t before{}, now{}; int inBefore{}, inNow{}; };
    std::map<std::pair<Kind, std::string>, Found> names;
    for (std::size_t n = 0; n < now.size(); ++n) {
        if (!openNow(n) || now[n].pdfName.empty()) continue;
        Found& found = names[{now[n].kind, now[n].pdfName}];
        found.now = n;
        ++found.inNow;
    }
    for (std::size_t b = 0; b < before.size(); ++b) {
        if (!openBefore(b)) continue;
        const auto found = names.find({before[b]->kind, before[b]->pdfName.empty() ? before[b]->id : before[b]->pdfName});
        if (found == names.end()) continue;
        found->second.before = b;
        ++found->second.inBefore;
    }
    Pairs pairs;
    for (const auto& [name, found] : names) {
        if (found.inBefore == 1 && found.inNow == 1) pairs.emplace_back(found.before, found.now);
    }
    return pairs;
}

// The same drawing and words, once on each side, on whatever page.
Pairs sameLooks(const std::vector<const Annotation*>& before, const std::vector<Annotation>& now,
                const std::function<bool(std::size_t)>& openBefore, const std::function<bool(std::size_t)>& openNow) {
    constexpr std::size_t mostAlike = 2000; // comparing each with each: a book full of twins says nothing
    struct Group final { std::vector<std::size_t> before, now; };
    std::map<std::pair<Kind, std::string>, Group> groups;
    for (std::size_t b = 0; b < before.size(); ++b) {
        if (openBefore(b)) groups[{before[b]->kind, before[b]->contents}].before.push_back(b);
    }
    for (std::size_t n = 0; n < now.size(); ++n) {
        if (openNow(n)) groups[{now[n].kind, now[n].contents}].now.push_back(n);
    }
    Pairs pairs;
    for (const auto& [key, group] : groups) {
        if (group.before.size() > mostAlike || group.now.size() > mostAlike) continue;
        std::vector<int> wanted(group.now.size(), 0);
        std::vector<std::vector<std::size_t>> fits(group.before.size());
        for (std::size_t b = 0; b < group.before.size(); ++b) {
            for (std::size_t n = 0; n < group.now.size(); ++n) {
                if (!sameShapeOnAnyPage(*before[group.before[b]], now[group.now[n]])) continue;
                fits[b].push_back(n);
                ++wanted[n];
            }
        }
        for (std::size_t b = 0; b < group.before.size(); ++b) {
            if (fits[b].size() == 1 && wanted[fits[b].front()] == 1) pairs.emplace_back(group.before[b], group.now[fits[b].front()]);
        }
    }
    return pairs;
}

// Where the pages of the earlier PDF are now, from the annotations found again.
class PageMoves final {
public:
    PageMoves(const std::vector<const Annotation*>& before, const std::vector<Annotation>& now, PageCounts pages) : pages_{pages} {
        const auto any = [](std::size_t) { return true; };
        std::vector<bool> named(before.size(), false), taken(now.size(), false);
        std::map<std::uint32_t, std::map<std::uint32_t, std::size_t>> votes;
        const auto count = [&](const Pairs& pairs) {
            for (const auto& [b, n] : pairs) {
                named[b] = taken[n] = true;
                ++votes[before[b]->page][now[n].page];
            }
        };
        count(sameNames(before, now, any, any));
        count(sameLooks(before, now, [&](std::size_t b) { return !named[b]; }, [&](std::size_t n) { return !taken[n]; }));
        for (const auto& [page, targets] : votes) {
            std::size_t all = 0;
            const auto best = std::max_element(targets.begin(), targets.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
            for (const auto& [target, times] : targets) all += times;
            if (best->second * 2 > all) known_.emplace(page, best->first);
        }
        std::int64_t last = -1;
        for (const auto& [page, target] : known_) {
            inOrder_ = inOrder_ && static_cast<std::int64_t>(target) > last;
            last = target;
        }
    }

    struct Place final { std::uint32_t page{}; bool certain{false}; };
    [[nodiscard]] Place of(std::uint32_t page) const {
        if (const auto found = known_.find(page); found != known_.end()) return {found->second, true};
        const std::uint32_t last = pages_.now - 1;
        if (!inOrder_) return {std::min(page, last), false};
        // Pages between two known ones moved as far as both did, when those agree.
        const auto after = known_.lower_bound(page);
        const std::int64_t below = after == known_.begin() ? 0 : shift(*std::prev(after));
        const std::int64_t above = after == known_.end() ? std::int64_t{pages_.now} - pages_.before : shift(*after);
        const std::int64_t most = after == known_.end() ? last : after->second;
        const std::int64_t now = std::clamp<std::int64_t>(std::int64_t{page} + below, 0, most);
        return {static_cast<std::uint32_t>(now), below == above};
    }

private:
    static std::int64_t shift(const std::pair<const std::uint32_t, std::uint32_t>& known) {
        return std::int64_t{known.second} - known.first;
    }
    PageCounts pages_;
    std::map<std::uint32_t, std::uint32_t> known_;
    bool inOrder_{true};
};

// `stored`, with everything on the page where its old page is now. Counts Atlas's own
// comments whose place is a guess.
StoredAnnotations onMovedPages(StoredAnnotations stored, const PageMoves& moves, std::size_t& unplaced) {
    std::map<std::uint32_t, std::vector<std::pair<std::uint32_t, Annotation*>>> pages; // by new page: old page
    for (Annotation& a : stored.annotations) {
        const auto place = moves.of(a.page);
        if (!place.certain && !isFromPdf(a) && a.replyTo.empty()) ++unplaced;
        pages[place.page].emplace_back(a.page, &a);
        a.page = place.page;
    }
    std::unordered_map<std::string, const Annotation*> byId;
    for (auto& [page, list] : pages) {
        std::stable_sort(list.begin(), list.end(), [](const auto& a, const auto& b) {
            return std::pair{a.first, a.second->order} < std::pair{b.first, b.second->order};
        });
        const bool several = list.front().first != list.back().first;
        std::int64_t order = 0;
        for (auto& [from, a] : list) {
            if (several) a->order = order++;
            byId.emplace(a->id, a);
        }
    }
    for (Annotation& version : stored.pdfVersions) {
        if (const auto owner = byId.find(version.id); owner != byId.end()) {
            version.page = owner->second->page;
            version.order = owner->second->order;
        }
    }
    return stored;
}

// A reply without what it answers cannot be shown or saved as one: it becomes a note.
void freeReplies(std::vector<Annotation>& annotations, std::vector<Annotation>& pdfVersions) {
    std::unordered_set<std::string> ids;
    for (const Annotation& a : annotations) ids.insert(a.id);
    const auto free = [&ids](Annotation& a) {
        if (!a.replyTo.empty() && !ids.contains(a.replyTo)) a.replyTo.clear();
    };
    for (Annotation& a : annotations) free(a);
    for (Annotation& a : pdfVersions) free(a);
}

// Those of a group stand on one page and are named after one of them; one alone is in none.
void mendGroups(std::vector<Annotation>& annotations) {
    std::unordered_map<std::string, std::vector<Annotation*>> groups;
    std::unordered_map<std::string, const Annotation*> byId;
    for (Annotation& a : annotations) {
        byId.emplace(a.id, &a);
        if (!a.group.empty() && a.state != StorageState::locallyHidden) groups[a.group].push_back(&a);
    }
    for (auto& [name, members] : groups) {
        const auto named = std::ranges::find(members, name, &Annotation::id);
        const Annotation* first = named != members.end() ? *named : *std::ranges::min_element(members, {}, &Annotation::order);
        const auto together = std::ranges::count(members, first->page, &Annotation::page);
        for (Annotation* a : members) a->group = together > 1 && a->page == first->page ? first->id : std::string{};
    }
}

// Pairs each old annotation with the one in the new reading that is it. A pair
// is made only when nothing else fits as well: a wrong pair would show one
// annotation's changes on another.
class Matcher final {
public:
    // `own`: Atlas's comments that the PDF did not have. One of the reading with the ID of
    // one of them for its name is that one, whatever it looks like and whoever had its
    // object number before it.
    Matcher(std::vector<const Annotation*> before, const std::vector<Annotation>& now, const std::unordered_map<std::string_view, Kind>& own)
        : before_{std::move(before)}, now_{now}, toNow_(before_.size()), taken_(now.size(), false) {
        for (std::size_t n = 0; n < now.size(); ++n) {
            const auto found = own.find(now[n].pdfName);
            taken_[n] = found != own.end() && sameFamily(found->second, now[n].kind);
        }
    }

    [[nodiscard]] std::vector<std::optional<std::size_t>> run(bool pagesChanged) {
        // The name other programs keep, then the same thing in the same place,
        // then the same object, moved or edited.
        pass([](const Annotation& a, const Annotation& b) { return !a.pdfName.empty() && a.pdfName == b.pdfName && sameFamily(a.kind, b.kind); });
        // Atlas gives its own ID as the name when it changes one that had none.
        pass([](const Annotation& a, const Annotation& b) { return a.pdfName.empty() && a.id == b.pdfName && sameFamily(a.kind, b.kind); });
        pass([](const Annotation& a, const Annotation& b) { return sameLook(a, b) && a.pdfRef == b.pdfRef && a.pdfIndex == b.pdfIndex; });
        pass([](const Annotation& a, const Annotation& b) { return sameLook(a, b); });
        pass([](const Annotation& a, const Annotation& b) { return sameShape(a, b); });
        pass([](const Annotation& a, const Annotation& b) {
            // Object numbers can be given to something else, so other marks must agree too.
            return !a.pdfRef.empty() && a.pdfRef == b.pdfRef && sameFamily(a.kind, b.kind) && a.page == b.page
                   && (a.pdfName.empty() || b.pdfName.empty() || a.pdfName == b.pdfName)
                   && !a.created.empty() && a.created == b.created && a.author == b.author;
        });
        // Another program moved it to another page.
        const auto openBefore = [this](std::size_t b) { return !toNow_[b]; };
        const auto openNow = [this](std::size_t n) { return !taken_[n]; };
        take(sameNames(before_, now_, openBefore, openNow));
        if (pagesChanged) take(sameLooks(before_, now_, openBefore, openNow));
        return toNow_;
    }

private:
    void take(const Pairs& pairs) {
        for (const auto& [b, n] : pairs) {
            toNow_[b] = n;
            taken_[n] = true;
        }
    }

    template <typename Same> void pass(Same&& same) {
        std::vector<std::vector<std::size_t>> candidates(before_.size());
        std::vector<std::size_t> wanted(now_.size(), 0);
        std::map<std::uint32_t, std::vector<std::size_t>> open;
        for (std::size_t n = 0; n < now_.size(); ++n) {
            if (!taken_[n]) open[now_[n].page].push_back(n);
        }
        for (std::size_t b = 0; b < before_.size(); ++b) {
            if (toNow_[b]) continue;
            const auto page = open.find(before_[b]->page);
            if (page == open.end()) continue;
            for (const std::size_t n : page->second) {
                if (!same(*before_[b], now_[n])) continue;
                candidates[b].push_back(n);
                ++wanted[n];
            }
        }
        for (std::size_t b = 0; b < before_.size(); ++b) {
            if (candidates[b].size() != 1 || wanted[candidates[b].front()] != 1) continue;
            toNow_[b] = candidates[b].front();
            taken_[candidates[b].front()] = true;
        }
    }

    std::vector<const Annotation*> before_;
    const std::vector<Annotation>& now_;
    std::vector<std::optional<std::size_t>> toNow_;
    std::vector<bool> taken_;
};

} // namespace

// A note stored before Atlas knew of pictures has no name for its own.
static bool sameText(TextLook a, const TextLook& b) {
    if (a.icon.empty() || b.icon.empty()) a.icon = b.icon;
    return a == b;
}

bool sameLook(const Annotation& a, const Annotation& b) {
    const bool drawnWithLine = a.kind == Kind::ink || a.kind == Kind::line || a.kind == Kind::arrow || a.kind == Kind::rectangle
                               || a.kind == Kind::ellipse || a.kind == Kind::freeText || a.kind == Kind::polygon
                               || a.kind == Kind::polyline;
    return sameShape(a, b) && nearColor(a.color, b.color) && near(a.opacity, b.opacity, 0.01)
           && (!drawnWithLine || near(a.width, b.width, 0.01))
           && (a.fill == 0) == (b.fill == 0) && nearColor(a.fill, b.fill)
           && (a.frame == 0) == (b.frame == 0) && nearColor(a.frame, b.frame) && near(a.cloud, b.cloud, 0.01)
           && a.fromEnd == b.fromEnd && a.toEnd == b.toEnd && sameText(a.text, b.text) && a.locked == b.locked
           && std::ranges::equal(a.dash, b.dash, [](float one, float other) { return near(one, other, 0.01); })
           && (a.kind != Kind::freeText || near(a.fontSize, b.fontSize, 0.01)) && a.contents == b.contents
           && a.author == b.author && a.subject == b.subject
           && a.review.status == b.review.status && a.review.checked == b.review.checked;
}

Resolution resolveConflict(StoredAnnotations stored, std::string_view id, ConflictChoice choice) {
    Resolution result;
    const auto same = [id](const Annotation& a) { return a.id == id; };
    const auto mine = std::find_if(stored.annotations.begin(), stored.annotations.end(), same);
    if (mine == stored.annotations.end() || mine->state != StorageState::conflict) return result;
    const auto pdf = std::find_if(stored.pdfVersions.begin(), stored.pdfVersions.end(), same);
    const bool inPdf = pdf != stored.pdfVersions.end();
    if (choice == ConflictChoice::keepAtlas) {
        if (inPdf) {
            mine->state = StorageState::localOverride;
        } else {
            mine->state = StorageState::localOnly;
            mine->pdfRef.clear();
            mine->pdfIndex.reset();
            mine->pdfName.clear();
        }
    } else if (inPdf) {
        Annotation taken = *pdf;
        taken.order = mine->order;
        taken.hidden = mine->hidden;
        taken.state = StorageState::embedded;
        *mine = std::move(taken);
        stored.pdfVersions.erase(pdf);
    } else {
        stored.annotations.erase(mine);
        freeReplies(stored.annotations, stored.pdfVersions);
        result.dropped = true;
    }
    result.stored = std::move(stored);
    result.ok = true;
    return result;
}

ReconcileResult reconcile(const StoredAnnotations& earlier, const std::vector<Annotation>& reading,
                          const std::function<std::string()>& newId, PageCounts pages) {
    ReconcileResult result;
    const bool pagesChanged = pages.before > 0 && pages.now > 0 && pages.before != pages.now;
    std::optional<StoredAnnotations> moved;
    if (pagesChanged) {
        std::unordered_map<std::string, const Annotation*> versionOf;
        for (const Annotation& version : earlier.pdfVersions) versionOf.emplace(version.id, &version);
        std::vector<const Annotation*> had;
        for (const Annotation& a : earlier.annotations) {
            if (!isFromPdf(a)) continue;
            const auto version = versionOf.find(a.id);
            had.push_back(version == versionOf.end() ? &a : version->second);
        }
        moved = onMovedPages(earlier, PageMoves{had, reading, pages}, result.unplaced);
    }
    const StoredAnnotations& stored = moved ? *moved : earlier;
    std::unordered_map<std::string, const Annotation*> versions;
    for (const Annotation& version : stored.pdfVersions) versions.emplace(version.id, &version);

    std::vector<const Annotation*> mine; // that the PDF had
    std::vector<const Annotation*> asRead;
    std::unordered_map<std::string_view, Kind> own;
    std::map<std::uint32_t, std::int64_t> next; // drawing order for new ones, by page
    for (const Annotation& a : stored.annotations) {
        auto& order = next[a.page];
        order = std::max(order, a.order + 1);
        if (!isFromPdf(a)) {
            own.emplace(a.id, a.kind);
            continue;
        }
        mine.push_back(&a);
        const auto version = versions.find(a.id);
        asRead.push_back(version == versions.end() ? &a : version->second);
    }
    const auto toNow = Matcher{asRead, reading, own}.run(pagesChanged);

    // What the PDF has now, under the ID, order and visibility Atlas knows it by.
    std::vector<bool> known(reading.size(), false);
    std::unordered_map<std::string, std::string> idOf; // by object reference
    const auto follow = [&](const Annotation& current, std::size_t index) {
        known[index] = true;
        if (!reading[index].pdfRef.empty()) idOf.emplace(reading[index].pdfRef, current.id);
        Annotation a = reading[index];
        a.id = current.id;
        a.order = current.order;
        // Shown or hidden as the reader chose, otherwise as the PDF says now.
        a.hidden = current.hidden == current.hiddenInPdf ? a.hiddenInPdf : current.hidden;
        a.state = StorageState::embedded;
        return a;
    };
    const auto conflict = [&](Annotation current, const Annotation* pdf) {
        current.state = StorageState::conflict;
        if (pdf != nullptr) {
            current.pdfRef = pdf->pdfRef;
            current.pdfIndex = pdf->pdfIndex;
            current.pdfName = pdf->pdfName;
            current.hiddenInPdf = pdf->hiddenInPdf;
            current.notDrawn = pdf->notDrawn;
            result.pdfVersions.push_back(*pdf);
        }
        result.annotations.push_back(std::move(current));
        ++result.conflicts;
    };
    // The same comment on the page where the PDF has it now, on top of what is there.
    const auto onPageOf = [&next](Annotation a, const Annotation& pdf) {
        a.page = pdf.page;
        a.order = next[a.page]++;
        return a;
    };

    for (std::size_t i = 0; i < mine.size(); ++i) {
        // Atlas wrote it into the PDF under its own ID. It may be gone because another
        // program deleted it, or because an older copy of the file came back.
        const bool ownInPdf = mine[i]->pdfName == mine[i]->id;
        if (!toNow[i]) {
            if (mine[i]->state == StorageState::locallyHidden || (mine[i]->state == StorageState::embedded && !ownInPdf)) {
                ++result.removed;
            } else {
                conflict(*mine[i], nullptr);
                ++result.left;
            }
            continue;
        }
        ++result.matched;
        const Annotation& there = reading[*toNow[i]];
        const bool otherPage = there.page != mine[i]->page;
        const Annotation current = otherPage ? onPageOf(*mine[i], there) : *mine[i];
        Annotation was = *asRead[i];
        was.page = there.page;
        Annotation pdf = follow(current, *toNow[i]);
        const bool unchanged = sameLook(was, pdf);
        switch (current.state) {
        case StorageState::embedded:
            // An older version than the one Atlas knows: not an edit, an older copy. A status and a
            // tick have dates of their own.
            if (!unchanged && ((!pdf.modified.empty() && pdf.modified < current.modified) || reviewedBefore(pdf.review, current.review))) {
                conflict(current, &pdf);
                break;
            }
            if (!unchanged || otherPage) ++result.updated;
            result.annotations.push_back(std::move(pdf));
            break;
        case StorageState::locallyHidden:
            if (unchanged) {
                Annotation deleted = pdf;
                deleted.state = StorageState::locallyHidden;
                result.annotations.push_back(std::move(deleted));
                result.pdfVersions.push_back(std::move(pdf));
            } else {
                ++result.returned;
                result.annotations.push_back(std::move(pdf));
            }
            break;
        case StorageState::localOverride:
        case StorageState::conflict:
            if (sameLook(current, pdf) && current.group == was.group) {
                result.annotations.push_back(std::move(pdf)); // both say the same now
            } else if ((unchanged || sameLook(current, pdf)) && current.state == StorageState::localOverride) {
                Annotation changed = current;
                changed.pdfRef = pdf.pdfRef;
                changed.pdfIndex = pdf.pdfIndex;
                changed.pdfName = pdf.pdfName;
                changed.hiddenInPdf = pdf.hiddenInPdf;
                changed.notDrawn = pdf.notDrawn;
                result.annotations.push_back(std::move(changed));
                result.pdfVersions.push_back(std::move(pdf));
            } else {
                conflict(current, &pdf);
            }
            break;
        case StorageState::localOnly:
        case StorageState::pendingEmbed: break; // never from the PDF
        }
    }

    // Atlas's own. One may be in the PDF already, under its ID, when Atlas was
    // stopped after writing the PDF and before noting that it had.
    std::unordered_map<std::string, std::size_t> written;
    for (std::size_t i = 0; i < reading.size(); ++i) {
        if (!known[i] && !reading[i].pdfName.empty()) written.emplace(reading[i].pdfName, i);
    }
    for (const Annotation& a : stored.annotations) {
        if (isFromPdf(a)) continue;
        const auto found = written.find(a.id);
        if (found == written.end() || known[found->second] || !sameFamily(reading[found->second].kind, a.kind)) {
            result.annotations.push_back(a);
            continue;
        }
        const Annotation& there = reading[found->second];
        const Annotation current = there.page == a.page ? a : onPageOf(a, there);
        Annotation pdf = follow(current, found->second);
        if (sameLook(current, pdf)) result.annotations.push_back(std::move(pdf));
        else conflict(current, &pdf);
    }
    for (std::size_t i = 0; i < reading.size(); ++i) {
        if (known[i]) continue;
        Annotation a = reading[i];
        a.id = newId();
        a.order = next[a.page]++;
        a.state = StorageState::embedded;
        if (!a.pdfRef.empty()) idOf.emplace(a.pdfRef, a.id);
        result.annotations.push_back(std::move(a));
        ++result.added;
    }

    // A reading names what a reply answers by its object reference.
    const auto nameParent = [&idOf](Annotation& a) {
        if (!isObjectRef(a.replyTo)) return;
        const auto parent = idOf.find(a.replyTo);
        if (parent != idOf.end() && parent->second != a.id) {
            a.replyTo = parent->second;
        } else {
            a.replyTo.clear(); // it answers something Atlas does not list
            a.editable = false;
        }
    };
    for (Annotation& a : result.annotations) nameParent(a);
    for (Annotation& a : result.pdfVersions) nameParent(a);
    freeReplies(result.annotations, result.pdfVersions);
    const auto nameGroup = [&idOf](Annotation& a) {
        if (!isObjectRef(a.group)) return;
        const auto first = idOf.find(a.group);
        a.group = first == idOf.end() ? std::string{} : first->second;
    };
    for (Annotation& a : result.annotations) nameGroup(a);
    for (Annotation& a : result.pdfVersions) nameGroup(a);
    mendGroups(result.annotations);
    // One that was only put into a group or taken out is in the PDF that way by now.
    std::unordered_map<std::string, Annotation*> changes;
    for (Annotation& a : result.annotations) if (a.state == StorageState::localOverride) changes.emplace(a.id, &a);
    std::erase_if(result.pdfVersions, [&changes](const Annotation& version) {
        const auto change = changes.find(version.id);
        if (change == changes.end() || change->second->group != version.group || !sameLook(*change->second, version)) return false;
        *change->second = version;
        return true;
    });
    // Atlas's own reply goes with the comment it answers when that is on another page.
    std::unordered_map<std::string, std::uint32_t> pageOf;
    for (const Annotation& a : result.annotations) pageOf.emplace(a.id, a.page);
    bool more = true;
    for (std::size_t depth = 0; more && depth < pageOf.size(); ++depth) { // a reply can answer a reply
        more = false;
        for (Annotation& a : result.annotations) {
            if (isFromPdf(a) || a.replyTo.empty() || pageOf.at(a.replyTo) == a.page) continue;
            a.page = pageOf.at(a.replyTo);
            a.order = next[a.page]++;
            pageOf[a.id] = a.page;
            more = true;
        }
    }
    return result;
}

} // namespace atlas::annotations
