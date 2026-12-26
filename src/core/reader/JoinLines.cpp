#include "core/reader/JoinLines.h"

#include "core/reader/TextSearch.h"

#include <algorithm>
#include <vector>

namespace atlas::reader {
namespace {

constexpr std::u16string_view kBlank = u" \t\r\u00A0";
constexpr std::u16string_view kDivided = u"\u0002\u00AD\uFFFE"; // what PDF engines leave where a word was divided

std::u16string_view trimmed(std::u16string_view line) {
    const auto first = line.find_first_not_of(kBlank);
    return first == line.npos ? std::u16string_view{} : line.substr(first, line.find_last_not_of(kBlank) - first + 1);
}

bool endsSentence(std::u16string_view line) {
    const auto last = line.find_last_not_of(u"\"')]\u2019\u201D\u00BB\uFD3E\uFD3F ");
    return last != line.npos && std::u16string_view{u".!?:\u061F\u06D4\u2026"}.find(line[last]) != std::u16string_view::npos;
}

} // namespace

std::u16string joinLines(std::u16string_view text) {
    std::vector<std::u16string_view> lines;
    std::size_t longest = 0;
    for (std::size_t from = 0; from <= text.size();) {
        const std::size_t to = std::min(text.find(u'\n', from), text.size());
        lines.push_back(trimmed(text.substr(from, to - from)));
        longest = std::max(longest, lines.back().size());
        from = to + 1;
    }
    std::u16string out;
    bool paragraphEnds = false;
    std::u16string_view before;
    for (const std::u16string_view line : lines) {
        if (line.empty()) {
            paragraphEnds = !out.empty();
            continue;
        }
        if (paragraphEnds) {
            out += u'\n';
        } else if (!before.empty()) {
            if (kDivided.find(before.back()) != kDivided.npos) out.pop_back();
            else if (before.back() != u'-' || before.size() < 2 || !isWordCharacter(before[before.size() - 2])) out += u' ';
        }
        out += line;
        before = line;
        // The last line of a paragraph is short and ends a sentence.
        paragraphEnds = endsSentence(line) && line.size() * 5 < longest * 4;
    }
    return out;
}

} // namespace atlas::reader
