#include "app/storage/ReplaceFile.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QThread>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <qt_windows.h>
#else
#include <fcntl.h>
#include <filesystem>
#include <unistd.h>
#endif

namespace atlas::app {
namespace {

// Not a .pdf name: a library scan must never take it for a book.
QString setAsideName(const QString& target) { return target + QStringLiteral(".atlas-previous"); }

} // namespace

bool flushToDisk(const QString& path) {
#ifdef Q_OS_WIN
    const std::wstring name = QDir::toNativeSeparators(path).toStdWString();
    const HANDLE file = CreateFileW(name.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_SHARING_VIOLATION; // another program looks at it: not a fault of the drive
    const bool written = FlushFileBuffers(file) != 0;
    const DWORD error = written ? ERROR_SUCCESS : GetLastError();
    CloseHandle(file);
    return written || error == ERROR_INVALID_FUNCTION || error == ERROR_NOT_SUPPORTED; // some network drives have no such call
#else
    const int file = ::open(QFile::encodeName(path).constData(), O_RDONLY);
    if (file < 0) return false;
    const bool written = ::fsync(file) == 0;
    ::close(file);
    return written;
#endif
}

bool replaceFile(const QString& target, const QString& replacement) {
    if (!flushToDisk(replacement)) return false;
#ifdef Q_OS_WIN
    const QString aside = setAsideName(target);
    // Left over from an earlier replacement that did finish.
    if (QFileInfo::exists(target)) QFile::remove(aside);
    const std::wstring to = QDir::toNativeSeparators(target).toStdWString();
    const std::wstring from = QDir::toNativeSeparators(replacement).toStdWString();
    const std::wstring old = QDir::toNativeSeparators(aside).toStdWString();
    const QFileInfo before{target};
    const auto size = before.size();
    const auto changed = before.lastModified();
    // A virus scanner or a program that copies files to the cloud lets go again soon.
    constexpr int attempts = 50; // five seconds
    for (int attempt = 0; attempt < attempts; ++attempt) {
        if (ReplaceFileW(to.c_str(), from.c_str(), old.c_str(), REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr, nullptr) != 0) {
            QFile::remove(aside);
            return true;
        }
        if (GetLastError() != ERROR_SHARING_VIOLATION) break;
        QThread::msleep(100);
        const QFileInfo now{target};
        if (!now.exists() || now.size() != size || now.lastModified() != changed) break; // the other program was writing
    }
    // Windows may have moved the old file away and then failed to bring the new one in.
    returnSetAsideFile(target);
    return false;
#else
    QFile::setPermissions(replacement, QFileInfo{target}.permissions());
    std::error_code error;
    std::filesystem::rename(std::filesystem::path{replacement.toStdU16String()},
                            std::filesystem::path{target.toStdU16String()}, error);
    return !error;
#endif
}

bool returnSetAsideFile(const QString& target) {
    const QString aside = setAsideName(target);
    // Another program may hold the file for a moment.
    for (int attempt = 0; attempt < 10; ++attempt) {
        if (QFileInfo::exists(target)) return true;
        if (!QFileInfo::exists(aside)) return false;
        if (QFile::rename(aside, target)) return true;
        QThread::msleep(100);
    }
    return QFileInfo::exists(target);
}

} // namespace atlas::app
