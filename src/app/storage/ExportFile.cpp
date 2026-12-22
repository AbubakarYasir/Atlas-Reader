#include "app/storage/ExportFile.h"

#include <QFile>
#include <QSaveFile>

#include <filesystem>

namespace atlas::app {

bool isPdfTarget(const QString& target, const QString& sourcePdf) {
    std::error_code error;
    if (target.endsWith(QStringLiteral(".pdf"), Qt::CaseInsensitive) ||
        std::filesystem::equivalent(std::filesystem::path{target.toStdU16String()},
                                    std::filesystem::path{sourcePdf.toStdU16String()}, error))
        return true;
    QFile existing{target}; // a PDF under another name
    return existing.open(QIODevice::ReadOnly) && existing.read(1024).contains("%PDF-");
}

QString writeExportFile(const QString& target, const QString& sourcePdf, const QByteArray& bytes,
                        const std::atomic_bool* cancelled) {
    const auto stopped = [cancelled] { return cancelled != nullptr && cancelled->load(); };
    if (isPdfTarget(target, sourcePdf)) return QStringLiteral("isPdf");
    if (stopped()) return {};
    QSaveFile file{target};
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) return QStringLiteral("writeFailed");
    if (stopped()) {
        file.cancelWriting();
        return {};
    }
    return file.commit() ? QString{} : QStringLiteral("writeFailed");
}

} // namespace atlas::app
