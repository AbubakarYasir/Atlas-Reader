#pragma once

// Writing an export (bookmarks, comments) to a file the reader chose: all or
// nothing, and never over a PDF, least of all the open book.

#include <QByteArray>
#include <QString>

#include <atomic>

namespace atlas::app {

// One cell of a CSV file. What a spreadsheet would run as a formula is kept as text.
[[nodiscard]] QString csvCell(QString text);
// Text that stays text in Markdown: its own signs are escaped.
[[nodiscard]] QString markdownText(QString text);

// True when `target` is, or is named like, a PDF, or is the open book itself.
[[nodiscard]] bool isSameFile(const QString& one, const QString& other);
[[nodiscard]] bool isPdfTarget(const QString& target, const QString& sourcePdf);
// Empty when done, or when `cancelled` was set in time; else "isPdf" or "writeFailed".
[[nodiscard]] QString writeExportFile(const QString& target, const QString& sourcePdf, const QByteArray& bytes,
                                      const std::atomic_bool* cancelled = nullptr);
// The same without asking what is there: the caller has. Empty or "writeFailed".
[[nodiscard]] QString writeWholeFile(const QString& target, const QByteArray& bytes, const std::atomic_bool* cancelled = nullptr);

} // namespace atlas::app
