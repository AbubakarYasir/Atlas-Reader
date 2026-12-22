#pragma once

// Update check and in-place install (ADR-0011). Atlas looks for a new version every
// few days, downloads it without a word and installs it when Atlas closes. The only
// other request is GitHub's public release list; the setup is run only after its
// SHA-256 matches the published checksum.

#include "app/update/ReleaseFeed.h"

#include <QFile>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

#include <functional>
#include <memory>
#include <optional>

class QNetworkAccessManager;
class QNetworkReply;

namespace atlas::app {

class AppPreferences;
class SystemIntegration;

class UpdateService final : public QObject {
    Q_OBJECT
    // idle, checking, upToDate, available, failed, downloading, verifying,
    // downloadFailed, ready (downloaded and checked), installing.
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString currentVersion READ currentVersion CONSTANT)
    Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY stateChanged)
    Q_PROPERTY(QString releasePage READ releasePage NOTIFY stateChanged)
    // The offer can be installed from here (installed copy, setup published).
    Q_PROPERTY(bool canInstall READ canInstall NOTIFY stateChanged)
    // What is ready is installed by itself when Atlas closes. Not where Windows would
    // ask for an administrator, and not a second time when that did not work.
    Q_PROPERTY(bool installsOnClose READ installsOnClose NOTIFY stateChanged)
    // A version the reader was told of and has not installed or skipped: the title bar keeps
    // a sign of it. Empty for an update that needs nothing from the reader.
    Q_PROPERTY(QString waitingVersion READ waitingVersion NOTIFY stateChanged)
    // The first start of a newer version.
    Q_PROPERTY(bool justUpdated READ justUpdated CONSTANT)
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
    [[nodiscard]] bool installsOnClose() const;
    [[nodiscard]] QString waitingVersion() const;
    [[nodiscard]] bool justUpdated() const { return justUpdated_; }
    [[nodiscard]] double progress() const { return progress_; }

    // userAsked: Check for Updates was pressed (shows "up to date" and errors).
    Q_INVOKABLE void check(bool userAsked = true);
    // Automatic check when the chosen number of days has passed since the last one.
    Q_INVOKABLE void checkIfDue();
    Q_INVOKABLE void downloadAndInstall();
    // The window of a download that was asked for is closed: it goes on, and Atlas says when it
    // is ready instead of closing by itself.
    Q_INVOKABLE void goOnInBackground();
    // Closing for the update was asked for, but Atlas stays open after all.
    Q_INVOKABLE void stayOpen();
    // Windows is shutting down: a setup started now would be cut off.
    void sessionEnds() { sessionEnds_ = true; }
    // The setup to start as the very last thing, when there is one.
    struct Setup {
        QString program;
        QStringList arguments;
    };
    [[nodiscard]] std::optional<Setup> setupAtExit();

    // How this copy was installed, and what carries the requests: for the tests.
    struct Copy {
        bool installed{};
        bool allUsers{};
    };
    void useForTesting(std::function<Copy()> copy, std::unique_ptr<QNetworkAccessManager> network, const QString& folder);

    Q_INVOKABLE void skipOffered();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void openReleasePage() const;
    Q_INVOKABLE void openWhatsNew() const; // the notes of the version that runs

    static constexpr const char* kReleasesUrl = "https://api.github.com/repos/AbubakarYasir/Atlas-Reader/releases?per_page=30";
    static constexpr const char* kReleasesPage = "https://github.com/AbubakarYasir/Atlas-Reader/releases";

signals:
    void stateChanged();
    void progressChanged();
    // An automatic check has something the reader must do by hand, said once for a version;
    // or a download in the background is ready.
    void updateNoticed(const QString& version, bool ready);

private:
    void setState(const QString& state);
    void finishCheck(QNetworkReply* reply, bool userAsked);
    void startDownload(bool quiet);
    void downloadSetup();
    void verify();
    void downloadEnded(bool cancelled);
    void setupReady();
    void notice(bool ready);
    [[nodiscard]] QString setupFolder() const;

    QString currentVersion_;
    AppPreferences& preferences_;
    std::function<Copy()> copy_;
    QString folder_;
    std::unique_ptr<QNetworkAccessManager> network_;
    QPointer<QNetworkReply> reply_;
    QString state_{QStringLiteral("idle")};
    std::optional<update::ReleaseOffer> offer_;
    QString expectedSha256_;
    QString setupPath_;
    std::unique_ptr<QFile> download_;
    double progress_{};
    bool quiet_{};    // downloading by itself: no word about it, also when it fails
    bool background_{}; // asked for, but its window was closed
    bool justUpdated_{};
    bool relaunch_{}; // Atlas closes for the update and is opened again by setup
    bool sessionEnds_{};
    bool fresh_{}; // just downloaded: when it does not match, another try would not either
};

} // namespace atlas::app
