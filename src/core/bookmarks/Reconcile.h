#pragma once

// N5.4 reconcile: the PDF's outline changed outside Atlas (another program,
// another copy). Atlas follows the PDF where the reader did nothing, keeps the
// reader's own work, and marks a conflict where both changed the same bookmark
// (docs/DATA_AND_SAFETY.md, ADR-0005). Pure C++.
//
// A bookmark or change of the reader's that the PDF already holds becomes Embedded;
// it is never added a second time.
//
// Matching uses unique title/destination, title/page, title, then matched-parent/page
// candidates. Indistinguishable candidates are refused; ordering is not identity.

#include "core/bookmarks/BookmarkOverlay.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace atlas::bookmarks {

struct ReconcileResult final {
    std::vector<BookmarkNode> nodes;  // every live node afterwards (full records)
    std::vector<std::string> removed; // nodes that followed the PDF out (tombstoned)
    std::size_t added{};              // new in the PDF, now shown
    std::size_t updated{};            // changed in the PDF, followed
    std::size_t removedFromPdf{};     // gone from the PDF, gone here (nothing local lost)
    std::size_t conflicts{};          // both changed: the reader decides
    std::string refusal;              // empty when the result is consistent
};

// What is known about the PDF a base was read from. Empty and 0 mean not known.
struct PdfFacts final {
    std::string fileId;
    int pageCount{};
    const BaseSnapshot* outline{};
};

// Whether the file at a book's place looks like another book. Many programs write a
// new file ID or change the outline when they save, so one difference alone never says so.
[[nodiscard]] bool looksLikeAnotherBook(const PdfFacts& before, const PdfFacts& now);

[[nodiscard]] ReconcileResult reconcile(std::string_view documentId, const std::vector<BookmarkNode>& overlay,
                                        const BaseSnapshot& oldBase, const BaseSnapshot& newBase);

} // namespace atlas::bookmarks
