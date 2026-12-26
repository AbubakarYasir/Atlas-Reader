#pragma once

// Where a text caret stands in the text of a page, and where a key takes it. Text is
// what the PDF engine gives: UTF-16 with a line end after each line.

#include "core/reader/TextSearch.h"

#include <cstddef>
#include <string_view>

namespace atlas::reader {

// Between two letters: before `letter`, counted from the start of the page.
struct TextSpot final {
    int page{-1};
    int letter{};
    [[nodiscard]] bool valid() const noexcept { return page >= 0; }
    friend auto operator<=>(const TextSpot&, const TextSpot&) = default;
};

enum class TextUnit { letter, word, line, page };
enum class CaretMove { left, right, wordLeft, wordRight, up, down, lineStart, lineEnd, bookStart, bookEnd };

// The line a place is on, without its line end.
[[nodiscard]] TextMatch lineAt(std::u16string_view text, std::size_t index) noexcept;
// Whether the text around a place runs from right to left. Numbers never do.
[[nodiscard]] bool rightToLeftAt(std::u16string_view text, std::size_t index) noexcept;
// Whether the line a place is on runs from right to left: most of its letters do. The arrow
// keys go by this one, or a number in an Arabic line would send them back.
[[nodiscard]] bool rightToLeftLine(std::u16string_view text, std::size_t index) noexcept;
// One letter on or back. Vowel marks go with their letter; a line end counts as one.
// The start or the end of the text when there is no more.
[[nodiscard]] std::size_t nextLetter(std::u16string_view text, std::size_t index) noexcept;
[[nodiscard]] std::size_t previousLetter(std::u16string_view text, std::size_t index) noexcept;
// The start of the next word, or of this or the previous one.
[[nodiscard]] std::size_t nextWord(std::u16string_view text, std::size_t index) noexcept;
[[nodiscard]] std::size_t previousWord(std::u16string_view text, std::size_t index) noexcept;

} // namespace atlas::reader
