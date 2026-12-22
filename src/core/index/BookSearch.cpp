#include "core/index/BookSearch.h"

#include "core/bookmarks/Utf8.h"
#include "core/reader/TextSearch.h"

#include <algorithm>
#include <string>
#include <utility>

namespace atlas::index {
namespace {

[[nodiscard]] bool isSeparator(char16_t c) noexcept {
    return c < 0x80 ? !((c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z'))
                    : c == 0xA0 || c == 0x060C || c == 0x061B || c == 0x061F || c == 0x06D4 || (c >= 0x2000 && c <= 0x206F);
}

[[nodiscard]] std::u16string fold(std::string_view text) {
    if (!bookmarks::isValidUtf8(text)) return {};
    return reader::normalizeForSearch(bookmarks::toUtf16(text), reader::SearchOptions{}).text;
}

[[nodiscard]] std::string stemOf(const std::filesystem::path& source) {
    const auto stem = source.stem().u8string();
    return {reinterpret_cast<const char*>(stem.data()), stem.size()};
}

[[nodiscard]] bool startsWord(std::u16string_view text, std::u16string_view word) noexcept {
    for (auto at = text.find(word); at != std::u16string_view::npos; at = text.find(word, at + 1)) {
        if (at == 0 || isSeparator(text[at - 1])) return true;
    }
    return false;
}

} // namespace

std::vector<LibraryRecord> searchBooks(std::vector<LibraryRecord> books, std::string_view query) {
    const std::u16string whole = fold(query);
    std::vector<std::u16string_view> words;
    for (std::size_t i = 0; i < whole.size();) {
        if (isSeparator(whole[i])) {
            ++i;
            continue;
        }
        const std::size_t start = i;
        while (i < whole.size() && !isSeparator(whole[i])) ++i;
        words.push_back(std::u16string_view{whole}.substr(start, i - start));
    }
    if (words.empty()) return {};

    std::vector<std::pair<int, std::size_t>> found; // how well, which
    for (std::size_t i = 0; i < books.size(); ++i) {
        const std::u16string name = fold(stemOf(books[i].source));
        const std::u16string title = fold(books[i].title);
        const std::u16string author = fold(books[i].author);
        const auto has = [&](std::u16string_view word) { return name.contains(word) || title.contains(word) || author.contains(word); };
        if (!std::ranges::all_of(words, has)) continue;
        const bool first = name.starts_with(whole) || title.starts_with(whole);
        const bool atWords = std::ranges::all_of(words, [&](std::u16string_view word) { return startsWord(name, word) || startsWord(title, word); });
        found.emplace_back(first ? 0 : atWords ? 1 : 2, i);
    }
    std::ranges::sort(found);
    std::vector<LibraryRecord> result;
    result.reserve(found.size());
    for (const auto& [rank, i] : found) result.push_back(std::move(books[i]));
    return result;
}

} // namespace atlas::index
