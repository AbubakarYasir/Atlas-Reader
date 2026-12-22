#pragma once

#include <QString>

#include <string>

namespace atlas::app {

// The lasting half of a PDF's /ID (hex), which most programs keep when they save the
// file again. Empty when the file has none or it cannot be found quickly.
[[nodiscard]] std::string pdfFileId(const QString& path);

} // namespace atlas::app
