#include "app/platform/SystemIntegration.h"

#include "app/platform/ShortcutKeys.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QScreen>
#include <QSettings>
#include <QSysInfo>
#include <QUrl>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>
#endif

namespace atlas::app {
namespace {

[[maybe_unused]] QString normalizedDirectory(const QString& path) {
    const QFileInfo info{path};
    const QString canonical = info.canonicalFilePath();
    return QDir::cleanPath(canonical.isEmpty() ? info.absoluteFilePath() : canonical).toLower();
}

// The folder setup recorded in this registry hive, or "" when none.
[[maybe_unused]] QString recordedInstallPath(const QString& hive) {
    const QSettings key{hive + QStringLiteral("\\Software\\DerekSol\\Atlas Reader"), QSettings::NativeFormat};
    return key.value(QStringLiteral("InstallPath")).toString();
}

#ifdef Q_OS_WIN
bool atlasIsDefaultForPdf() {
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool uninitialize = SUCCEEDED(init); // S_FALSE also needs a matching call
    bool result = false;
    IApplicationAssociationRegistration* registration = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_ApplicationAssociationRegistration, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(&registration)))) {
        LPWSTR progId = nullptr;
        if (SUCCEEDED(registration->QueryCurrentDefault(L".pdf", AT_FILEEXTENSION, AL_EFFECTIVE, &progId)) && progId) {
            result = QString::fromWCharArray(progId).compare(QLatin1String(SystemIntegration::kProgId), Qt::CaseInsensitive) == 0;
            CoTaskMemFree(progId);
        }
        registration->Release();
    }
    if (uninitialize) CoUninitialize();
    return result;
}
#endif

// False when the reader turned animations off in Windows; true elsewhere.
bool systemAnimationsEnabled() {
#ifdef Q_OS_WIN
    BOOL animations = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0) != FALSE) return animations != FALSE;
#endif
    return true;
}

qlonglong keyboardInUse() {
#ifdef Q_OS_WIN
    return reinterpret_cast<qlonglong>(GetKeyboardLayout(0));
#else
    return 0;
#endif
}

} // namespace

// The registration is not read here: asking Windows costs time that belongs after the first frame.
SystemIntegration::SystemIntegration(QObject* parent) : QObject{parent}, animations_{systemAnimationsEnabled()}, keyboard_{keyboardInUse()} {
    if (auto* app = QCoreApplication::instance()) app->installNativeEventFilter(this);
}

SystemIntegration::~SystemIntegration() {
    if (auto* app = QCoreApplication::instance()) app->removeNativeEventFilter(this);
}

bool SystemIntegration::nativeEventFilter([[maybe_unused]] const QByteArray& type, [[maybe_unused]] void* message, qintptr*) {
#ifdef Q_OS_WIN
    const auto* event = static_cast<const MSG*>(message);
    if (event->message == WM_INPUTLANGCHANGE && keyboard_ != event->lParam) {
        keyboard_ = event->lParam;
        emit keyboardChanged();
    }
    if (event->message == WM_SETTINGCHANGE) {
        const bool now = systemAnimationsEnabled();
        if (now != animations_) {
            animations_ = now;
            emit animationsChanged();
        }
    }
#endif
    return false;
}

QStringList SystemIntegration::keys(const QString& sequence) const {
    return shortcutKeys(sequence, reinterpret_cast<void*>(keyboard_));
}

bool SystemIntegration::supported() const {
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

QString SystemIntegration::details() const {
    QStringList lines{
        QStringLiteral("Atlas Reader %1 (%2)").arg(QCoreApplication::applicationVersion(), !installed_ ? QStringLiteral("portable")
                                                   : allUsers_ ? QStringLiteral("installed for all users") : QStringLiteral("installed")),
        QStringLiteral("%1, %2").arg(QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture()),
        QStringLiteral("Qt %1").arg(QString::fromLatin1(qVersion())),
    };
    if (qobject_cast<QGuiApplication*>(QCoreApplication::instance()) != nullptr) {
        for (const QScreen* screen : QGuiApplication::screens())
            lines.append(QStringLiteral("Screen %1 x %2, %3%").arg(qRound(screen->size().width() * screen->devicePixelRatio()))
                             .arg(qRound(screen->size().height() * screen->devicePixelRatio())).arg(qRound(screen->devicePixelRatio() * 100)));
    }
    return lines.join(QLatin1Char('\n'));
}

static QString noticesFolder() { return QDir{QCoreApplication::applicationDirPath()}.filePath(QStringLiteral("notices")); }
bool SystemIntegration::hasNotices() const { return QFileInfo{noticesFolder()}.isDir(); }
void SystemIntegration::showNotices() const { QDesktopServices::openUrl(QUrl::fromLocalFile(noticesFolder())); }

bool SystemIntegration::capsLock() const {
#ifdef Q_OS_WIN
    return (GetKeyState(VK_CAPITAL) & 1) != 0;
#else
    return false;
#endif
}

void SystemIntegration::refresh() {
#ifdef Q_OS_WIN
    const QString here = normalizedDirectory(QCoreApplication::applicationDirPath());
    const QString user = recordedInstallPath(QStringLiteral("HKEY_CURRENT_USER"));
    const QString machine = recordedInstallPath(QStringLiteral("HKEY_LOCAL_MACHINE"));
    const bool forUser = !user.isEmpty() && normalizedDirectory(user) == here;
    const bool forMachine = !forUser && !machine.isEmpty() && normalizedDirectory(machine) == here;
    const bool isInstalled = forUser || forMachine;
    const bool isDefault = atlasIsDefaultForPdf();
    if (isInstalled == installed_ && forMachine == allUsers_ && isDefault == defaultPdfReader_) return;
    installed_ = isInstalled;
    allUsers_ = forMachine;
    defaultPdfReader_ = isDefault;
    emit changed();
#endif
}

bool SystemIntegration::openDefaultAppsSettings() {
#ifdef Q_OS_WIN
    if (!installed_) return false;
    // Windows 11 opens Atlas's own page; older Windows opens Default apps.
    const wchar_t* uri = allUsers_ ? L"ms-settings:defaultapps?registeredAppMachine=Atlas%20Reader"
                                   : L"ms-settings:defaultapps?registeredAppUser=Atlas%20Reader";
    const auto status = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", uri, nullptr, nullptr, SW_SHOWNORMAL));
    return status > 32;
#else
    return false;
#endif
}

} // namespace atlas::app
