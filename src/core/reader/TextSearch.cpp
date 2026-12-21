#include "core/reader/TextSearch.h"

#include "core/reader/ArabicForms.h"

#include <algorithm>
#include <iterator>

namespace atlas::reader {

namespace {

bool ignorable(char16_t c) noexcept {
    return (c >= 0x064B && c <= 0x065F) // Arabic harakat
           || c == 0x0670                // superscript alef
           || (c >= 0x06D6 && c <= 0x06ED) // Quranic annotation marks
           || c == 0x0640                // tatweel
           || c == 0x200C || c == 0x200D // zero-width (non-)joiner
           || c == 0x00AD;               // soft hyphen
}

// Many PDFs store Arabic as shaped glyphs (presentation forms): one glyph can
// be a letter, a ligature or a whole word such as U+FDF2. Null: not such a glyph.
const ArabicForm* presentationForm(char16_t c) noexcept {
    if (c < 0xFB50 || c > 0xFEFC || (c > 0xFDFF && c < 0xFE70)) return nullptr;
    const auto* found = std::lower_bound(std::begin(kArabicForms), std::end(kArabicForms), c,
                                         [](const ArabicForm& form, char16_t value) { return form.form < value; });
    return found != std::end(kArabicForms) && found->form == c ? found : nullptr;
}

char16_t foldLetter(char16_t c, bool matchCase) noexcept {
    switch (c) {
    case 0x0622: case 0x0623: case 0x0625: case 0x0671: return 0x0627; // alef forms → alef
    case 0x0649: case 0x06CC: case 0x0626: return 0x064A;              // yeh forms → yeh
    case 0x0643: return 0x06A9;                                        // Arabic kaf → keheh
    case 0x0629: case 0x06C1: case 0x06BE: case 0x06D5:
    case 0x06C0: case 0x06C2: return 0x0647;                           // teh marbuta / heh forms → heh
    case 0x06D3: return 0x06D2;                                        // barree yeh with hamza → barree yeh
    case 0x0624: return 0x0648;                                        // waw with hamza → waw
    default: break;
    }
    if (!matchCase) {
        if (c >= u'A' && c <= u'Z') return static_cast<char16_t>(c + 32);
        if ((c >= 0x00C0 && c <= 0x00DE) && c != 0x00D7) return static_cast<char16_t>(c + 32);
    }
    return c;
}

} // namespace

bool isWordCharacter(char16_t c) noexcept {
    if (c <= 0x7F) {
        return (c >= u'0' && c <= u'9') || (c >= u'A' && c <= u'Z') || (c >= u'a' && c <= u'z') || c == u'_';
    }
    switch (c) {
    case 0x00A0: case 0x00AB: case 0x00BB: case 0x060C: case 0x061B: case 0x061F: case 0x06D4:
    case 0x2013: case 0x2014: case 0x2018: case 0x2019: case 0x201C: case 0x201D: case 0x2026:
    case 0x3000: case 0x3001: case 0x3002: case 0xFD3E: case 0xFD3F:
        return false;
    default:
        return !(c >= 0x2000 && c <= 0x206F); // general punctuation and spaces
    }
}

NormalizedText normalizeForSearch(std::u16string_view text, const SearchOptions& options) {
    NormalizedText out;
    out.text.reserve(text.size());
    out.source.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char16_t c = text[i];
        if (ignorable(c)) continue;
        const auto* form = presentationForm(c);
        for (const char16_t letter : form != nullptr ? form->letters : std::u16string_view{&c, 1}) {
            out.text.push_back(foldLetter(letter, options.matchCase));
            out.source.push_back(i);
        }
    }
    return out;
}

std::vector<TextMatch> findMatches(std::u16string_view haystack, std::u16string_view query,
                                   const SearchOptions& options) {
    std::vector<TextMatch> matches;
    const NormalizedText hay = normalizeForSearch(haystack, options);
    const NormalizedText needle = normalizeForSearch(query, options);
    if (needle.text.empty() || hay.text.size() < needle.text.size()) return matches;
    std::size_t from = 0;
    while (from + needle.text.size() <= hay.text.size()) {
        const std::size_t at = hay.text.find(needle.text, from);
        if (at == std::u16string::npos) break;
        const std::size_t end = at + needle.text.size(); // exclusive, normalized
        bool accept = true;
        if (options.wholeWords) {
            const bool before = at > 0 && isWordCharacter(hay.text[at - 1]);
            const bool after = end < hay.text.size() && isWordCharacter(hay.text[end]);
            accept = !before && !after;
        }
        if (accept) {
            const std::size_t start = hay.source[at];
            // Include trailing ignorable marks (diacritics) of the last letter.
            std::size_t stop = hay.source[end - 1] + 1;
            while (stop < haystack.size() && ignorable(haystack[stop])) ++stop;
            matches.push_back({start, stop - start});
        }
        from = at + 1;
    }
    return matches;
}

std::size_t countWords(std::u16string_view text) noexcept {
    std::size_t words = 0;
    bool inWord = false;
    for (const char16_t c : text) {
        const bool word = isWordCharacter(c) && c != u' ' && c != u'\n' && c != u'\t' && c != u'\r';
        if (word && !inWord) ++words;
        inWord = word || (inWord && ignorable(c));
    }
    return words;
}

} // namespace atlas::reader
