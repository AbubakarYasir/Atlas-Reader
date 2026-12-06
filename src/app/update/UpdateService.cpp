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
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>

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

} // namespace

UpdateService::UpdateService(QString currentVersion, AppPreferences& preferences, SystemIntegration& system,
                             QObject* parent)
    : QObject{parent}, currentVersion_{std::move(currentVersion)}, preferences_{preferences}, system_{system} {}

UpdateService::~UpdateService() {
    if (reply_) reply_->abort();
}

QString UpdateService::releasePage() const {
    return offer_ && !offer_->pageUrl.isEmpty() ? offer_->pageUrl : QString::fromLatin1(kReleasesPage);
}

bool UpdateService::canInstall() const {
    return offer_.has_value() && !offer_->setupUrl.isEmpty() && system_.installed();
}

void UpdateService::setState(const QString& state) {
    if (state == state_) return;
    state_ = state;
    emit stateChanged();
}

void UpdateService::check(bool userAsked) {
    if (state_ == QStringLiteral("checking") || state_ == QStringLiteral("downloading")
        || state_ == QStringLiteral("verifying") || state_ == QStringLiteral("installing")) {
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
    if (offer_) {
        setState(QStringLiteral("available"));
        if (!userAsked) emit updateFound();
    } else {
        setState(userAsked ? QStringLiteral("upToDate") : QStringLiteral("idle"));
    }
}

void UpdateService::skipOffered() {
    if (offer_) preferences_.setSkippedUpdate(offer_->version);
    offer_.reset();
    setState(QStringLiteral("idle"));
}

void UpdateService::cancel() {
    if (reply_) reply_->abort();
    download_.reset();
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
    if (state_ == QStringLiteral("downloading") || state_ == QStringLiteral("verifying")) return;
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
            setState(reply->error() == QNetworkReply::OperationCanceledError ? QStringLiteral("available")
                                                                              : QStringLiteral("downloadFailed"));
            return;
        }
        downloadSetup();
    });
}

void UpdateService::downloadSetup() {
    const QString folder = QDir{QStandardPaths::writableLocation(QStandardPaths::TempLocation)}.filePath(QStringLiteral("AtlasReaderUpdate"));
    static_cast<void>(QDir{}.mkpath(folder));
    setupPath_ = QDir{folder}.filePath(offer_->setupName);
    QFile::remove(setupPath_);
    download_ = std::make_unique<QFile>(setupPath_);
    if (!download_->open(QIODevice::WriteOnly)) {
        download_.reset();
        setState(QStringLiteral("downloadFailed"));
        return;
    }
    QNetworkRequest setupRequest = makeRequest(offer_->setupUrl, currentVersion_, "application/octet-stream");
    setupRequest.setTransferTimeout(120'000);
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
        const bool written = download_->flush();
        download_->close();
        download_.reset();
        if (reply->error() != QNetworkReply::NoError || !written) {
            QFile::remove(setupPath_);
            setState(reply->error() == QNetworkReply::OperationCanceledError ? QStringLiteral("available")
                                                                              : QStringLiteral("downloadFailed"));
            return;
        }
        verifyAndRun();
    });
}

void UpdateService::verifyAndRun() {
    setState(QStringLiteral("verifying"));
    auto* watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher] {
        watcher->deleteLater();
        if (watcher->result() != expectedSha256_) {
            QFile::remove(setupPath_);
            setState(QStringLiteral("downloadFailed"));
            return;
        }
        // Setup closes Atlas through Restart Manager, updates it in place and
        // starts it again; quitting first leaves nothing for it to close.
        if (!QProcess::startDetached(setupPath_, {QStringLiteral("/SILENT"), QStringLiteral("/SUPPRESSMSGBOXES"),
                                                  QStringLiteral("/NORESTART")})) {
            setState(QStringLiteral("downloadFailed"));
            return;
        }
        setState(QStringLiteral("installing"));
        QTimer::singleShot(300, QCoreApplication::instance(), &QCoreApplication::quit);
    });
    watcher->setFuture(QtConcurrent::run(sha256OfFile, setupPath_)); // never on the interface thread
}

} // namespace atlas::app
