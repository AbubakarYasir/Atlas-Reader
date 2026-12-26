#include "app/index/ProfileCopies.h"

#include <sqlite3.h>

#include <algorithm>
#include <fstream>
#include <memory>
#include <system_error>
#include <utility>
#include <vector>

namespace atlas::index {

namespace {

namespace fs = std::filesystem;
constexpr std::size_t keptCopies = 5;
constexpr std::string_view prefix = "library-";
constexpr std::string_view suffix = ".sqlite3";

fs::path copiesFolder(const fs::path& database) { return database.parent_path() / "library-copies"; }

fs::path damageMark(const fs::path& database) { return copiesFolder(database) / "damage-found"; }

std::string utf8(const fs::path& path) {
    const auto text = path.u8string();
    return {reinterpret_cast<const char*>(text.data()), text.size()};
}

using Database = std::unique_ptr<sqlite3, decltype(&sqlite3_close_v2)>;

Database open(const fs::path& path) {
    sqlite3* db = nullptr;
    const int result = sqlite3_open_v2(utf8(path).c_str(), &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_FULLMUTEX, nullptr);
    Database held{db, &sqlite3_close_v2};
    if (result != SQLITE_OK) held.reset();
    if (held) sqlite3_busy_timeout(db, 5000);
    return held;
}

bool isSound(const fs::path& path) {
    const Database db = open(path);
    sqlite3_stmt* raw = nullptr;
    if (!db || sqlite3_prepare_v2(db.get(), "PRAGMA quick_check(1)", -1, &raw, nullptr) != SQLITE_OK) return false;
    const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement{raw, &sqlite3_finalize};
    return sqlite3_step(raw) == SQLITE_ROW && std::string_view{reinterpret_cast<const char*>(sqlite3_column_text(raw, 0))} == "ok";
}

bool copyInto(const fs::path& database, const fs::path& target) {
    const Database db = open(database);
    sqlite3_stmt* raw = nullptr;
    if (!db || sqlite3_prepare_v2(db.get(), "VACUUM INTO ?1", -1, &raw, nullptr) != SQLITE_OK) return false;
    const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement{raw, &sqlite3_finalize};
    const std::string name = utf8(target);
    return sqlite3_bind_text(raw, 1, name.c_str(), -1, SQLITE_TRANSIENT) == SQLITE_OK && sqlite3_step(raw) == SQLITE_DONE;
}

// Newest first.
std::vector<ProfileCopy> copies(const fs::path& database) {
    std::vector<ProfileCopy> found;
    std::error_code error;
    for (fs::directory_iterator it{copiesFolder(database), error}, end; !error && it != end; it.increment(error)) {
        const std::string name = utf8(it->path().filename());
        if (name.size() == prefix.size() + 10 + suffix.size() && name.starts_with(prefix) && name.ends_with(suffix))
            found.push_back({it->path(), name.substr(prefix.size(), 10)});
    }
    std::sort(found.begin(), found.end(), [](const ProfileCopy& a, const ProfileCopy& b) { return a.day > b.day; });
    return found;
}

} // namespace

// Takes the place of an earlier copy only when it is whole.
static bool copyTo(const fs::path& database, const fs::path& target) {
    fs::path part = target;
    part += ".part";
    std::error_code error;
    fs::create_directories(target.parent_path(), error);
    fs::remove(part, error);
    if (copyInto(database, part) && isSound(part)) fs::rename(part, target, error);
    else error = std::make_error_code(std::errc::io_error);
    std::error_code ignored;
    if (error) fs::remove(part, ignored);
    return !error;
}

bool keepBeforeUpgrade(const fs::path& database, int version) {
    return copyTo(database, copiesFolder(database) / (std::string{prefix} + "before-upgrade-" + std::to_string(version) + std::string{suffix}));
}

bool keepDailyCopy(const fs::path& database, std::string_view today) {
    const fs::path target = copiesFolder(database) / (std::string{prefix} + std::string{today} + std::string{suffix});
    std::error_code error;
    if (fs::exists(target, error)) return true;
    if (!copyTo(database, target)) {
        if (!isSound(database)) std::ofstream{damageMark(database)}; // for the next start
        return false; // the earlier copies stay
    }
    const auto all = copies(database);
    for (std::size_t i = keptCopies; i < all.size(); ++i) fs::remove(all[i].path, error);
    return true;
}

bool foundDamaged(const fs::path& database) {
    std::error_code error;
    return fs::remove(damageMark(database), error) && !isSound(database);
}

std::optional<ProfileCopy> newestCopy(const fs::path& database) {
    for (auto& copy : copies(database)) {
        if (isSound(copy.path)) return std::move(copy);
    }
    return std::nullopt;
}

bool replaceDamaged(const fs::path& database, const std::optional<ProfileCopy>& copy, std::string_view stamp) {
    std::error_code error;
    fs::path next = database;
    next += ".new";
    fs::remove(next, error);
    if (copy && !fs::copy_file(copy->path, next, error)) return false;
    const fs::path aside = database.parent_path() / ("library-damaged-" + std::string{stamp} + std::string{suffix});
    // The log of recent changes goes with its file: the new one must not meet it.
    std::vector<std::pair<fs::path, fs::path>> moved;
    for (const char* part : {"-wal", "-shm", ""}) {
        fs::path from = database, to = aside;
        from += part;
        to += part;
        if (!fs::exists(from, error)) continue;
        fs::rename(from, to, error);
        if (error) {
            std::error_code ignored;
            for (const auto& [was, is] : moved) fs::rename(is, was, ignored);
            fs::remove(next, ignored);
            return false;
        }
        moved.emplace_back(from, to);
    }
    if (copy) fs::rename(next, database, error);
    return !error;
}

} // namespace atlas::index
