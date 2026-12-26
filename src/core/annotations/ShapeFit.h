#pragma once

// A rough shape drawn by hand, made tidy: a line, a rectangle, an ellipse or a polygon
// of three to six corners. Pure geometry; the page view asks when the pen is held still.

#include "core/annotations/Annotation.h"
#include "core/annotations/InkGeometry.h"

#include <optional>

namespace atlas::annotations {

// The last stroke of `ink` as a tidy shape with its colour, width and opacity, or nothing
// when it looks like none of them (writing, a tick, a scribble).
[[nodiscard]] std::optional<Annotation> tidied(const Annotation& ink, PageSize page);

} // namespace atlas::annotations
