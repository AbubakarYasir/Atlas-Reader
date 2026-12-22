#pragma once

#include "core/index/LibraryRecord.h"

#include <string_view>
#include <vector>

namespace atlas::index {

// The books whose title, author or file name have every word of the query, in any order
// and any spelling (TextSearch). A word may be the middle of a longer one, so
// بخاري finds البخاري. First come those that start with the query, then those where
// each word starts a word of the name; books that are equal keep their order.
[[nodiscard]] std::vector<LibraryRecord> searchBooks(std::vector<LibraryRecord> books, std::string_view query);

} // namespace atlas::index
