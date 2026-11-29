#pragma once

// Update check and in-place install (ADR-0011). Offline by default: nothing is
// requested unless the user presses Check for Updates or turned on automatic
// checks. The only request is GitHub's public release list; the setup is run
// only after its SHA-256 matches the published checksum.

#include "app/update/ReleaseFeed.h"

#include <QFile>
#include <QObject>
#include <QPointer>
#include <QString>

#include <memory>

class QNetworkAccessManager;
class QNetworkReply;

namespace atlas::app {

class AppPreferences;
class SystemIntegration;

class UpdateService final : public QObject {
    Q_OBJECT
    // idle, checking, upToDate, available, failed, downloading, verifying,
    // downloadFailed, installing.
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString currentVersion READ currentVersion CONSTANT)
    Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY stateChanged)
    Q_PROPERTY(QString releasePage READ releasePage NOTIFY stateChanged)
    // The offer can be installed from here (installed copy, setup published).
    Q_PROPERTY(bool canInstall READ canInstall NOTIFY stateChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)

public:
    UpdateService(QString currentVersion, AppPreferences& preferences, SystemIntegration& system,
                  QObject* parent = nullptr);
    ~UpdateService() override;

    [[nodiscard]] QString state() const { return state_; }
    [[nodiscard]] QString currentVersion() const { return currentVersion_; }
    [[nodiscard]] QString latestVersion() const { return offer_ ? offer_->version : QString{}; }
    [[nodiscard]] QString releasePage() const;
    [[nodiscard]] bool canInstall() const;
    [[nodiscard]] double progress() const { return progress_; }

    // userAsked: Check for Updates was pressed (shows "up to date" and errors).
    Q_INVOKABLE void check(bool userAsked = true);
    // Automatic check when turned on and the last one was a day or more ago.
    Q_INVOKABLE void checkIfDue();
    Q_INVOKABLE void downloadAndInstall();
    Q_INVOKABLE void skipOffered();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void openReleasePage() const;

    static constexpr const char* kReleasesUrl = "https://api.github.com/repos/AbubakarYasir/Atlas-Reader/releases?per_page=30";
    static constexpr const char* kReleasesPage = "https://github.com/AbubakarYasir/Atlas-Reader/releases";

signals:
    void stateChanged();
    void progressChanged();
    // A newer version was found by an automatic check (the dialog opens).
    void updateFound();

private:
    void setState(const QString& state);
    void finishCheck(QNetworkReply* reply, bool userAsked);
    void downloadSetup();
    void verifyAndRun();

    QString currentVersion_;
    AppPreferences& preferences_;
    SystemIntegration& system_;
    std::unique_ptr<QNetworkAccessManager> network_;
    QPointer<QNetworkReply> reply_;
    QString state_{QStringLiteral("idle")};
    std::optional<update::ReleaseOffer> offer_;
    QString expectedSha256_;
    QString setupPath_;
    std::unique_ptr<QFile> download_;
    double progress_{};
};

} // namespace atlas::app
