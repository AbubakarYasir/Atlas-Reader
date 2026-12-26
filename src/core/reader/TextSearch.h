#pragma once

// Text search over extracted page text (N4.5). Pure C++ (UTF-16 code units,
// as PDF engines return them). Matching normalizes case for Latin and, for
// Arabic and Urdu, ignores diacritics, tatweel and joiners and unifies common
// letter variants (alef forms, yeh forms, kaf/keheh, teh marbuta/heh, heh
// forms); digits of the three sets are one, Latin letters lose their accents. Results are reported in indices of the original text so the engine
// can turn them into highlight rectangles. Nothing is ever changed in the PDF.

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace atlas::reader {

// allWords: all of them on one page. nearWords: all of them within kNearWords words.
enum class SearchMatch { phrase, allWords, anyWord, nearWords };
inline constexpr std::size_t kNearWords = 10;

struct SearchOptions final {
    bool matchCase{};
    bool wholeWords{};
    bool matchDiacritics{}; // vowel marks, hamzas and accents must be as typed
    SearchMatch match{SearchMatch::phrase};

    friend bool operator==(const SearchOptions&, const SearchOptions&) = default;
};
// The same in one number, for the interface: 1 case, 2 whole words, 4 diacritics, 8 all words, 16 any word, 32 words near each other.
[[nodiscard]] SearchOptions searchOptions(int flags) noexcept;
// Where to look, in the same number.
inline constexpr int kSearchNoText = 64;
inline constexpr int kSearchBookmarks = 128;
inline constexpr int kSearchComments = 256;

struct TextMatch final {
    std::size_t start{};  // index into the original text
    std::size_t length{}; // code units in the original text

    friend bool operator==(const TextMatch&, const TextMatch&) = default;
};

struct NormalizedText final {
    std::u16string text;
    std::vector<std::size_t> source; // source[i] = original index of text[i]
};

[[nodiscard]] NormalizedText normalizeForSearch(std::u16string_view text, const SearchOptions& options);
[[nodiscard]] std::vector<TextMatch> findMatches(std::u16string_view haystack, std::u16string_view query,
                                                 const SearchOptions& options);
// A phrase that begins on one page and ends on the next. Page numbers and rules at the end of
// the first and the start of the second are passed over; a running title is not.
struct OverPages final {
    TextMatch onFirst;
    TextMatch onNext;
};
[[nodiscard]] std::vector<OverPages> findOverPages(std::u16string_view first, std::u16string_view next, std::u16string_view query,
                                                   const SearchOptions& options);
[[nodiscard]] bool isWordCharacter(char16_t c) noexcept;
// The word that holds the character at `index`, or that character alone when it is a sign.
[[nodiscard]] TextMatch wordAt(std::u16string_view text, std::size_t index) noexcept;
// Words in extracted text: runs of word characters.
[[nodiscard]] std::size_t countWords(std::u16string_view text) noexcept;

struct TextCount final {
    std::size_t words{};
    std::size_t characters{};
    std::size_t withSpaces{}; // characters and the spaces inside the lines
    std::size_t lines{};      // that have something on them
};
[[nodiscard]] TextCount countText(std::u16string_view text) noexcept;

} // namespace atlas::reader
