#pragma once

// N6.2: an annotation's geometry as bytes for the profile database (pure C++).
// Coordinates come back bit for bit, so an annotation put back the way the PDF
// has it still compares equal after a restart. The format is versioned and
// little-endian; anything damaged, cut short or oversized is refused.

#include "core/annotations/Annotation.h"

#include <string>
#include <string_view>

namespace atlas::annotations {

// Strokes with pressure, quads, rect, from and to.
[[nodiscard]] std::string encodeGeometry(const Annotation& annotation);
// False, and `annotation` keeps what it had, when the bytes are not valid.
[[nodiscard]] bool decodeGeometry(std::string_view bytes, Annotation& annotation);

} // namespace atlas::annotations
