#pragma once

// The library database holds the bookmarks and comments that are not in the PDFs.
// A checked copy is kept each day Atlas is used, for the day the file is damaged.

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace atlas::index {

// `today` and `stamp` go into file names: "2026-12-22", "2026-12-22-153000".
bool keepDailyCopy(const std::filesystem::path& database, std::string_view today);
struct ProfileCopy final {
    std::filesystem::path path;
    std::string day;
};
[[nodiscard]] std::optional<ProfileCopy> newestCopy(const std::filesystem::path& database);
// Renames the damaged file, which stays beside the new one, and puts `copy` in its
// place, or nothing for a new library.
bool replaceDamaged(const std::filesystem::path& database, const std::optional<ProfileCopy>& copy, std::string_view stamp);

} // namespace atlas::index
