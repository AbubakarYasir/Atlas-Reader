#include "core/reader/TextSearch.h"

#include "core/reader/ArabicForms.h"
#include "core/reader/LatinForms.h"

#include <algorithm>
#include <iterator>

namespace atlas::reader {

namespace {

// Nothing of its own to see, whatever is asked for.
bool unseen(char16_t c) noexcept {
    return c == 0x0640                    // tatweel
           || (c >= 0x200B && c <= 0x200F) // zero-width (non-)joiner, direction marks
           || (c >= 0x202A && c <= 0x202E) || (c >= 0x2060 && c <= 0x2069) || c == 0x061C || c == 0xFEFF
           || c == 0x00AD                // soft hyphen
           || c == 0x0002 || c == 0xFFFE; // PDFium: a word divided at the end of a line
}

// Marks written on a letter, and the signs of honour written as one.
bool mark(char16_t c) noexcept {
    return (c >= 0x064B && c <= 0x065F) // Arabic harakat
           || c == 0x0670                // superscript alef
           || (c >= 0x0610 && c <= 0x061A) || (c >= 0xFD40 && c <= 0xFD4F) || c == 0xFDCF || (c >= 0xFDFE && c <= 0xFDFF)
           || (c >= 0x06D6 && c <= 0x06ED) || (c >= 0x08D3 && c <= 0x08FF) // Quranic annotation marks
           || (c >= 0x0300 && c <= 0x036F); // Latin accents written on their own
}

bool ignorable(char16_t c) noexcept { return unseen(c) || mark(c); }

// Ayn and hamza in transliteration, and what is typed for them: Shu\u02BFab, Shu'ab, Shuab.
bool apostrophe(char16_t c) noexcept {
    return c == u'\'' || c == u'`' || c == 0x2018 || c == 0x2019 || (c >= 0x02BB && c <= 0x02BF);
}

// The letters that printers join into one sign.
std::u16string_view ligature(char16_t c) noexcept {
    constexpr std::u16string_view joined[] = {u"ff", u"fi", u"fl", u"ffi", u"ffl", u"st", u"st"};
    return c >= 0xFB00 && c <= 0xFB06 ? joined[c - 0xFB00] : std::u16string_view{};
}

char16_t withoutAccent(char16_t c) noexcept {
    if (c < 0x00C0 || (c > 0x024F && c < 0x1E00) || c > 0x1EFF) return c;
    const auto* found = std::lower_bound(std::begin(kLatinLetters), std::end(kLatinLetters), c,
                                         [](const LatinLetter& row, char16_t value) { return row.letter < value; });
    return found != std::end(kLatinLetters) && found->letter == c ? found->plain : c;
}

// Many PDFs store Arabic as shaped glyphs (presentation forms): one glyph can
// be a letter, a ligature or a whole word such as U+FDF2. Null: not such a glyph.
const ArabicForm* presentationForm(char16_t c) noexcept {
    if (c < 0xFB50 || c > 0xFEFC || (c > 0xFDFF && c < 0xFE70)) return nullptr;
    const auto* found = std::lower_bound(std::begin(kArabicForms), std::end(kArabicForms), c,
                                         [](const ArabicForm& form, char16_t value) { return form.form < value; });
    return found != std::end(kArabicForms) && found->form == c ? found : nullptr;
}

// Latin with its marks (also the dotted letters of Arabic transliteration), Greek and Cyrillic.
char16_t lowerCase(char16_t c) noexcept {
    const auto shifted = [c](int by) { return static_cast<char16_t>(c + by); };
    const auto evenIsCapital = [&] { return c % 2 == 0 ? shifted(1) : c; };
    const auto oddIsCapital = [&] { return c % 2 == 1 ? shifted(1) : c; };
    if (c <= 0x7F) return c >= u'A' && c <= u'Z' ? shifted(32) : c;
    if (c <= 0xFF) return c >= 0x00C0 && c <= 0x00DE && c != 0x00D7 ? shifted(32) : c;
    if (c == 0x0130) return u'i';
    if (c == 0x0178) return 0x00FF;
    if ((c >= 0x0100 && c <= 0x0137) || (c >= 0x014A && c <= 0x0177) || (c >= 0x1E00 && c <= 0x1E95) || (c >= 0x1EA0 && c <= 0x1EFF)) return evenIsCapital();
    if ((c >= 0x0139 && c <= 0x0148) || (c >= 0x0179 && c <= 0x017E)) return oddIsCapital();
    if (c >= 0x0391 && c <= 0x03A9 && c != 0x03A2) return shifted(32);
    if (c >= 0x0410 && c <= 0x042F) return shifted(32);
    if (c >= 0x0400 && c <= 0x040F) return shifted(80);
    return c;
}

char16_t foldLetter(char16_t c, const SearchOptions& options) noexcept {
    if (c >= 0x0660 && c <= 0x0669) return static_cast<char16_t>(u'0' + (c - 0x0660));
    if (c >= 0x06F0 && c <= 0x06F9) return static_cast<char16_t>(u'0' + (c - 0x06F0));
    switch (c) { // one letter on two keyboards
    case 0x06CC: return 0x064A;              // Farsi yeh → yeh
    case 0x0643: return 0x06A9;              // Arabic kaf → keheh
    case 0x06C1: case 0x06D5: return 0x0647; // heh forms → heh
    default: break;
    }
    if (options.matchDiacritics) return options.matchCase ? c : lowerCase(c);
    c = withoutAccent(c);
    switch (c) {
    case 0x0622: case 0x0623: case 0x0625: case 0x0671: return 0x0627; // alef forms → alef
    case 0x0649: case 0x0626: return 0x064A;                           // yeh forms → yeh
    case 0x0629: case 0x06BE: case 0x06C0: case 0x06C2: return 0x0647; // teh marbuta / heh forms → heh
    case 0x06D3: return 0x06D2;                                        // barree yeh with hamza → barree yeh
    case 0x0624: return 0x0648;                                        // waw with hamza → waw
    default: break;
    }
    return options.matchCase ? c : lowerCase(c);
}

// PDF text breaks a phrase at the end of a line, sometimes with several characters.
bool isSpace(char16_t c) noexcept {
    return c == u' ' || (c >= 0x0009 && c <= 0x000D) || c == 0x00A0 || (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F
           || c == 0x3000;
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
    bool divided = false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char16_t c = text[i];
        if (unseen(c) || (!options.matchDiacritics && (mark(c) || apostrophe(c)))) {
            divided = c == 0x0002 || c == 0xFFFE;
            continue;
        }
        if (isSpace(c)) {
            if (divided || (!out.text.empty() && out.text.back() == u' ')) continue; // one space for any gap
            out.text.push_back(u' ');
            out.source.push_back(i);
            continue;
        }
        divided = false;
        const auto* form = presentationForm(c);
        const auto joined = ligature(c);
        for (const char16_t letter : form != nullptr ? form->letters : !joined.empty() ? joined : std::u16string_view{&c, 1}) {
            out.text.push_back(foldLetter(letter, options));
            out.source.push_back(i);
        }
    }
    return out;
}

namespace {

// Of the matches of `terms` words, those that lie in a run of kNearWords words that has every one of them.
std::vector<TextMatch> nearEachOther(std::u16string_view text, const std::vector<TextMatch>& matches,
                                     const std::vector<std::pair<std::size_t, std::size_t>>& places, std::size_t terms) {
    struct Found final { std::size_t at, term, match, word; };
    std::vector<Found> found;
    for (std::size_t i = 0; i < places.size(); ++i) found.push_back({places[i].first, places[i].second, i, 0});
    std::ranges::sort(found, {}, &Found::at);
    std::size_t word = 0;
    std::size_t read = 0;
    for (Found& one : found) {
        for (; read < one.at; ++read) if (text[read] == u' ' && text[read + 1] != u' ') ++word;
        one.word = word;
    }
    std::vector<std::size_t> inside(terms, 0);
    std::size_t missing = terms;
    std::vector<TextMatch> kept;
    std::size_t from = 0;
    std::size_t taken = 0;
    for (std::size_t to = 0; to < found.size(); ++to) {
        if (inside[found[to].term]++ == 0) --missing;
        for (; found[to].word - found[from].word >= kNearWords; ++from) if (--inside[found[from].term] == 0) ++missing;
        if (missing == 0) for (taken = std::max(taken, from); taken <= to; ++taken) kept.push_back(matches[found[taken].match]);
    }
    return kept;
}

} // namespace

SearchOptions searchOptions(int flags) noexcept {
    return {(flags & 1) != 0, (flags & 2) != 0, (flags & 4) != 0,
            (flags & 32) != 0 ? SearchMatch::nearWords : (flags & 16) != 0 ? SearchMatch::anyWord : (flags & 8) != 0 ? SearchMatch::allWords : SearchMatch::phrase};
}

std::vector<TextMatch> findMatches(std::u16string_view haystack, std::u16string_view query,
                                   const SearchOptions& options) {
    NormalizedText needle = normalizeForSearch(query, options);
    if (needle.text.find_first_not_of(u' ') == std::u16string::npos) {
        if (options.matchDiacritics || query.find_first_not_of(u' ') == std::u16string_view::npos) return {};
        SearchOptions exact = options; // only a mark was typed: look for the mark
        exact.matchDiacritics = true;
        return findMatches(haystack, query, exact);
    }
    const NormalizedText hay = normalizeForSearch(haystack, options);
    std::vector<TextMatch> matches;
    std::vector<std::pair<std::size_t, std::size_t>> places; // of each match: in hay.text, and which word
    std::size_t term = 0;
    const auto look = [&](std::u16string_view words) {
        const std::size_t before = matches.size();
        for (std::size_t at = hay.text.find(words); at != std::u16string::npos; at = hay.text.find(words, at + 1)) {
            const std::size_t end = at + words.size(); // exclusive, normalized
            if (options.wholeWords && ((at > 0 && isWordCharacter(hay.text[at - 1])) || (end < hay.text.size() && isWordCharacter(hay.text[end])))) continue;
            const std::size_t start = hay.source[at];
            // Include trailing ignorable marks (diacritics) of the last letter.
            std::size_t stop = hay.source[end - 1] + 1;
            while (stop < haystack.size() && ignorable(haystack[stop])) ++stop;
            matches.push_back({start, stop - start});
            places.emplace_back(at, term);
        }
        return matches.size() > before;
    };
    if (options.match == SearchMatch::phrase) {
        look(needle.text);
        return matches;
    }
    const std::u16string_view all = needle.text;
    std::vector<std::u16string_view> words;
    for (std::size_t from = all.find_first_not_of(u' '); from != std::u16string_view::npos;) {
        const std::size_t to = std::min(all.find(u' ', from), all.size());
        const auto word = all.substr(from, to - from);
        if (std::ranges::find(words, word) == words.end()) words.push_back(word);
        from = all.find_first_not_of(u' ', to);
    }
    for (; term < words.size(); ++term) {
        if (!look(words[term]) && options.match != SearchMatch::anyWord) return {};
    }
    if (options.match == SearchMatch::nearWords) matches = nearEachOther(hay.text, matches, places, words.size());
    std::ranges::sort(matches, [](const TextMatch& a, const TextMatch& b) { return a.start != b.start ? a.start < b.start : a.length > b.length; });
    // A word inside a longer one that was found as well is one result.
    const auto extra = std::unique(matches.begin(), matches.end(), [](const TextMatch& a, const TextMatch& b) { return b.start < a.start + a.length; });
    matches.erase(extra, matches.end());
    return matches;
}

std::vector<OverPages> findOverPages(std::u16string_view first, std::u16string_view next, std::u16string_view query, const SearchOptions& options) {
    if (options.match != SearchMatch::phrase) return {};
    const auto says = [](std::u16string_view line) {
        return std::ranges::any_of(line, [](char16_t c) { return isWordCharacter(c) && !isSpace(c) && !ignorable(c) && !(foldLetter(c, {}) >= u'0' && foldLetter(c, {}) <= u'9'); });
    };
    std::size_t end = first.size();
    while (end > 0) {
        const std::size_t before = first.find_last_of(u"\r\n", end - 1);
        const std::size_t start = before == std::u16string_view::npos ? 0 : before + 1;
        if (says(first.substr(start, end - start))) break;
        end = start > 0 ? start - 1 : 0;
    }
    std::size_t begin = 0;
    while (begin < next.size()) {
        const std::size_t stop = std::min(next.find_first_of(u"\r\n", begin), next.size());
        if (says(next.substr(begin, stop - begin))) break;
        begin = stop + 1;
    }
    if (end == 0 || begin >= next.size()) return {};
    const std::size_t reach = query.size() * 8 + 64; // with vowel marks and gaps a phrase is longer in the book
    const std::size_t from = end > reach ? end - reach : 0;
    std::u16string both{first.substr(from, end - from)};
    const std::size_t edge = both.size();
    both += u'\n';
    both += next.substr(begin, reach);
    std::vector<OverPages> found;
    for (const TextMatch& match : findMatches(both, query, options)) {
        const std::size_t stop = match.start + match.length;
        if (match.start < edge && stop > edge + 1) found.push_back({{from + match.start, edge - match.start}, {begin, stop - edge - 1}});
    }
    return found;
}

TextMatch wordAt(std::u16string_view text, std::size_t index) noexcept {
    if (index >= text.size()) return {};
    const auto inWord = [&](std::size_t i) {
        const char16_t c = text[i];
        if (ignorable(c) || (isWordCharacter(c) && !isSpace(c))) return true;
        // An apostrophe between letters: don't, Shu'ab.
        return (c == u'\'' || c == 0x2019 || c == 0x2018) && i > 0 && i + 1 < text.size() && isWordCharacter(text[i - 1]) && isWordCharacter(text[i + 1]);
    };
    if (!inWord(index)) return isSpace(text[index]) ? TextMatch{} : TextMatch{index, 1};
    std::size_t start = index;
    std::size_t stop = index + 1;
    while (start > 0 && inWord(start - 1)) --start;
    while (stop < text.size() && inWord(stop)) ++stop;
    return {start, stop - start};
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

TextCount countText(std::u16string_view text) noexcept {
    TextCount count{countWords(text), 0, 0, 0};
    std::size_t gap = 0; // spaces that count once a character follows on the line
    bool onLine = false;
    for (const char16_t c : text) {
        if (c == u'\r' || c == u'\n') {
            gap = 0;
            onLine = false;
        } else if (isSpace(c)) {
            if (onLine) ++gap;
        } else {
            if (!onLine) ++count.lines;
            onLine = true;
            ++count.characters;
            count.withSpaces += gap + 1;
            gap = 0;
        }
    }
    return count;
}

} // namespace atlas::reader
