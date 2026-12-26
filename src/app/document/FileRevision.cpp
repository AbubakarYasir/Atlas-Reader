#include "app/document/FileRevision.h"

#include <QDateTime>
#include <QFileInfo>

namespace atlas::app {

std::string fileRevision(const QString& path) {
    const QFileInfo info{path};
    if (!info.exists()) return {};
    return "size=" + std::to_string(info.size()) + ";mtime=" + std::to_string(info.lastModified().toMSecsSinceEpoch());
}

} // namespace atlas::app
