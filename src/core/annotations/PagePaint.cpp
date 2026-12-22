#include "core/annotations/PagePaint.h"

#include <algorithm>
#include <cmath>

namespace atlas::annotations {

bool overlap(const Rect& a, const Rect& b) noexcept {
    return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}

Rect paintedArea(const Annotation& a, PageSize size) {
    Rect r = bounds(a);
    double reach = 2.0;
    if (followsWords(a.kind)) {
        double tallest = 0;
        for (const Quad& q : a.quads) {
            tallest = std::max(tallest, std::max(std::abs(q.bottomLeft.x - q.topLeft.x) * size.width,
                                                 std::abs(q.bottomLeft.y - q.topLeft.y) * size.height));
        }
        reach += tallest * 0.35; // a wavy line hangs below its words
    } else {
        reach += hasEnds(a.kind) || isCallout(a) ? 1.0 + lineEndSize(a.width) + a.width : a.width / 2.0;
        reach += cloudReach(a);
    }
    r.left -= reach / size.width;
    r.right += reach / size.width;
    r.top -= reach / size.height;
    r.bottom += reach / size.height;
    return r;
}

PagePaint planPagePaint(const AnnotationEditor& editor, std::uint32_t page, PageSize size, bool showAll) {
    PagePaint plan;
    if (!isUsable(size)) return plan;
    std::vector<const Annotation*> untouched; // still drawn by the PDF engine
    std::vector<const Annotation*> own;
    for (const Annotation* a : editor.onPageWithDeleted(page)) {
        if (!a->replyTo.empty() && a->state != StorageState::locallyHidden) continue; // only listed
        const bool shown = showAll && !a->hidden && a->state != StorageState::locallyHidden;
        const Annotation* pdf = editor.pdfVersion(a->id);
        if (pdf == nullptr) pdf = a;
        const bool engineDraws = isFromPdf(*a) && !pdf->hiddenInPdf && !pdf->notDrawn;
        if (engineDraws && shown && a->state == StorageState::embedded) {
            untouched.push_back(a);
            continue;
        }
        if (engineDraws) plan.mask.push_back(paintedArea(*pdf, size));
        if (shown) own.push_back(a);
    }
    // What a mask cuts into has to be drawn by Atlas too, which masks it whole.
    for (std::size_t m = 0; m < plan.mask.size(); ++m) {
        for (auto it = untouched.begin(); it != untouched.end();) {
            const Rect area = paintedArea(**it, size);
            if (!(*it)->editable || !overlap(area, plan.mask[m])) {
                ++it;
                continue;
            }
            plan.mask.push_back(area);
            own.push_back(*it);
            it = untouched.erase(it);
        }
    }
    for (const Annotation* a : untouched) { // read-only ones are left here
        const Rect area = bounds(*a);
        if (std::any_of(plan.mask.begin(), plan.mask.end(), [&](const Rect& m) { return overlap(area, m); })) {
            plan.keep.push_back(area);
        }
    }
    std::sort(own.begin(), own.end(), [](const Annotation* a, const Annotation* b) { return a->order < b->order; });
    plan.draw.reserve(own.size());
    for (const Annotation* a : own) plan.draw.push_back(*a);
    return plan;
}

} // namespace atlas::annotations
