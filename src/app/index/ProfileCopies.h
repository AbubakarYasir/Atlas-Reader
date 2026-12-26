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
// Before a library from an earlier version of Atlas is changed for this one: the way back to that version.
bool keepBeforeUpgrade(const std::filesystem::path& database, int version);
// The file opens, but the last daily copy could not be made because a part of it is damaged.
// Looked at once: the next failed copy brings it up again.
[[nodiscard]] bool foundDamaged(const std::filesystem::path& database);
struct ProfileCopy final {
    std::filesystem::path path;
    std::string day;
};
[[nodiscard]] std::optional<ProfileCopy> newestCopy(const std::filesystem::path& database);
// Renames the damaged file, which stays beside the new one, and puts `copy` in its
// place, or nothing for a new library.
bool replaceDamaged(const std::filesystem::path& database, const std::optional<ProfileCopy>& copy, std::string_view stamp);

} // namespace atlas::index
