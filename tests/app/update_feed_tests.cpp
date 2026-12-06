// Update offers (ADR-0011): SemVer precedence, which release is offered and
// which setup and checksum it installs from. No network.
#include "app/update/ReleaseFeed.h"

#include <iostream>
#include <iterator>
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

} // namespace

int main() {
    try {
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
