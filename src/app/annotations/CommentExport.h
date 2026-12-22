#pragma once

// N6.4: comments to files (docs/formats/atlas-comments.md).
//
// - `.atlas-comments.json` is complete and versioned (format "atlas-comments"):
//   every comment and reply with its exact place, look, text, author and times.
// - Markdown is for reading and notes; plain text holds only the marked words.
//
// Pure functions over a copy of the comments; the caller writes the bytes.

#include "core/annotations/Annotation.h"

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>

#include <vector>

namespace atlas::app {

inline constexpr const char* kCommentsFormat = "atlas-comments";
inline constexpr const char* kCommentsSchemaVersion = "1.0.0";

struct CommentExportInfo final {
    QString title;
    QString fileName;
    int pageCount{};
    QStringList pageLabels;           // the book's own page numbers, or empty
    QHash<QString, QString> kindNames; // in the reader's language, for Markdown
    QString pageHeading;              // "Page %1" in the reader's language
};

// In reading order: by page, from the top down, each reply after its comment.
[[nodiscard]] std::vector<annotations::Annotation> inReadingOrder(std::vector<annotations::Annotation> comments);
// `marked`: the words under highlights, by annotation ID.
[[nodiscard]] QByteArray commentsToJson(const std::vector<annotations::Annotation>& comments, const QHash<QString, QString>& marked,
                                        const CommentExportInfo& info, const QString& appVersion, const QString& exportedUtc);
[[nodiscard]] QByteArray commentsToMarkdown(const std::vector<annotations::Annotation>& comments,
                                            const QHash<QString, QString>& marked, const CommentExportInfo& info);
// Only the marked words, one mark to a paragraph, under page headings. Empty when there are none.
[[nodiscard]] QByteArray markedTextToText(const std::vector<annotations::Annotation>& comments,
                                          const QHash<QString, QString>& marked, const CommentExportInfo& info);

} // namespace atlas::app
