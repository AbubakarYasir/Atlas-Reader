#include "app/storage/ExportFile.h"

#include <QFile>
#include <QRegularExpression>
#include <QSaveFile>

#include <filesystem>

namespace atlas::app {

bool isSameFile(const QString& one, const QString& other) {
    std::error_code error;
    return std::filesystem::equivalent(std::filesystem::path{one.toStdU16String()}, std::filesystem::path{other.toStdU16String()}, error);
}

bool isPdfTarget(const QString& target, const QString& sourcePdf) {
    if (target.endsWith(QStringLiteral(".pdf"), Qt::CaseInsensitive) || isSameFile(target, sourcePdf)) return true;
    // A PDF under another name: its header starts the file or a line. Text that only
    // mentions one, such as an earlier export of a book about PDFs, is not a PDF.
    QFile existing{target};
    if (!existing.open(QIODevice::ReadOnly)) return false;
    const QByteArray head = existing.read(1024);
    for (qsizetype at = head.indexOf("%PDF-"); at >= 0; at = head.indexOf("%PDF-", at + 1)) {
        if (at == 0 || head.at(at - 1) < ' ') return true;
    }
    return false;
}

QString csvCell(QString text) {
    if (!text.isEmpty() && QStringLiteral("=+-@\t\r").contains(text.front())) text.prepend(u'\'');
    return u'"' + text.replace(u'"', QStringLiteral("\"\"")) + u'"';
}

QString markdownText(QString text) {
    static const QRegularExpression special{QStringLiteral("([\\\\`*_\\[\\]<>#|])")};
    return text.replace(special, QStringLiteral("\\\\1"));
}

QString writeExportFile(const QString& target, const QString& sourcePdf, const QByteArray& bytes,
                        const std::atomic_bool* cancelled) {
    return isPdfTarget(target, sourcePdf) ? QStringLiteral("isPdf") : writeWholeFile(target, bytes, cancelled);
}

QString writeWholeFile(const QString& target, const QByteArray& bytes, const std::atomic_bool* cancelled) {
    const auto stopped = [cancelled] { return cancelled != nullptr && cancelled->load(); };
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
