#pragma once

// A summary of the comments as a PDF of its own, to read or print: chapter, page,
// the marked words and the notes, down the book. Runs on a worker thread.

#include "app/annotations/CommentExport.h"

namespace atlas::app {

[[nodiscard]] QByteArray commentsToSummary(const std::vector<annotations::Annotation>& comments, const QHash<QString, QString>& marked,
                                           const CommentExportInfo& info);
// Empty when done, else "isPdf" or "writeFailed". Only an earlier summary is replaced, never another PDF.
[[nodiscard]] QString writeSummaryFile(const QString& target, const QString& sourcePdf, const QByteArray& bytes);

} // namespace atlas::app
