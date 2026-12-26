#include "app/platform/UpdateInProgress.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <qt_windows.h>
#endif

namespace atlas::app {
namespace {
// The same name stands in installer/atlas-reader.iss.
QString noteIn(const QString& profileFolder) { return QDir{profileFolder}.filePath(QStringLiteral("open-after-update.txt")); }
} // namespace

bool updateInProgress() {
#ifdef Q_OS_WIN
    for (const wchar_t* name : {L"AtlasReaderUpdating", L"Global\\AtlasReaderUpdating"}) {
        if (const HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE, name)) {
            CloseHandle(mutex);
            return true;
        }
        if (GetLastError() == ERROR_ACCESS_DENIED) return true; // made by an administrator
    }
#endif
    return false;
}

bool leaveForUpdate(const QString& profileFolder, const QStringList& files) {
    const QString path = noteIn(profileFolder);
    const QFileInfo earlier{path};
    if (earlier.exists() && earlier.birthTime().secsTo(QDateTime::currentDateTime()) > 60) return false;
    QFile note{path};
    if (!note.open(QIODevice::WriteOnly | QIODevice::Append)) return false;
    for (const QString& file : files) note.write(file.toUtf8() + '\n');
    return true;
}

QStringList takeLeftForUpdate(const QString& profileFolder) {
    QFile note{noteIn(profileFolder)};
    if (!note.open(QIODevice::ReadOnly)) return {};
    const QStringList files = QString::fromUtf8(note.read(1024 * 1024)).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    note.close();
    note.remove();
    return files;
}

} // namespace atlas::app
