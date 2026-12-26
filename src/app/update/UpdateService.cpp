#include "app/update/UpdateService.h"

#include "app/platform/SystemIntegration.h"
#include "app/settings/AppPreferences.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFutureWatcher>
#include <QNetworkAccessManager>
#include <QNetworkInformation>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>

#include <utility>

namespace atlas::app {
namespace {

QNetworkRequest makeRequest(const QString& url, const QString& version, const char* accept) {
    QNetworkRequest request{QUrl{url}};
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("AtlasReader/%1").arg(version));
    request.setRawHeader("Accept", accept);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(30'000);
    return request;
}

QString sha256OfFile(const QString& path) {
    QFile file{path};
    if (!file.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash{QCryptographicHash::Sha256};
    if (!hash.addData(&file)) return {};
    return QString::fromLatin1(hash.result().toHex());
}

// A connection where every megabyte costs is not used for downloads nobody asked for.
bool paidByAmount() {
    static const bool known = QNetworkInformation::loadBackendByFeatures(QNetworkInformation::Feature::Metered);
    return known && QNetworkInformation::instance()->isMetered();
}

} // namespace

UpdateService::UpdateService(QString currentVersion, AppPreferences& preferences, SystemIntegration& system,
                             QObject* parent)
    : QObject{parent}, currentVersion_{std::move(currentVersion)}, preferences_{preferences},
      copy_{[&system] { return Copy{system.installed(), system.installedForAllUsers()}; }},
      folder_{QDir{QStandardPaths::writableLocation(QStandardPaths::TempLocation)}.filePath(QStringLiteral("AtlasReaderUpdate"))} {
    // Before beta 4 no version was kept, so an empty one in a used profile is an older Atlas.
    const QString last = preferences_.lastVersion();
    justUpdated_ = preferences_.welcomeShown() && (last.isEmpty() || update::compareVersions(last, currentVersion_).value_or(0) < 0);
    preferences_.setLastVersion(currentVersion_);
}

UpdateService::~UpdateService() {
    if (reply_) {
        reply_->disconnect(this);
        reply_->abort();
    }
}

void UpdateService::useForTesting(std::function<Copy()> copy, std::unique_ptr<QNetworkAccessManager> network, const QString& folder) {
    copy_ = std::move(copy);
    network_ = std::move(network);
    folder_ = folder;
}

QString UpdateService::releasePage() const {
    return offer_ && !offer_->pageUrl.isEmpty() ? offer_->pageUrl : QString::fromLatin1(kReleasesPage);
}

bool UpdateService::canInstall() const {
    return offer_.has_value() && !offer_->setupUrl.isEmpty() && copy_().installed;
}

bool UpdateService::installsOnClose() const {
    return state_ == QStringLiteral("ready") && preferences_.installUpdates() && !copy_().allUsers
        && preferences_.triedUpdate() != offer_->version;
}

QString UpdateService::waitingVersion() const {
    if (offer_) {
        const bool byItself = quiet_ && (state_ == QStringLiteral("downloading") || state_ == QStringLiteral("verifying"));
        if (!byItself && !installsOnClose()) return offer_->version;
    }
    const QString told = preferences_.noticedUpdate();
    if (installsOnClose() || told == preferences_.skippedUpdate()) return {};
    return update::compareVersions(currentVersion_, told).value_or(0) < 0 ? told : QString{};
}

void UpdateService::goOnInBackground() {
    if (!quiet_ && (state_ == QStringLiteral("downloading") || state_ == QStringLiteral("verifying"))) background_ = true;
}

void UpdateService::openWhatsNew() const {
    QDesktopServices::openUrl(QUrl{QString::fromLatin1(kReleasesPage) + QStringLiteral("/tag/v") + currentVersion_});
}

void UpdateService::setState(const QString& state) {
    if (state == state_) return;
    state_ = state;
    emit stateChanged();
}

void UpdateService::check(bool userAsked) {
    if (state_ == QStringLiteral("checking") || state_ == QStringLiteral("downloading")
        || state_ == QStringLiteral("ready") || state_ == QStringLiteral("verifying") || state_ == QStringLiteral("installing")) {
        return;
    }
    if (!network_) network_ = std::make_unique<QNetworkAccessManager>();
    offer_.reset();
    setState(QStringLiteral("checking"));
    QNetworkReply* reply = network_->get(makeRequest(QString::fromLatin1(kReleasesUrl), currentVersion_, "application/vnd.github+json"));
    reply_ = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, userAsked] { finishCheck(reply, userAsked); });
}

void UpdateService::checkIfDue() {
    if (!preferences_.welcomeShown()) return; // the first-start choice comes first
    const qint64 days = preferences_.updateCheckDays();
    if (days <= 0) return;
    const QDateTime last = preferences_.lastUpdateCheck();
    if (last.isValid() && last.secsTo(QDateTime::currentDateTimeUtc()) < days * 24 * 60 * 60) return;
    check(false);
}

void UpdateService::finishCheck(QNetworkReply* reply, bool userAsked) {
    reply->deleteLater();
    if (reply_ == reply) reply_ = nullptr;
    if (reply->error() == QNetworkReply::OperationCanceledError) {
        setState(QStringLiteral("idle"));
        return;
    }
    preferences_.setLastUpdateCheck(QDateTime::currentDateTimeUtc());
    if (reply->error() != QNetworkReply::NoError) {
        setState(userAsked ? QStringLiteral("failed") : QStringLiteral("idle"));
        return;
    }
    // Pre-releases count while Atlas itself is one (the beta channel).
    const bool beta = currentVersion_.contains(QLatin1Char('-'));
    offer_ = update::newestRelease(reply->readAll(), currentVersion_,
                                   userAsked ? QString{} : preferences_.skippedUpdate(), beta);
    if (!offer_) {
        QDir{setupFolder()}.removeRecursively(); // what an earlier update left
        setState(userAsked ? QStringLiteral("upToDate") : QStringLiteral("idle"));
        return;
    }
    setState(QStringLiteral("available"));
    if (userAsked) return;
    if (canInstall() && !paidByAmount()) startDownload(true);
    else notice(false);
}

// Once for each version, and only when it does not install itself.
void UpdateService::notice(bool ready) {
    if (preferences_.noticedUpdate() == offer_->version) return;
    preferences_.setNoticedUpdate(offer_->version);
    emit updateNoticed(offer_->version, ready);
}

void UpdateService::skipOffered() {
    if (offer_) preferences_.setSkippedUpdate(offer_->version);
    offer_.reset();
    setState(QStringLiteral("idle"));
}

void UpdateService::cancel() {
    if (state_ == QStringLiteral("ready")) return;
    download_.reset();
    if (reply_) reply_->abort();
    if (!setupPath_.isEmpty()) QFile::remove(setupPath_);
    setState(offer_ ? QStringLiteral("available") : QStringLiteral("idle"));
}

void UpdateService::openReleasePage() const {
    QDesktopServices::openUrl(QUrl{releasePage()});
}

void UpdateService::downloadAndInstall() {
    if (!canInstall()) {
        openReleasePage();
        return;
    }
    if (state_ == QStringLiteral("ready")) setupReady();
    else if (state_ != QStringLiteral("downloading") && state_ != QStringLiteral("verifying")) startDownload(false);
}

QString UpdateService::setupFolder() const { return folder_; }

void UpdateService::startDownload(bool quiet) {
    quiet_ = quiet;
    background_ = false;
    progress_ = 0;
    emit progressChanged();
    setState(QStringLiteral("downloading"));
    // The published checksum first: a setup is never downloaded without one.
    QNetworkReply* reply = network_->get(makeRequest(offer_->checksumUrl, currentVersion_, "application/octet-stream"));
    reply_ = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        if (reply_ == reply) reply_ = nullptr;
        expectedSha256_ = reply->error() == QNetworkReply::NoError ? update::checksumFromFile(reply->read(4096)) : QString{};
        if (expectedSha256_.isEmpty()) {
            downloadEnded(reply->error() == QNetworkReply::OperationCanceledError);
            return;
        }
        static_cast<void>(QDir{}.mkpath(setupFolder()));
        setupPath_ = QDir{setupFolder()}.filePath(offer_->setupName);
        // Downloaded earlier and not installed yet.
        if (QFile::exists(setupPath_)) verify();
        else downloadSetup();
    });
}

// Not downloaded: said when the reader asked for it, tried again another day when not.
void UpdateService::downloadEnded(bool cancelled) {
    if (!setupPath_.isEmpty()) QFile::remove(setupPath_);
    setState(cancelled ? QStringLiteral("available") : quiet_ ? QStringLiteral("idle") : QStringLiteral("downloadFailed"));
}

void UpdateService::downloadSetup() {
    setState(QStringLiteral("downloading"));
    download_ = std::make_unique<QFile>(setupPath_);
    if (!download_->open(QIODevice::WriteOnly)) {
        download_.reset();
        downloadEnded(false);
        return;
    }
    QNetworkRequest setupRequest = makeRequest(offer_->setupUrl, currentVersion_, "application/octet-stream");
    setupRequest.setTransferTimeout(120'000);
    if (quiet_) setupRequest.setPriority(QNetworkRequest::LowPriority);
    QNetworkReply* reply = network_->get(setupRequest);
    reply_ = reply;
    connect(reply, &QNetworkReply::readyRead, this, [this, reply] {
        if (download_) download_->write(reply->readAll());
    });
    connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64 total) {
        progress_ = total > 0 ? static_cast<double>(received) / static_cast<double>(total) : 0.0;
        emit progressChanged();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        if (reply_ == reply) reply_ = nullptr;
        if (!download_) return; // cancelled
        download_->write(reply->readAll());
        const bool written = download_->flush() && download_->error() == QFileDevice::NoError;
        download_.reset();
        if (reply->error() != QNetworkReply::NoError || !written) {
            downloadEnded(reply->error() == QNetworkReply::OperationCanceledError);
            return;
        }
        fresh_ = true;
        verify();
    });
}

void UpdateService::verify() {
    setState(QStringLiteral("verifying"));
    auto* watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, fresh = std::exchange(fresh_, false)] {
        watcher->deleteLater();
        if (watcher->result() == expectedSha256_) {
            setState(QStringLiteral("ready"));
            if (background_) emit updateNoticed(offer_->version, true);
            else if (!quiet_) setupReady();
            else if (!installsOnClose()) notice(true);
        } else if (fresh) {
            downloadEnded(false);
        } else { // left unfinished by an earlier try
            QFile::remove(setupPath_);
            downloadSetup();
        }
    });
    watcher->setFuture(QtConcurrent::run(sha256OfFile, setupPath_)); // never on the interface thread
}

// Atlas closes, setup updates it in place and opens it again.
void UpdateService::setupReady() {
    relaunch_ = true;
    setState(QStringLiteral("installing"));
    QTimer::singleShot(300, QCoreApplication::instance(), &QCoreApplication::quit);
}

void UpdateService::stayOpen() {
    if (state_ != QStringLiteral("installing")) return;
    relaunch_ = false;
    setState(QStringLiteral("ready"));
}

std::optional<UpdateService::Setup> UpdateService::setupAtExit() {
    if (sessionEnds_ || (!relaunch_ && !installsOnClose())) return std::nullopt;
    if (sha256OfFile(setupPath_) != expectedSha256_) return std::nullopt; // changed since it was checked
    preferences_.setTriedUpdate(offer_->version);
    QStringList arguments{relaunch_ ? QStringLiteral("/SILENT") : QStringLiteral("/VERYSILENT"), QStringLiteral("/SUPPRESSMSGBOXES"),
                          QStringLiteral("/NORESTART")};
    if (!relaunch_) arguments.append(QStringLiteral("/NOLAUNCH=1"));
    return Setup{setupPath_, arguments};
}

} // namespace atlas::app
