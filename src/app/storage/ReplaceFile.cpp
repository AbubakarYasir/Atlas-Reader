#include "app/storage/ReplaceFile.h"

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
#include <filesystem>
#endif

namespace atlas::app {
namespace {

// Not a .pdf name: a library scan must never take it for a book.
QString setAsideName(const QString& target) { return target + QStringLiteral(".atlas-previous"); }

} // namespace

bool replaceFile(const QString& target, const QString& replacement) {
#ifdef Q_OS_WIN
    const QString aside = setAsideName(target);
    // Left over from an earlier replacement that did finish.
    if (QFileInfo::exists(target)) QFile::remove(aside);
    const std::wstring to = QDir::toNativeSeparators(target).toStdWString();
    const std::wstring from = QDir::toNativeSeparators(replacement).toStdWString();
    const std::wstring old = QDir::toNativeSeparators(aside).toStdWString();
    if (ReplaceFileW(to.c_str(), from.c_str(), old.c_str(), REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr, nullptr) != 0) {
        QFile::remove(aside);
        return true;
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
