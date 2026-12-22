#pragma once

// N6.3: who draws what on a page (pure C++). The PDF engine draws the PDF's own
// annotations, so a book looks in Atlas as it does everywhere else. Atlas draws
// its own, and the ones changed since the PDF was saved; under those the page is
// shown without the engine's version.

#include "core/annotations/AnnotationEditor.h"

#include <vector>

namespace atlas::annotations {

struct PagePaint final {
    std::vector<Annotation> draw; // by Atlas, lowest first
    std::vector<Rect> mask;       // shown without the PDF's annotations
    std::vector<Rect> keep;       // inside a mask, still with them: ones only the PDF engine can draw
    [[nodiscard]] bool empty() const noexcept { return draw.empty() && mask.empty(); }
    // The page itself (what lies under Atlas's drawing) is the same.
    [[nodiscard]] bool samePage(const PagePaint& other) const { return mask == other.mask && keep == other.keep; }
};

// `size` is the displayed page in points.
[[nodiscard]] PagePaint planPagePaint(const AnnotationEditor& editor, std::uint32_t page, PageSize size,
                                      bool showAll = true); // false: comments are hidden for now

// The area an annotation's drawing can reach: line width, arrow head, the
// rounded ends some programs give a highlight, and a little for smooth edges.
[[nodiscard]] Rect paintedArea(const Annotation& annotation, PageSize size);
[[nodiscard]] bool overlap(const Rect& a, const Rect& b) noexcept;

} // namespace atlas::annotations
