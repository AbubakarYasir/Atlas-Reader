#pragma once

// N5.5 portability (docs/DATA_AND_SAFETY.md "Import and export",
// docs/formats/atlas-bookmarks.md): bookmarks to and from files.
//
// - `.atlas-bookmarks.json` is lossless and versioned (format
//   "atlas-bookmarks", schemaVersion "1.x.y"): hierarchy, order, exact
//   titles, notes, tags, Atlas location envelopes, storage state as
//   provenance, and document hints that never bind a file by themselves.
//   A newer major version is refused; unknown fields of a newer minor are
//   ignored. Never contains passwords.
// - Markdown and CSV are readable conveniences, never called lossless.
//
// Pure functions over overlay nodes; files are written and read by the caller.

#include "core/annotations/PageGeometry.h"
#include "core/bookmarks/BookmarkEditor.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <atomic>
#include <optional>
#include <string>
#include <vector>

namespace atlas::app {

enum class ExportScope : std::uint8_t {
    all,      // every visible bookmark (hidden PDF bookmarks are left out)
    subtree,  // the chosen bookmarks and everything under them
    localOnly // Atlas's own work: bookmarks not (yet) in the PDF, and changed ones
};

struct DocumentHints final {
    QString title;
    QString fileName;
    int pageCount{};
};

// A bookmark as imported: a tree in reading order (`level` 0 = top).
struct ImportedBookmark final {
    std::string title;
    std::string location;    // a location envelope Atlas can read, or empty
    std::string description;
    std::vector<std::string> tags;
    std::uint32_t level{};
    bookmarks::TitleLook look{};
};

struct ImportResult final {
    bool ok{false};
    // notBookmarks, notJson, wrongFormat, newerVersion, badVersion, tooLarge, tooMany,
    // tooDeep, badItem: the file is refused whole.
    QString error;
    QString schemaVersion;
    DocumentHints hints;
    QString exportedUtc;
    std::vector<ImportedBookmark> items;
};

inline constexpr const char* kExchangeFormat = "atlas-bookmarks";
inline constexpr const char* kExchangeSchemaVersion = "1.1.0";
inline constexpr qsizetype kMaxImportBytes = 64LL * 1024 * 1024;

// One bookmark to export, with its level in the exported tree: one below the
// nearest exported bookmark it was under, 0 when there is none.
struct ExportItem final {
    const bookmarks::BookmarkNode* node{};
    int level{};
    const bookmarks::BookmarkNode* operator->() const { return node; }
};

// `inOrder`: the overlay depth first (BookmarkEditor::inOrder); `chosen` for
// ExportScope::subtree.
[[nodiscard]] std::vector<ExportItem>
exportSelection(const std::vector<const bookmarks::BookmarkNode*>& inOrder, ExportScope scope,
                const std::vector<std::string>& chosen = {});

[[nodiscard]] QByteArray exportJson(const std::vector<ExportItem>& selection,
                                    const DocumentHints& hints, ExportScope scope, const QString& exporterVersion,
                                    const QString& exportedUtc);
[[nodiscard]] QByteArray exportMarkdown(const std::vector<ExportItem>& selection,
                                        const DocumentHints& hints, const QStringList& pageLabels);
[[nodiscard]] QByteArray exportCsv(const std::vector<ExportItem>& selection,
                                   const QStringList& pageLabels);

// Writes the export of `selection` ("json", "foxit", "markdown" or "csv") to `target`,
// all or nothing. "foxit" needs the pages of the book. Empty when done, else: nothing,
// pdfUnread (no pages), isPdf (Atlas never replaces a
// PDF, least of all the open book, with a list of bookmarks), tooLargeExport
// (Atlas could not import the file again), writeFailed. `cancelled` may be null.
[[nodiscard]] QString writeExport(const std::vector<ExportItem>& selection, const QString& format, ExportScope scope,
                                  const DocumentHints& hints, const QStringList& pageLabels, const QString& sourcePdf,
                                  const QString& target, const std::atomic_bool* cancelled = nullptr,
                                  const std::vector<annotations::PageFrame>& frames = {});

[[nodiscard]] ImportResult importJson(const QByteArray& bytes);
// The bookmarks file (XML) that Foxit PDF Editor exports. Its places are points in the PDF, so
// they need the pages of the book (`frames`); a page the book does not have gives a heading.
[[nodiscard]] bool isFoxitBookmarks(const QByteArray& start);
// The same file, for Foxit and for importFoxit. It has no place for notes and tags.
[[nodiscard]] QByteArray exportFoxit(const std::vector<ExportItem>& selection, const std::vector<annotations::PageFrame>& frames);
[[nodiscard]] ImportResult importFoxit(const QByteArray& bytes, const std::vector<annotations::PageFrame>& frames);

} // namespace atlas::app
