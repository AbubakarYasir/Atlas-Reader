#include "core/annotations/AnnotationReconcile.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <unordered_map>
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

bool sameShape(const Annotation& a, const Annotation& b) {
    if (a.kind != b.kind || a.page != b.page || a.strokes.size() != b.strokes.size() || a.quads.size() != b.quads.size()
        || !near(a.rect, b.rect) || !near(a.from, b.from) || !near(a.to, b.to)) {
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

// Pairs each old annotation with the one in the new reading that is it. A pair
// is made only when nothing else fits as well: a wrong pair would show one
// annotation's changes on another.
class Matcher final {
public:
    Matcher(std::vector<const Annotation*> before, const std::vector<Annotation>& now)
        : before_{std::move(before)}, now_{now}, toNow_(before_.size()), taken_(now.size(), false) {}

    [[nodiscard]] std::vector<std::optional<std::size_t>> run() {
        // The name other programs keep, then the same thing in the same place,
        // then the same object, moved or edited.
        pass([](const Annotation& a, const Annotation& b) { return !a.pdfName.empty() && a.pdfName == b.pdfName && a.kind == b.kind; });
        // Atlas gives its own ID as the name when it changes one that had none.
        pass([](const Annotation& a, const Annotation& b) { return a.pdfName.empty() && a.id == b.pdfName && a.kind == b.kind; });
        pass([](const Annotation& a, const Annotation& b) { return sameLook(a, b) && a.pdfRef == b.pdfRef && a.pdfIndex == b.pdfIndex; });
        pass([](const Annotation& a, const Annotation& b) { return sameLook(a, b); });
        pass([](const Annotation& a, const Annotation& b) { return sameShape(a, b); });
        pass([](const Annotation& a, const Annotation& b) {
            // Object numbers can be given to something else, so other marks must agree too.
            return !a.pdfRef.empty() && a.pdfRef == b.pdfRef && a.kind == b.kind && a.page == b.page
                   && !a.created.empty() && a.created == b.created && a.author == b.author;
        });
        return toNow_;
    }

private:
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

bool sameLook(const Annotation& a, const Annotation& b) {
    const bool drawnWithLine = a.kind == Kind::ink || a.kind == Kind::line || a.kind == Kind::arrow || a.kind == Kind::rectangle
                               || a.kind == Kind::ellipse || a.kind == Kind::freeText;
    return sameShape(a, b) && nearColor(a.color, b.color) && near(a.opacity, b.opacity, 0.01)
           && (!drawnWithLine || near(a.width, b.width, 0.01))
           && (a.kind != Kind::freeText || near(a.fontSize, b.fontSize, 0.01)) && a.contents == b.contents
           && a.author == b.author;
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
        result.dropped = true;
    }
    result.stored = std::move(stored);
    result.ok = true;
    return result;
}

ReconcileResult reconcile(const StoredAnnotations& stored, const std::vector<Annotation>& reading,
                          const std::function<std::string()>& newId) {
    ReconcileResult result;
    std::unordered_map<std::string, const Annotation*> versions;
    for (const Annotation& version : stored.pdfVersions) versions.emplace(version.id, &version);

    std::vector<const Annotation*> mine; // that the PDF had
    std::vector<const Annotation*> asRead;
    std::map<std::uint32_t, std::int64_t> next; // drawing order for new ones, by page
    for (const Annotation& a : stored.annotations) {
        auto& order = next[a.page];
        order = std::max(order, a.order + 1);
        if (!isFromPdf(a)) continue;
        mine.push_back(&a);
        const auto version = versions.find(a.id);
        asRead.push_back(version == versions.end() ? &a : version->second);
    }
    const auto toNow = Matcher{asRead, reading}.run();

    // What the PDF has now, under the ID, order and visibility Atlas knows it by.
    std::vector<bool> known(reading.size(), false);
    const auto follow = [&](const Annotation& current, std::size_t index) {
        known[index] = true;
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

    for (std::size_t i = 0; i < mine.size(); ++i) {
        const Annotation& current = *mine[i];
        if (!toNow[i]) {
            if (current.state == StorageState::embedded || current.state == StorageState::locallyHidden) ++result.removed;
            else conflict(current, nullptr); // the reader's changes to something that is gone
            continue;
        }
        ++result.matched;
        Annotation pdf = follow(current, *toNow[i]);
        const bool unchanged = sameLook(*asRead[i], pdf);
        switch (current.state) {
        case StorageState::embedded:
            if (!unchanged) ++result.updated;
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
            if (sameLook(current, pdf)) {
                result.annotations.push_back(std::move(pdf)); // both say the same now
            } else if (unchanged && current.state == StorageState::localOverride) {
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
        if (found == written.end() || reading[found->second].page != a.page || reading[found->second].kind != a.kind) {
            result.annotations.push_back(a);
            continue;
        }
        Annotation pdf = follow(a, found->second);
        if (sameLook(a, pdf)) result.annotations.push_back(std::move(pdf));
        else conflict(a, &pdf);
    }
    for (std::size_t i = 0; i < reading.size(); ++i) {
        if (known[i]) continue;
        Annotation a = reading[i];
        a.id = newId();
        a.order = next[a.page]++;
        a.state = StorageState::embedded;
        result.annotations.push_back(std::move(a));
        ++result.added;
    }

    // A reading names what a reply answers by its object reference.
    std::unordered_map<std::string, std::string> idOf;
    for (const Annotation& a : result.annotations) {
        if (!a.pdfRef.empty()) idOf.emplace(a.pdfRef, a.id);
    }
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
    return result;
}

} // namespace atlas::annotations
