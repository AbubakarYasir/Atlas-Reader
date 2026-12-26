#pragma once

// The order in which a reader meets the comments of a book: page by page, line
// by line, and inside a line the way its words run.

#include "core/annotations/Annotation.h"

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace atlas::annotations {

using PageDirection = std::function<bool(std::uint32_t page)>; // true: right to left

// Replies follow what they answer; one whose parent is not in the list stands alone.
[[nodiscard]] std::vector<const Annotation*> inReadingOrder(std::vector<const Annotation*> comments, const PageDirection& rightToLeft);

// What was answered to each comment, by its ID.
using Answers = std::unordered_map<std::string, std::vector<const Annotation*>>;
[[nodiscard]] Answers answersIn(std::span<const Annotation* const> comments);

struct Answer final {
    const Annotation* reply{};
    int depth{}; // 0: to the comment itself
};
// The whole talk about one: every answer under what it answers, the oldest first.
[[nodiscard]] std::vector<Answer> talkUnder(const std::string& id, const Answers& answers);

} // namespace atlas::annotations
