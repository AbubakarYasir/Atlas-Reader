#pragma once

// How this copy of Atlas sits in Windows (ADR-0011): installed or portable,
// and whether it is the PDF reader Windows uses. Windows lets only the user
// choose the default reader, so Atlas opens Settings at its own Default-apps
// page; it never writes the user's choice itself.

#include <QObject>
#include <QString>

namespace atlas::app {

class SystemIntegration final : public QObject {
    Q_OBJECT
    // Windows only; elsewhere every property is false and the buttons hide.
    Q_PROPERTY(bool supported READ supported CONSTANT)
    // Installed by setup (this executable is the one setup registered).
    Q_PROPERTY(bool installed READ installed NOTIFY changed)
    // .pdf opens with Atlas for the signed-in user.
    Q_PROPERTY(bool defaultPdfReader READ defaultPdfReader NOTIFY changed)

public:
    explicit SystemIntegration(QObject* parent = nullptr);

    [[nodiscard]] bool supported() const;
    [[nodiscard]] bool installed() const { return installed_; }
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

private:
    bool installed_{};
    bool allUsers_{};
    bool defaultPdfReader_{};
};

// Windows Settings > Accessibility > Visual effects > Animation effects.
// False when the reader turned animations off; true elsewhere.
[[nodiscard]] bool systemAnimationsEnabled();

} // namespace atlas::app
