#pragma once

#include <QString>

#include <string>

namespace atlas::app {

// Size and time stamp of a file, to notice that something changed it. Empty when
// there is no such file.
[[nodiscard]] std::string fileRevision(const QString& path);

} // namespace atlas::app
