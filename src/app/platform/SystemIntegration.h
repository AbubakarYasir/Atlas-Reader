#pragma once

// How this copy of Atlas sits in Windows (ADR-0011): installed or portable,
// and whether it is the PDF reader Windows uses. Windows lets only the user
// choose the default reader, so Atlas opens Settings at its own Default-apps
// page; it never writes the user's choice itself.

#include <QAbstractNativeEventFilter>
#include <QObject>
#include <QString>
#include <QStringList>

namespace atlas::app {

class SystemIntegration final : public QObject, private QAbstractNativeEventFilter {
    Q_OBJECT
    // Windows only; elsewhere every property is false and the buttons hide.
    Q_PROPERTY(bool supported READ supported CONSTANT)
    // Installed by setup (this executable is the one setup registered).
    Q_PROPERTY(bool installed READ installed NOTIFY changed)
    // By an administrator, for everyone on this computer: an update asks for one again.
    Q_PROPERTY(bool allUsers READ installedForAllUsers NOTIFY changed)
    // .pdf opens with Atlas for the signed-in user.
    Q_PROPERTY(bool defaultPdfReader READ defaultPdfReader NOTIFY changed)

    // Settings > Accessibility > Visual effects > Animation effects, as it is now.
    // Off means Atlas draws every change at once.
    Q_PROPERTY(bool animations READ animations NOTIFY animationsChanged)
    // The keyboard in use, as a number that changes with it.
    Q_PROPERTY(qlonglong keyboard READ keyboard NOTIFY keyboardChanged)

public:
    explicit SystemIntegration(QObject* parent = nullptr);
    ~SystemIntegration() override;
    [[nodiscard]] bool animations() const { return animations_; }
    [[nodiscard]] qlonglong keyboard() const { return keyboard_; }
    // What a shortcut is on the keyboard in use (ShortcutKeys.h).
    Q_INVOKABLE QStringList keys(const QString& sequence) const;

    [[nodiscard]] bool supported() const;
    [[nodiscard]] bool installed() const { return installed_; }
    // Atlas, Windows and the screen in a few lines, for a report. No name, no folder, no book.
    Q_INVOKABLE [[nodiscard]] QString details() const;
    // The licences of what Atlas is built with, in a folder beside the program.
    Q_INVOKABLE [[nodiscard]] bool hasNotices() const;
    Q_INVOKABLE [[nodiscard]] bool capsLock() const;
    Q_INVOKABLE void showNotices() const;
    [[nodiscard]] bool defaultPdfReader() const { return defaultPdfReader_; }
    // True when setup installed for every user (Settings page differs).
    [[nodiscard]] bool installedForAllUsers() const { return allUsers_; }

    // Reads the registration again (after the user returns from Settings).
    Q_INVOKABLE void refresh();
    // Opens Settings → Default apps at Atlas's page. False when not possible.
    Q_INVOKABLE bool openDefaultAppsSettings();

    static constexpr const char* kProgId = "AtlasReader.PDF";
    static constexpr const char* kRegisteredName = "Atlas Reader";

signals:
    void changed();
    void animationsChanged();
    void keyboardChanged();

private:
    bool nativeEventFilter(const QByteArray& type, void* message, qintptr* result) override;

    bool animations_{true};
    qlonglong keyboard_{};
    bool installed_{};
    bool allUsers_{};
    bool defaultPdfReader_{};
};

} // namespace atlas::app
