#pragma once

// The order in which a reader meets the comments of a book: page by page, line
// by line, and inside a line the way its words run.

#include "core/annotations/Annotation.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace atlas::annotations {

using PageDirection = std::function<bool(std::uint32_t page)>; // true: right to left

// Replies follow what they answer; one whose parent is not in the list stands alone.
[[nodiscard]] std::vector<const Annotation*> inReadingOrder(std::vector<const Annotation*> comments, const PageDirection& rightToLeft);

} // namespace atlas::annotations
