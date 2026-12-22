#pragma once

// N6.4: comments to files (docs/formats/atlas-comments.md).
//
// - `.atlas-comments.json` is complete and versioned (format "atlas-comments"):
//   every comment and reply with its exact place, look, text, author and times.
// - Markdown is for reading and notes, CSV for a spreadsheet; plain text holds only
//   the marked words. CommentSummary.h makes a PDF to read or print.
//
// Pure functions over a copy of the comments; the caller writes the bytes.

#include "core/annotations/Annotation.h"

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>

#include <utility>
#include <vector>

namespace atlas::app {

inline constexpr const char* kCommentsFormat = "atlas-comments";
inline constexpr const char* kCommentsSchemaVersion = "1.0.0";

struct CommentExportInfo final {
    QString title;
    QString fileName;
    int pageCount{};
    QStringList pageLabels;           // the book's own page numbers, or empty
    // Words in the reader's language: kinds of comment by name, "reply", "status.accepted" …, "checked",
    // "color.#ff0000" …, "named.#ff0000" for a name the reader gave, "summary" and "count" (with %1),
    // and the headings of the table: "csv.page" ….
    QHash<QString, QString> names;
    QString pageHeading;              // "Page %1" in the reader's language
    std::vector<std::pair<int, QString>> chapters{}; // first page and title, down the book
    QString paper{};                  // of a summary: "A4", "Letter" …
    double textScale{1};              // of a summary

    [[nodiscard]] QString word(const char* key) const { return names.value(QLatin1String(key), QLatin1String(key)); }
    [[nodiscard]] QString pageName(std::uint32_t page) const;
    [[nodiscard]] QString chapterOf(std::uint32_t page) const;
    // What stands above a comment: its kind first, then the colour's name, author, date, status, tick.
    [[nodiscard]] QStringList about(const annotations::Annotation& comment) const;
};

// `marked`: the words under highlights, by annotation ID.
[[nodiscard]] QByteArray commentsToJson(const std::vector<annotations::Annotation>& comments, const QHash<QString, QString>& marked,
                                        const CommentExportInfo& info, const QString& appVersion, const QString& exportedUtc);
// A table for a spreadsheet: UTF-8 with a mark, commas, every cell quoted.
[[nodiscard]] QByteArray commentsToCsv(const std::vector<annotations::Annotation>& comments, const QHash<QString, QString>& marked,
                                       const CommentExportInfo& info);
[[nodiscard]] QByteArray commentsToMarkdown(const std::vector<annotations::Annotation>& comments,
                                            const QHash<QString, QString>& marked, const CommentExportInfo& info);
// Only the marked words, one mark to a paragraph, under page headings. Empty when there are none.
[[nodiscard]] QByteArray markedTextToText(const std::vector<annotations::Annotation>& comments,
                                          const QHash<QString, QString>& marked, const CommentExportInfo& info);

} // namespace atlas::app
