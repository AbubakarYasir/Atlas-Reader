#include "core/reader/TextCaret.h"

#include <algorithm>

namespace atlas::reader {
namespace {

bool lineEnd(char16_t c) noexcept { return c == u'\n' || c == u'\r'; }

bool space(char16_t c) noexcept { return c == u' ' || c == u'\t' || c == 0x00A0 || (c >= 0x2000 && c <= 0x200A) || lineEnd(c); }

// Has no width of its own: vowel marks, joiners, direction marks, the second half of a pair.
bool rider(char16_t c) noexcept {
    return (c >= 0x0300 && c <= 0x036F) || (c >= 0x0610 && c <= 0x061A) || (c >= 0x064B && c <= 0x065F) || c == 0x0670 ||
           (c >= 0x06D6 && c <= 0x06DC) || (c >= 0x06DF && c <= 0x06E4) || c == 0x06E7 || c == 0x06E8 || (c >= 0x06EA && c <= 0x06ED) ||
           (c >= 0x08D3 && c <= 0x08FF) || (c >= 0x200B && c <= 0x200F) || (c >= 0x202A && c <= 0x202E) || (c >= 0x2060 && c <= 0x2069) ||
           (c >= 0xFE00 && c <= 0xFE0F) || (c >= 0xFE20 && c <= 0xFE2F) || (c >= 0xDC00 && c <= 0xDFFF);
}

enum class Way { none, left, right };

bool number(char16_t c) noexcept { return (c >= u'0' && c <= u'9') || (c >= 0x0660 && c <= 0x0669) || (c >= 0x06F0 && c <= 0x06F9); }

Way way(char16_t c) noexcept {
    if (number(c)) return Way::right;
    if ((c >= 0x0590 && c <= 0x08FF) || (c >= 0xFB1D && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFE)) return Way::left;
    return isWordCharacter(c) && !space(c) && !rider(c) ? Way::right : Way::none;
}

} // namespace

TextMatch lineAt(std::u16string_view text, std::size_t index) noexcept {
    index = std::min(index, text.size());
    std::size_t start = index;
    std::size_t stop = index;
    while (start > 0 && !lineEnd(text[start - 1])) --start;
    while (stop < text.size() && !lineEnd(text[stop])) ++stop;
    return {start, stop - start};
}

bool rightToLeftAt(std::u16string_view text, std::size_t index) noexcept {
    const auto line = lineAt(text, index);
    const std::size_t stop = line.start + line.length;
    if (index < stop) {
        if (const Way w = way(text[index]); w != Way::none) return w == Way::left;
    }
    for (std::size_t i = std::min(index, stop); i > line.start; --i) {
        if (const Way w = way(text[i - 1]); w != Way::none) return w == Way::left;
    }
    for (std::size_t i = std::min(index, stop); i < stop; ++i) {
        if (const Way w = way(text[i]); w != Way::none) return w == Way::left;
    }
    return false;
}

bool rightToLeftLine(std::u16string_view text, std::size_t index) noexcept {
    const auto line = lineAt(text, index);
    std::size_t left = 0;
    std::size_t right = 0;
    for (const char16_t c : text.substr(line.start, line.length)) {
        if (number(c)) continue;
        const Way w = way(c);
        left += w == Way::left ? 1 : 0;
        right += w == Way::right ? 1 : 0;
    }
    return left > right;
}

std::size_t nextLetter(std::u16string_view text, std::size_t index) noexcept {
    if (index >= text.size()) return text.size();
    if (lineEnd(text[index])) {
        while (index < text.size() && lineEnd(text[index])) ++index;
        return index;
    }
    ++index;
    while (index < text.size() && rider(text[index])) ++index;
    return index;
}

std::size_t previousLetter(std::u16string_view text, std::size_t index) noexcept {
    index = std::min(index, text.size());
    if (index == 0) return 0;
    if (lineEnd(text[index - 1])) {
        while (index > 0 && lineEnd(text[index - 1])) --index;
        return index;
    }
    --index;
    while (index > 0 && rider(text[index]) && !lineEnd(text[index - 1])) --index;
    return index;
}

std::size_t nextWord(std::u16string_view text, std::size_t index) noexcept {
    if (index >= text.size()) return text.size();
    if (const auto word = wordAt(text, index); word.length > 0) index = word.start + word.length;
    while (index < text.size() && space(text[index])) ++index;
    return index;
}

std::size_t previousWord(std::u16string_view text, std::size_t index) noexcept {
    index = std::min(index, text.size());
    while (index > 0 && space(text[index - 1])) --index;
    if (index == 0) return 0;
    const auto word = wordAt(text, index - 1);
    return word.length > 0 ? word.start : index - 1;
}

} // namespace atlas::reader
