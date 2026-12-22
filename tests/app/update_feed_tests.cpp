// Update offers (ADR-0011): SemVer precedence, which release is offered and
// which setup and checksum it installs from, and the update without a word. No network.
#include "app/platform/SystemIntegration.h"
#include "app/platform/UpdateInProgress.h"
#include "app/settings/AppPreferences.h"
#include "app/update/ReleaseFeed.h"
#include "app/update/UpdateService.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTemporaryDir>
#include <QTimer>

#include <algorithm>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>

namespace {

using atlas::app::update::checksumFromFile;
using atlas::app::update::compareVersions;
using atlas::app::update::newestRelease;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

int order(const char* a, const char* b) {
    const auto result = compareVersions(QString::fromLatin1(a), QString::fromLatin1(b));
    if (!result) throw std::runtime_error(std::string("not a version: ") + a + " / " + b);
    return *result;
}

QByteArray release(const char* tag, bool prerelease, bool draft, bool withSetup, bool withChecksum = true) {
    const QString version = QString::fromLatin1(tag).mid(1);
    QString assets;
    if (withSetup) {
        assets += QStringLiteral(R"({"name":"atlas-reader-%1-setup-x64.exe","browser_download_url":"https://github.com/x/%1/setup.exe"})").arg(version);
        if (withChecksum) {
            assets += QStringLiteral(R"(,{"name":"atlas-reader-%1-setup-x64.exe.sha256","browser_download_url":"https://github.com/x/%1/setup.exe.sha256"})").arg(version);
        }
    }
    return QStringLiteral(R"({"tag_name":"%1","prerelease":%2,"draft":%3,"html_url":"https://github.com/x/releases/%1","assets":[%4]})")
        .arg(QString::fromLatin1(tag), prerelease ? QStringLiteral("true") : QStringLiteral("false"),
             draft ? QStringLiteral("true") : QStringLiteral("false"), assets)
        .toUtf8();
}

QByteArray list(std::initializer_list<QByteArray> releases) {
    QByteArray out = "[";
    bool first = true;
    for (const QByteArray& item : releases) {
        if (!first) out += ',';
        out += item;
        first = false;
    }
    return out + ']';
}

// Answers from memory; nothing reaches the network.
class Answer final : public QNetworkReply {
public:
    Answer(const QNetworkRequest& request, QByteArray body, bool found, QObject* parent) : QNetworkReply{parent}, body_{std::move(body)} {
        setRequest(request);
        setUrl(request.url());
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
        if (!found) setError(ContentNotFoundError, QStringLiteral("not found"));
        QTimer::singleShot(0, this, [this] {
            setFinished(true);
            emit finished();
        });
    }
    void abort() override {}
    qint64 bytesAvailable() const override { return body_.size() - at_ + QNetworkReply::bytesAvailable(); }

private:
    qint64 readData(char* data, qint64 size) override {
        const qint64 count = std::min(size, body_.size() - at_);
        std::copy_n(body_.constData() + at_, count, data);
        at_ += count;
        return count == 0 ? -1 : count;
    }
    QByteArray body_;
    qint64 at_{};
};

class Network final : public QNetworkAccessManager {
public:
    std::map<QString, QByteArray> pages;
    int setups{};

private:
    QNetworkReply* createRequest(Operation, const QNetworkRequest& request, QIODevice*) override {
        const QString url = request.url().toString();
        if (url.endsWith(QStringLiteral(".exe"))) ++setups;
        const auto found = pages.find(url);
        return new Answer{request, found == pages.end() ? QByteArray{} : found->second, found != pages.end(), this};
    }
};

struct Try final {
    QTemporaryDir dir;
    atlas::app::AppPreferences preferences{dir.filePath(QStringLiteral("preferences.ini"))};
    atlas::app::SystemIntegration system;
    atlas::app::UpdateService::Copy copy{true, false};
    int notices{};
    bool noticedReady{};
    bool byHand{}; // the reader presses Download and closes the window
    int setups{};
    QString waiting; // what the title bar shows

    // One run of Atlas that looks for updates by itself and is closed.
    std::optional<atlas::app::UpdateService::Setup> day(const QByteArray& setup, const QByteArray& published, QString* state = nullptr,
                                                         const std::function<void(atlas::app::UpdateService&)>& before = {}) {
        atlas::app::UpdateService updates{QStringLiteral("2.0.0-beta.3"), preferences, system};
        auto network = std::make_unique<Network>();
        auto& pages = network->pages;
        const auto* counted = network.get();
        pages[QString::fromLatin1(atlas::app::UpdateService::kReleasesUrl)] = list({release("v2.0.0-beta.4", true, false, true)});
        pages[QStringLiteral("https://github.com/x/2.0.0-beta.4/setup.exe")] = setup;
        pages[QStringLiteral("https://github.com/x/2.0.0-beta.4/setup.exe.sha256")] =
            QCryptographicHash::hash(published, QCryptographicHash::Sha256).toHex() + "  setup.exe";
        updates.useForTesting([this] { return copy; }, std::move(network), dir.filePath(QStringLiteral("update")));
        QObject::connect(&updates, &atlas::app::UpdateService::updateNoticed, [this](const QString&, bool ready) {
            ++notices;
            noticedReady = ready;
        });
        updates.check(byHand);
        if (byHand) {
            QObject::connect(&updates, &atlas::app::UpdateService::stateChanged, &updates, [&updates, asked = false]() mutable {
                if (asked || updates.state() != QStringLiteral("available")) return;
                asked = true;
                updates.downloadAndInstall();
                updates.goOnInBackground();
            }, Qt::QueuedConnection);
        }
        for (QDeadlineTimer limit{5000}; !limit.hasExpired();) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            const QString now = updates.state();
            if (now == QStringLiteral("ready") || now == QStringLiteral("idle") || (now == QStringLiteral("available") && !copy.installed)) break;
        }
        if (before) before(updates);
        if (state) *state = updates.state();
        waiting = updates.waitingVersion();
        setups = counted->setups;
        return updates.setupAtExit();
    }
};

void checkQuietUpdate() {
    using Service = atlas::app::UpdateService;
    const QByteArray setup{"MZ the new version"};
    QString state;
    Try reader;
    auto run = reader.day(setup, setup, &state);
    require(state == QStringLiteral("ready") && reader.notices == 0 && run
                && run->arguments.contains(QStringLiteral("/VERYSILENT")) && run->arguments.contains(QStringLiteral("/NOLAUNCH=1")),
            "Downloaded without a word, installed when Atlas closes, and Atlas stays closed.");
    QFile kept{run->program};
    require(kept.open(QIODevice::ReadOnly) && kept.readAll() == setup, "The setup that was checked.");
    kept.close();
    run = reader.day(setup, setup, &state);
    require(!run && state == QStringLiteral("ready") && reader.setups == 0 && reader.notices == 1 && reader.noticedReady,
            "When that did not work, it is not tried again and again; the reader is told once.");
    static_cast<void>(reader.day(setup, setup));
    require(reader.notices == 1, "Only once.");

    Try shuttingDown;
    require(!shuttingDown.day(setup, setup, nullptr, [](Service& updates) { updates.sessionEnds(); }), "Not while Windows shuts down.");
    require(shuttingDown.day(setup, setup).has_value() && shuttingDown.setups == 0, "The next time, without another download.");

    Try restarted;
    run = restarted.day(setup, setup, nullptr, [](Service& updates) { updates.downloadAndInstall(); });
    require(run && !run->arguments.contains(QStringLiteral("/NOLAUNCH=1")), "Restart to Update opens Atlas again.");
    Try stayed;
    stayed.preferences.setInstallUpdates(false);
    run = stayed.day(setup, setup, &state, [](Service& updates) { updates.downloadAndInstall(); updates.stayOpen(); });
    require(!run && state == QStringLiteral("ready"), "Atlas stayed open after all.");

    Try chooses;
    chooses.preferences.setInstallUpdates(false);
    require(!chooses.day(setup, setup) && chooses.notices == 1 && chooses.noticedReady, "Downloaded; the reader chooses when.");
    Try everyone;
    everyone.copy.allUsers = true;
    require(!everyone.day(setup, setup) && everyone.notices == 1, "No question for an administrator out of nowhere.");
    Try portable;
    portable.copy.installed = false;
    require(!portable.day(setup, setup) && portable.notices == 1 && !portable.noticedReady && portable.setups == 0, "A portable copy downloads nothing.");

    Try damaged;
    require(!damaged.day("MZ something else", setup, &state) && state == QStringLiteral("idle") && damaged.notices == 0
                && !QFile::exists(damaged.dir.filePath(QStringLiteral("update/atlas-reader-2.0.0-beta.4-setup-x64.exe"))),
            "A setup that does not match is thrown away.");
    Try replaced;
    require(!replaced.day(setup, setup, nullptr, [&](Service&) {
        QFile file{replaced.dir.filePath(QStringLiteral("update/atlas-reader-2.0.0-beta.4-setup-x64.exe"))};
        require(file.open(QIODevice::WriteOnly) && file.write("MZ other") > 0, "Changed.");
    }), "A setup changed after the check is not run.");
}

// The sign in the title bar, a download in the background, and the first start afterwards.
void checkWaiting() {
    using Service = atlas::app::UpdateService;
    const QByteArray setup = "MZ the new setup";
    const QString next = QStringLiteral("2.0.0-beta.4");
    Try silent;
    static_cast<void>(silent.day(setup, setup));
    require(silent.waiting.isEmpty(), "An update that installs itself shows no sign.");
    Try portable;
    portable.copy = {false, false};
    static_cast<void>(portable.day(setup, setup));
    require(portable.waiting == next, "One that needs the reader does.");
    {
        Service later{QStringLiteral("2.0.0-beta.3"), portable.preferences, portable.system};
        require(later.state() == QStringLiteral("idle") && later.waitingVersion() == next, "Also at the next start, before anything is looked up.");
        Service newer{next, portable.preferences, portable.system};
        require(newer.waitingVersion().isEmpty(), "Not once it runs.");
    }
    static_cast<void>(portable.day(setup, setup, nullptr, [](Service& updates) { updates.skipOffered(); }));
    require(portable.waiting.isEmpty(), "Not after it was skipped.");

    Try asked;
    asked.copy = {true, true};
    asked.byHand = true;
    QString state;
    require(!asked.day(setup, setup, &state) && state == QStringLiteral("ready") && asked.notices == 1 && asked.noticedReady && asked.waiting == next,
            "Its window was closed: Atlas says that it is ready and does not close by itself.");

    Try first;
    require(!Service(next, first.preferences, first.system).justUpdated(), "A new installation was not updated.");
    first.preferences.setWelcomeShown(true);
    require(!Service(next, first.preferences, first.system).justUpdated(), "The same version again.");
    first.preferences.setLastVersion(QStringLiteral("2.0.0-beta.3"));
    require(Service(next, first.preferences, first.system).justUpdated(), "The first start of a newer one.");
    require(!Service(next, first.preferences, first.system).justUpdated(), "Said once.");
    first.preferences.setLastVersion({});
    require(Service(next, first.preferences, first.system).justUpdated(), "Beta 3 kept no version.");
}

void checkStartDuringUpdate() {
    QTemporaryDir dir;
    require(atlas::app::takeLeftForUpdate(dir.path()).isEmpty(), "Nothing was left.");
    require(atlas::app::leaveForUpdate(dir.path(), {QStringLiteral("C:/كتب/a.pdf")}) && atlas::app::leaveForUpdate(dir.path(), {QStringLiteral("C:/b.pdf#page=3")}),
            "Two starts during one update.");
    require(atlas::app::takeLeftForUpdate(dir.path()) == QStringList{QStringLiteral("C:/كتب/a.pdf"), QStringLiteral("C:/b.pdf#page=3")}
                && atlas::app::takeLeftForUpdate(dir.path()).isEmpty(),
            "Opened once.");
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication app{argc, argv};
    try {
        checkQuietUpdate();
        checkWaiting();
        checkStartDuringUpdate();
        // SemVer 2.0 §11 example order.
        const char* ordered[] = {"1.0.0-alpha", "1.0.0-alpha.1", "1.0.0-alpha.beta", "1.0.0-beta", "1.0.0-beta.2",
                                 "1.0.0-beta.11", "1.0.0-rc.1", "1.0.0", "2.0.0-beta.2", "2.0.0-beta.3", "2.0.0", "2.0.1", "2.1.0", "10.0.0"};
        for (std::size_t i = 0; i + 1 < std::size(ordered); ++i) {
            require(order(ordered[i], ordered[i + 1]) < 0, std::string(ordered[i]) + " must be older than " + ordered[i + 1]);
            require(order(ordered[i + 1], ordered[i]) > 0, "Precedence must be symmetric.");
        }
        require(order("v2.0.0-beta.3", "2.0.0-beta.3") == 0, "A leading v is ignored.");
        require(order("2.0.0+build.7", "2.0.0") == 0, "Build metadata is ignored.");
        require(order("2.0.0-beta.3.1", "2.0.0-beta.3") > 0 && order("2.0.0-beta.4", "2.0.0-beta.3.1") > 0
                    && order("2.0.0-beta.3+1", "2.0.0-beta.3") == 0,
                "An update to a beta (beta.3.1) outranks that beta; build metadata (+1) does not.");
        require(!compareVersions(QStringLiteral("2.0"), QStringLiteral("2.0.0")), "An incomplete version is rejected.");
        require(!compareVersions(QStringLiteral("latest"), QStringLiteral("2.0.0")), "A word is not a version.");
        require(order("2.0.0-beta.3.1-n6-review.1", "2.0.0-beta.3.1") > 0 && order("2.0.0-beta.4", "2.0.0-beta.3.1-n6-review.1") > 0,
                "A review build is newer than the beta it came from and is offered the next one.");
        require(order("2.0.0-beta.99999999999999999999", "2.0.0-beta.100000000000000000000") < 0, "Long numbers do not overflow.");

        const QString current = QStringLiteral("2.0.0-beta.2");
        const QByteArray feed = list({release("v2.0.0-beta.4", true, true, true),   // draft: never offered
                                      release("v2.0.0-beta.3", true, false, true),
                                      release("v2.0.0-beta.2", true, false, true),
                                      release("v1.9.0", false, false, true)});
        auto offer = newestRelease(feed, current, {}, true);
        require(offer && offer->version == QStringLiteral("2.0.0-beta.3"), "The newest published release is offered.");
        require(offer->setupUrl.endsWith(QStringLiteral("2.0.0-beta.3/setup.exe")), "Its setup is found.");
        require(offer->checksumUrl.endsWith(QStringLiteral(".sha256")), "Its checksum is found.");
        require(offer->setupName == QStringLiteral("atlas-reader-2.0.0-beta.3-setup-x64.exe"), "Setup name follows the version.");
        require(offer->pageUrl.contains(QStringLiteral("v2.0.0-beta.3")), "Release notes link is kept.");

        require(!newestRelease(feed, current, {}, false), "Stable channel ignores pre-releases.");
        require(!newestRelease(feed, QStringLiteral("2.0.0-beta.3"), {}, true), "Nothing newer means no offer.");
        require(!newestRelease(feed, current, QStringLiteral("2.0.0-beta.3"), true), "A skipped version is not offered again.");
        const QByteArray newer = list({release("v2.0.0-beta.4", true, false, true), release("v2.0.0-beta.3", true, false, true)});
        offer = newestRelease(newer, current, QStringLiteral("2.0.0-beta.3"), true);
        require(offer && offer->version == QStringLiteral("2.0.0-beta.4"), "A version newer than the skipped one is offered.");

        offer = newestRelease(list({release("v2.0.0-beta.3", true, false, true, false)}), current, {}, true);
        require(offer && offer->setupUrl.isEmpty() && offer->checksumUrl.isEmpty(),
                "A setup without its checksum is never offered for installing.");
        offer = newestRelease(list({release("v2.0.0-beta.3", true, false, false)}), current, {}, true);
        require(offer && offer->setupUrl.isEmpty(), "A release without a setup still links to its page.");
        require(!newestRelease("{\"message\":\"rate limited\"}", current, {}, true), "An error body offers nothing.");
        require(!newestRelease("not json", current, {}, true), "Garbage offers nothing.");
        const QByteArray http = R"([{"tag_name":"v2.0.0-beta.3","prerelease":true,"draft":false,"assets":[
            {"name":"atlas-reader-2.0.0-beta.3-setup-x64.exe","browser_download_url":"http://example.org/setup.exe"},
            {"name":"atlas-reader-2.0.0-beta.3-setup-x64.exe.sha256","browser_download_url":"https://example.org/setup.exe.sha256"}]}])";
        offer = newestRelease(http, current, {}, true);
        require(offer && offer->setupUrl.isEmpty(), "A setup offered over plain HTTP is ignored.");

        const QByteArray hash = "0123456789abcdef0123456789abcdef0123456789ABCDEF0123456789abcdef";
        require(checksumFromFile(hash + "  atlas-reader-2.0.0-beta.3-setup-x64.exe\r\n") == QString::fromLatin1(hash).toLower(),
                "A sha256sum line gives its hash in lower case.");
        require(checksumFromFile("abc  file.exe").isEmpty(), "A short hash is rejected.");
        require(checksumFromFile("").isEmpty(), "An empty file is rejected.");
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << "update feed: all checks passed\n";
    return 0;
}
