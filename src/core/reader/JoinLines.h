#pragma once

// Copied text without the line breaks of the printed page: the lines of a
// paragraph become one, a word divided at a line's end becomes whole.

#include <string>
#include <string_view>

namespace atlas::reader {

[[nodiscard]] std::u16string joinLines(std::u16string_view text);

} // namespace atlas::reader
