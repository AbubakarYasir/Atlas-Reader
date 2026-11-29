#pragma once

// Reading GitHub's release list for Atlas updates (ADR-0011). Pure functions,
// no network: UpdateService fetches, these decide.

#include <QByteArray>
#include <QString>

#include <optional>

namespace atlas::app::update {

// SemVer 2.0 precedence: negative when a < b, 0 when equal, positive when
// a > b. A leading "v" is ignored; build metadata (+…) is ignored. Returns
// std::nullopt when either side is not a version.
[[nodiscard]] std::optional<int> compareVersions(const QString& a, const QString& b);

struct ReleaseOffer {
    QString version;      // "2.0.0-beta.3"
    QString pageUrl;      // release notes on GitHub
    QString setupUrl;     // atlas-reader-<version>-setup-x64.exe (may be empty)
    QString checksumUrl;  // the setup's .sha256 (empty when setupUrl is)
    QString setupName;
};

// The newest published release newer than `current`, or nothing. Drafts are
// ignored; pre-releases count while `includePrereleases` is true. A release
// equal to `skipped` is not offered (a newer one is).
[[nodiscard]] std::optional<ReleaseOffer> newestRelease(const QByteArray& releasesJson, const QString& current,
                                                        const QString& skipped, bool includePrereleases);

// The SHA-256 in a "<hex>  <name>" line, lower case, or "" when malformed.
[[nodiscard]] QString checksumFromFile(const QByteArray& contents);

} // namespace atlas::app::update
