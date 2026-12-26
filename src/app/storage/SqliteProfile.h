#pragma once

// SQLite helpers for the stores that share the Atlas profile database: a
// prepared statement, a transaction and opening the profile. For .cpp files of
// stores only; SQLite never appears in their public headers.

#include <sqlite3.h>

#include <cstdint>
#include <filesystem>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace atlas::storage {

inline constexpr int profileApplicationId = 0x41544C53; // "ATLS", shared with the library index

[[nodiscard]] inline std::string pathToUtf8(const std::filesystem::path& path) {
    const auto utf8 = path.generic_u8string();
    return {reinterpret_cast<const char*>(utf8.data()), utf8.size()};
}

[[noreturn]] inline void fail(sqlite3* db, std::string_view operation) {
    std::string message{operation};
    message += ": ";
    message += sqlite3_errmsg(db);
    throw std::runtime_error(message);
}

inline void execute(sqlite3* db, const char* sql) {
    char* error = nullptr;
    if (sqlite3_exec(db, sql, nullptr, nullptr, &error) != SQLITE_OK) {
        std::string message{"Profile database statement failed"};
        if (error != nullptr) {
            message += ": ";
            message += error;
            sqlite3_free(error);
        }
        throw std::runtime_error(message);
    }
}

class Statement final {
public:
    Statement(sqlite3* db, const char* sql) : db_(db) {
        if (sqlite3_prepare_v2(db, sql, -1, &statement_, nullptr) != SQLITE_OK) {
            fail(db, "Preparing a profile statement");
        }
    }
    ~Statement() { sqlite3_finalize(statement_); }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;

    void text(int index, std::string_view value) {
        if (value.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
            throw std::length_error("Text exceeds SQLite's supported value size.");
        }
        // An empty view may have a null data pointer, which SQLite reads as NULL.
        const char* data = value.data() == nullptr ? "" : value.data();
        if (sqlite3_bind_text(statement_, index, data, static_cast<int>(value.size()), SQLITE_TRANSIENT) != SQLITE_OK) {
            fail(db_, "Binding a profile text");
        }
    }
    void optionalText(int index, const std::optional<std::string>& value) {
        if (value) text(index, *value);
        else null(index);
    }
    void textOrNull(int index, std::string_view value) {
        if (value.empty()) null(index);
        else text(index, value);
    }
    void blob(int index, std::string_view value) {
        if (value.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
            throw std::length_error("Data exceeds SQLite's supported value size.");
        }
        const char* data = value.data() == nullptr ? "" : value.data();
        if (sqlite3_bind_blob(statement_, index, data, static_cast<int>(value.size()), SQLITE_TRANSIENT) != SQLITE_OK) {
            fail(db_, "Binding profile data");
        }
    }
    void real(int index, double value) {
        if (sqlite3_bind_double(statement_, index, value) != SQLITE_OK) fail(db_, "Binding a profile value");
    }
    void integer(int index, std::int64_t value) {
        if (sqlite3_bind_int64(statement_, index, value) != SQLITE_OK) fail(db_, "Binding a profile value");
    }
    void null(int index) {
        if (sqlite3_bind_null(statement_, index) != SQLITE_OK) fail(db_, "Binding a profile value");
    }

    [[nodiscard]] bool row() {
        const int result = sqlite3_step(statement_);
        if (result == SQLITE_ROW) return true;
        if (result == SQLITE_DONE) return false;
        fail(db_, "Reading the profile database");
    }
    void run() {
        if (sqlite3_step(statement_) != SQLITE_DONE) fail(db_, "Writing the profile database");
    }
    void reset() {
        sqlite3_reset(statement_);
        sqlite3_clear_bindings(statement_);
    }

    [[nodiscard]] bool isNull(int column) const { return sqlite3_column_type(statement_, column) == SQLITE_NULL; }
    [[nodiscard]] std::string string(int column) const {
        const auto* data = reinterpret_cast<const char*>(sqlite3_column_text(statement_, column));
        const int size = sqlite3_column_bytes(statement_, column);
        return data == nullptr ? std::string{} : std::string{data, static_cast<std::size_t>(size)};
    }
    [[nodiscard]] std::optional<std::string> optionalString(int column) const {
        if (isNull(column)) return std::nullopt;
        return string(column);
    }
    [[nodiscard]] std::string bytes(int column) const {
        const auto* data = static_cast<const char*>(sqlite3_column_blob(statement_, column));
        const int size = sqlite3_column_bytes(statement_, column);
        return data == nullptr ? std::string{} : std::string{data, static_cast<std::size_t>(size)};
    }
    [[nodiscard]] double real(int column) const { return sqlite3_column_double(statement_, column); }
    [[nodiscard]] std::int64_t int64(int column) const { return sqlite3_column_int64(statement_, column); }

private:
    sqlite3* db_{};
    sqlite3_stmt* statement_{};
};

[[nodiscard]] inline std::int64_t scalar(sqlite3* db, const char* sql) {
    Statement statement{db, sql};
    if (!statement.row()) throw std::runtime_error("The profile database returned no value.");
    return statement.int64(0);
}

class Transaction final {
public:
    explicit Transaction(sqlite3* db) : db_(db) { execute(db_, "BEGIN IMMEDIATE"); }
    ~Transaction() {
        if (!done_) sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
    }
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;
    void commit() {
        execute(db_, "COMMIT");
        done_ = true;
    }

private:
    sqlite3* db_{};
    bool done_{false};
};

// Opens a profile the library index has already made and upgraded. No CREATE
// flag: a store never makes a profile on its own.
[[nodiscard]] inline sqlite3* openProfile(const std::filesystem::path& databasePath, int minimumSchemaVersion) {
    const auto path = pathToUtf8(databasePath);
    sqlite3* db = nullptr;
    if (sqlite3_open_v2(path.c_str(), &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_FULLMUTEX, nullptr) != SQLITE_OK) {
        const std::string message = db == nullptr ? "out of memory" : sqlite3_errmsg(db);
        sqlite3_close_v2(db);
        throw std::runtime_error("Could not open the Atlas profile: " + message);
    }
    try {
        sqlite3_busy_timeout(db, 5000);
        execute(db, "PRAGMA foreign_keys = ON");
        execute(db, "PRAGMA synchronous = FULL");
        if (scalar(db, "PRAGMA application_id") != profileApplicationId) {
            throw std::runtime_error("The selected database is not an Atlas profile.");
        }
        if (scalar(db, "PRAGMA user_version") < minimumSchemaVersion) {
            throw std::runtime_error("The Atlas profile has not been upgraded yet.");
        }
    } catch (...) {
        sqlite3_close_v2(db);
        throw;
    }
    return db;
}

} // namespace atlas::storage
