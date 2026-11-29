#include "app/update/ReleaseFeed.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>

#include <algorithm>

namespace atlas::app::update {
namespace {

struct Version {
    int major{};
    int minor{};
    int patch{};
    QStringList prerelease;
};

std::optional<Version> parse(QString text) {
    text = text.trimmed();
    if (text.startsWith(QLatin1Char('v')) || text.startsWith(QLatin1Char('V'))) text.remove(0, 1);
    static const QRegularExpression pattern{
        QStringLiteral(R"(^(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)(?:-([0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*))?(?:\+[0-9A-Za-z.-]+)?$)")};
    const auto match = pattern.match(text);
    if (!match.hasMatch()) return std::nullopt;
    Version version;
    version.major = match.captured(1).toInt();
    version.minor = match.captured(2).toInt();
    version.patch = match.captured(3).toInt();
    if (match.hasCaptured(4) && !match.captured(4).isEmpty()) version.prerelease = match.captured(4).split(QLatin1Char('.'));
    return version;
}

bool isNumeric(const QString& identifier) {
    if (identifier.isEmpty()) return false;
    for (const QChar c : identifier) {
        if (!c.isDigit()) return false;
    }
    return true;
}

int compareIdentifiers(const QString& a, const QString& b) {
    const bool numA = isNumeric(a);
    const bool numB = isNumeric(b);
    if (numA && numB) {
        // Compare by length first so long numbers never overflow an int.
        if (a.size() != b.size()) return a.size() < b.size() ? -1 : 1;
        return a.compare(b);
    }
    if (numA != numB) return numA ? -1 : 1; // numeric identifiers rank lower
    return a.compare(b);
}

int sign(int value) { return value < 0 ? -1 : value > 0 ? 1 : 0; }

} // namespace

std::optional<int> compareVersions(const QString& a, const QString& b) {
    const auto left = parse(a);
    const auto right = parse(b);
    if (!left || !right) return std::nullopt;
    if (left->major != right->major) return left->major < right->major ? -1 : 1;
    if (left->minor != right->minor) return left->minor < right->minor ? -1 : 1;
    if (left->patch != right->patch) return left->patch < right->patch ? -1 : 1;
    // A release ranks above any of its pre-releases.
    if (left->prerelease.isEmpty() || right->prerelease.isEmpty()) {
        if (left->prerelease.isEmpty() && right->prerelease.isEmpty()) return 0;
        return left->prerelease.isEmpty() ? 1 : -1;
    }
    const auto count = std::min(left->prerelease.size(), right->prerelease.size());
    for (qsizetype i = 0; i < count; ++i) {
        const int order = compareIdentifiers(left->prerelease.at(i), right->prerelease.at(i));
        if (order != 0) return sign(order);
    }
    if (left->prerelease.size() == right->prerelease.size()) return 0;
    return left->prerelease.size() < right->prerelease.size() ? -1 : 1;
}

std::optional<ReleaseOffer> newestRelease(const QByteArray& releasesJson, const QString& current, const QString& skipped,
                                          bool includePrereleases) {
    const QJsonDocument document = QJsonDocument::fromJson(releasesJson);
    if (!document.isArray()) return std::nullopt;
    std::optional<ReleaseOffer> best;
    for (const QJsonValue& value : document.array()) {
        const QJsonObject release = value.toObject();
        if (release.value(QStringLiteral("draft")).toBool()) continue;
        if (!includePrereleases && release.value(QStringLiteral("prerelease")).toBool()) continue;
        QString version = release.value(QStringLiteral("tag_name")).toString().trimmed();
        if (version.startsWith(QLatin1Char('v')) || version.startsWith(QLatin1Char('V'))) version.remove(0, 1);
        const auto newer = compareVersions(version, current);
        if (!newer || *newer <= 0) continue;
        if (!skipped.isEmpty() && compareVersions(version, skipped).value_or(1) == 0) continue;
        if (best && compareVersions(version, best->version).value_or(0) <= 0) continue;

        ReleaseOffer offer;
        offer.version = version;
        offer.pageUrl = release.value(QStringLiteral("html_url")).toString();
        const QString setupName = QStringLiteral("atlas-reader-%1-setup-x64.exe").arg(version);
        QString setupUrl;
        QString checksumUrl;
        for (const QJsonValue& assetValue : release.value(QStringLiteral("assets")).toArray()) {
            const QJsonObject asset = assetValue.toObject();
            const QString name = asset.value(QStringLiteral("name")).toString();
            const QString url = asset.value(QStringLiteral("browser_download_url")).toString();
            if (!url.startsWith(QLatin1String("https://"))) continue;
            if (name.compare(setupName, Qt::CaseInsensitive) == 0) setupUrl = url;
            else if (name.compare(setupName + QStringLiteral(".sha256"), Qt::CaseInsensitive) == 0) checksumUrl = url;
        }
        // Installing needs both: a setup without its checksum is never run.
        if (!setupUrl.isEmpty() && !checksumUrl.isEmpty()) {
            offer.setupUrl = setupUrl;
            offer.checksumUrl = checksumUrl;
            offer.setupName = setupName;
        }
        best = offer;
    }
    return best;
}

QString checksumFromFile(const QByteArray& contents) {
    const QString text = QString::fromLatin1(contents).trimmed();
    const QString first = text.section(QRegularExpression(QStringLiteral("\\s+")), 0, 0).toLower();
    static const QRegularExpression hex{QStringLiteral("^[0-9a-f]{64}$")};
    return hex.match(first).hasMatch() ? first : QString{};
}

} // namespace atlas::app::update
