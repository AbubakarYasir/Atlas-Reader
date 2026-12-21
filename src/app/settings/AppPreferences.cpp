#include "app/settings/AppPreferences.h"

#include <QGuiApplication>
#include <QCryptographicHash>
#include <QSettings>
#include <QStyleHints>

#include <algorithm>

namespace atlas::app {
namespace {
[[nodiscard]] int normalizedUpdateDays(int days) {
    return days == 0 || days == 1 || days == 3 || days == 7 ? days : 3;
}
} // namespace

namespace {
// Navigation pane panels (Foxit left rail); anything else means "closed".
QString knownNavPanel(const QString& panel) {
    return panel == QStringLiteral("pages") || panel == QStringLiteral("bookmarks") || panel == QStringLiteral("signatures")
               ? panel
               : QString{};
}
} // namespace

AppPreferences::AppPreferences(QString settingsFile, QObject* parent)
    : QObject{parent}, settingsFile_{std::move(settingsFile)} {
    const QSettings settings{settingsFile_, QSettings::IniFormat};
    language_ = normalizedLanguage(settings.value(QStringLiteral("language"), language_).toString());
    themeMode_ = normalizedThemeMode(settings.value(QStringLiteral("theme"), themeMode_).toString());
    touchMode_ = settings.value(QStringLiteral("touchMode"), false).toBool();
    readingColors_ = std::clamp(settings.value(QStringLiteral("readingColors"), 0).toInt(), 0, 3);
    skin_ = settings.value(QStringLiteral("skin"), skin_).toString() == QStringLiteral("classic")
        ? QStringLiteral("classic") : QStringLiteral("colorful");
    // "skinColor" counts DerekSol as 0. Settings from beta.3 have only the old
    // "themeColor", which had no DerekSol entry: shift it by one.
    if (settings.contains(QStringLiteral("skinColor")))
        themeColor_ = std::clamp(settings.value(QStringLiteral("skinColor"), 0).toInt(), 0, kThemeColorCount - 1);
    else if (settings.contains(QStringLiteral("themeColor")))
        themeColor_ = std::clamp(settings.value(QStringLiteral("themeColor"), 0).toInt() + 1, 1, kThemeColorCount - 1);
    ribbonCollapsed_ = settings.value(QStringLiteral("ribbonCollapsed"), false).toBool();
    statusBarMode_ = std::clamp(settings.value(QStringLiteral("statusBarMode"), 0).toInt(), 0, 2);
    bookmarkTextSize_ = std::clamp(settings.value(QStringLiteral("bookmarkTextSize"), kBookmarkTextDefault).toInt(),
                                   kBookmarkTextMin, kBookmarkTextMax);
    wrapBookmarks_ = settings.value(QStringLiteral("wrapBookmarks"), false).toBool();
    recentFiles_ = settings.value(QStringLiteral("recentFiles")).toStringList();
    {
        navPanel_ = knownNavPanel(settings.value(QStringLiteral("navPanel")).toString());
    }
    rightPanel_ = settings.value(QStringLiteral("rightPanel")).toString() == QStringLiteral("search") ? QStringLiteral("search") : QString{};
    defaultPageDisplay_ = std::clamp(settings.value(QStringLiteral("defaultPageDisplay"), 1).toInt(), 0, 3);
    defaultZoom_ = std::clamp(settings.value(QStringLiteral("defaultZoom"), 0).toInt(), 0, 2);
    defaultReadingDirection_ = std::clamp(settings.value(QStringLiteral("defaultReadingDirection"), 0).toInt(), 0, 1);
    rememberPosition_ = settings.value(QStringLiteral("rememberPosition"), true).toBool();
    searchMatchCase_ = settings.value(QStringLiteral("searchMatchCase"), false).toBool();
    searchWholeWords_ = settings.value(QStringLiteral("searchWholeWords"), false).toBool();
    identityName_ = settings.value(QStringLiteral("identityName")).toString();
    identityOrganization_ = settings.value(QStringLiteral("identityOrganization")).toString();
    identityEmail_ = settings.value(QStringLiteral("identityEmail")).toString();
    recheckOnReturn_ = settings.value(QStringLiteral("recheckOnReturn"), true).toBool();
    showDocumentStatus_ = settings.value(QStringLiteral("showDocumentStatus"), true).toBool();
    pinnedFiles_ = settings.value(QStringLiteral("pinnedFiles")).toStringList();
    welcomeShown_ = settings.value(QStringLiteral("welcomeShown"), false).toBool();
    // Earlier builds stored an on/off switch that started off; "on" meant daily.
    updateCheckDays_ = settings.contains(QStringLiteral("updateCheckDays"))
        ? normalizedUpdateDays(settings.value(QStringLiteral("updateCheckDays")).toInt())
        : settings.value(QStringLiteral("autoCheckUpdates"), false).toBool() ? 1 : 3;
    lastUpdateCheck_ = QDateTime::fromString(settings.value(QStringLiteral("lastUpdateCheck")).toString(), Qt::ISODate);
    skippedUpdate_ = settings.value(QStringLiteral("skippedUpdate")).toString();
    navPanelWidth_ = std::clamp(settings.value(QStringLiteral("navPanelWidth"), 240).toInt(), 160, 480);
    trimRecentFiles(recentFiles_);
    applyLayoutDirection();
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] {
        if (themeMode_ == QStringLiteral("system")) emit themeChanged();
    });
#endif
}

QString AppPreferences::normalizedLanguage(const QString& value) {
    const QString code = value.trimmed().toLower();
    if (code == QStringLiteral("ar") || code == QStringLiteral("ur")) return code;
    return QStringLiteral("en");
}

QString AppPreferences::normalizedThemeMode(const QString& value) {
    const QString mode = value.trimmed().toLower();
    if (mode == QStringLiteral("light") || mode == QStringLiteral("dark")) return mode;
    return QStringLiteral("system");
}

void AppPreferences::setLanguage(const QString& language) {
    const QString code = normalizedLanguage(language);
    if (code == language_) return;
    language_ = code;
    applyLayoutDirection();
    save();
    emit languageChanged();
}

void AppPreferences::setThemeMode(const QString& mode) {
    const QString normalized = normalizedThemeMode(mode);
    if (normalized == themeMode_) return;
    themeMode_ = normalized;
    save();
    emit themeChanged();
}

bool AppPreferences::dark() const {
    if (themeMode_ == QStringLiteral("dark")) return true;
    if (themeMode_ == QStringLiteral("light")) return false;
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    return QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
#else
    return false;
#endif
}

void AppPreferences::setTouchMode(bool enabled) {
    if (enabled == touchMode_) return;
    touchMode_ = enabled;
    save();
    emit touchModeChanged();
}

void AppPreferences::setReadingColors(int colors) {
    colors = std::clamp(colors, 0, 3);
    if (colors == readingColors_) return;
    readingColors_ = colors;
    save();
    emit readingColorsChanged();
}

void AppPreferences::setSkin(const QString& skin) {
    const QString normalized = skin == QStringLiteral("classic") ? skin : QStringLiteral("colorful");
    if (normalized == skin_) return;
    skin_ = normalized;
    save();
    emit skinChanged();
}

void AppPreferences::setThemeColor(int index) {
    index = std::clamp(index, 0, kThemeColorCount - 1);
    if (index == themeColor_) return;
    themeColor_ = index;
    save();
    emit skinChanged();
}

void AppPreferences::setRibbonCollapsed(bool collapsed) {
    if (collapsed == ribbonCollapsed_) return;
    ribbonCollapsed_ = collapsed;
    save();
    emit ribbonCollapsedChanged();
}

void AppPreferences::setWrapBookmarks(bool wrap) {
    if (wrap == wrapBookmarks_) return;
    wrapBookmarks_ = wrap;
    save();
    emit wrapBookmarksChanged();
}

void AppPreferences::setBookmarkTextSize(int size) {
    size = std::clamp(size, kBookmarkTextMin, kBookmarkTextMax);
    if (size == bookmarkTextSize_) return;
    bookmarkTextSize_ = size;
    save();
    emit bookmarkTextSizeChanged();
}

void AppPreferences::setStatusBarMode(int mode) {
    mode = std::clamp(mode, 0, 2);
    if (mode == statusBarMode_) return;
    statusBarMode_ = mode;
    save();
    emit statusBarModeChanged();
}

void AppPreferences::setNavPanel(const QString& panel) {
    const QString normalized = knownNavPanel(panel);
    if (normalized == navPanel_) return;
    navPanel_ = normalized;
    save();
    emit navPanelChanged();
}

void AppPreferences::setNavPanelWidth(int width) {
    width = std::clamp(width, 160, 480);
    if (width == navPanelWidth_) return;
    navPanelWidth_ = width;
    save();
    emit navPanelChanged();
}

void AppPreferences::setRightPanel(const QString& panel) {
    const QString normalized = panel == QStringLiteral("search") ? panel : QString{};
    if (normalized == rightPanel_) return;
    rightPanel_ = normalized;
    save();
    emit rightPanelChanged();
}

void AppPreferences::setWelcomeShown(bool value) {
    if (value == welcomeShown_) return;
    welcomeShown_ = value;
    save();
    emit welcomeChanged();
}

void AppPreferences::setAutoCheckUpdates(bool value) {
    if (value == autoCheckUpdates()) return;
    setUpdateCheckDays(value ? 3 : 0);
}

void AppPreferences::setUpdateCheckDays(int days) {
    days = normalizedUpdateDays(days);
    if (days == updateCheckDays_) return;
    updateCheckDays_ = days;
    save();
    emit updatesChanged();
}

void AppPreferences::setLastUpdateCheck(const QDateTime& when) {
    lastUpdateCheck_ = when.toUTC();
    save();
    emit updatesChanged();
}

void AppPreferences::setSkippedUpdate(const QString& version) {
    if (version == skippedUpdate_) return;
    skippedUpdate_ = version;
    save();
    emit updatesChanged();
}

void AppPreferences::setDefaultPageDisplay(int value) {
    value = std::clamp(value, 0, 3);
    if (value == defaultPageDisplay_) return;
    defaultPageDisplay_ = value;
    save();
    emit readingDefaultsChanged();
}

void AppPreferences::setDefaultReadingDirection(int value) {
    value = std::clamp(value, 0, 1);
    if (value == defaultReadingDirection_) return;
    defaultReadingDirection_ = value;
    save();
    emit readingDefaultsChanged();
}

void AppPreferences::setDefaultZoom(int value) {
    value = std::clamp(value, 0, 2);
    if (value == defaultZoom_) return;
    defaultZoom_ = value;
    save();
    emit readingDefaultsChanged();
}

void AppPreferences::setRememberPosition(bool value) {
    if (value == rememberPosition_) return;
    rememberPosition_ = value;
    save();
    emit readingDefaultsChanged();
}

void AppPreferences::setSearchMatchCase(bool value) {
    if (value == searchMatchCase_) return;
    searchMatchCase_ = value;
    save();
    emit searchOptionsChanged();
}

void AppPreferences::setSearchWholeWords(bool value) {
    if (value == searchWholeWords_) return;
    searchWholeWords_ = value;
    save();
    emit searchOptionsChanged();
}

// Identity text is kept exactly as typed (any script; nothing trimmed), but
// capped so a pasted document cannot bloat the settings file.
void AppPreferences::setIdentityName(const QString& value) {
    const QString capped = value.left(256);
    if (capped == identityName_) return;
    identityName_ = capped;
    save();
    emit identityChanged();
}

void AppPreferences::setIdentityOrganization(const QString& value) {
    const QString capped = value.left(256);
    if (capped == identityOrganization_) return;
    identityOrganization_ = capped;
    save();
    emit identityChanged();
}

void AppPreferences::setIdentityEmail(const QString& value) {
    const QString capped = value.left(256);
    if (capped == identityEmail_) return;
    identityEmail_ = capped;
    save();
    emit identityChanged();
}

void AppPreferences::setRecheckOnReturn(bool value) {
    if (value == recheckOnReturn_) return;
    recheckOnReturn_ = value;
    save();
    emit securityChanged();
}

void AppPreferences::setShowDocumentStatus(bool value) {
    if (value == showDocumentStatus_) return;
    showDocumentStatus_ = value;
    save();
    emit securityChanged();
}

void AppPreferences::setPinned(const QString& path, bool pinned) {
    if (pinned == pinnedFiles_.contains(path)) return;
    if (pinned) pinnedFiles_.prepend(path);
    else pinnedFiles_.removeAll(path);
    save();
    emit recentFilesChanged();
}

QVariantMap AppPreferences::positionFor(const QString& path) const {
    if (!rememberPosition_ || path.isEmpty()) return {};
    const QSettings settings{settingsFile_, QSettings::IniFormat};
    const QString key = QStringLiteral("positions/") +
                        QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha1).toHex());
    const QVariantList values = settings.value(key).toList();
    // Four values, then the reading direction (beta.3), then the cover page (beta.4).
    if (values.size() < 4 || values.size() > 6) return {};
    // An INI file gives strings back: convert, or QML's === never matches the
    // saved fit mode and every book reopened at a fixed zoom instead.
    bool ok[4] = {};
    const int page = values.at(0).toInt(&ok[0]);
    const double zoom = values.at(1).toDouble(&ok[1]);
    const int fit = values.at(2).toInt(&ok[2]);
    const int display = values.at(3).toInt(&ok[3]);
    if (!ok[0] || !ok[1] || !ok[2] || !ok[3] || page < 1 || !(zoom > 0)) return {};
    QVariantMap position{{QStringLiteral("page"), page}, {QStringLiteral("zoom"), zoom},
                         {QStringLiteral("fit"), fit}, {QStringLiteral("display"), display}};
    const auto flag = [&values](qsizetype index) {
        const QString text = values.at(index).toString();
        return text == QLatin1String("1") || text == QLatin1String("true");
    };
    if (values.size() >= 5) position.insert(QStringLiteral("rightToLeft"), flag(4));
    if (values.size() == 6) position.insert(QStringLiteral("coverPage"), flag(5));
    return position;
}

void AppPreferences::savePosition(const QString& path, int page, double zoom, int fitMode, int display,
                                  bool rightToLeft, bool coverPage) {
    if (!rememberPosition_ || !persist_ || path.isEmpty()) return;
    QSettings settings{settingsFile_, QSettings::IniFormat};
    const QString key = QStringLiteral("positions/") +
                        QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha1).toHex());
    settings.setValue(key, QVariantList{page, zoom, fitMode, display, rightToLeft ? 1 : 0, coverPage ? 1 : 0});
}

void AppPreferences::addRecentFile(const QString& path) {
    if (path.isEmpty()) return;
    QStringList next = recentFiles_;
    next.removeAll(path);
    next.prepend(path);
    trimRecentFiles(next);
    if (next == recentFiles_) return;
    recentFiles_ = next;
    save();
    emit recentFilesChanged();
}

// Drops the oldest unpinned entries. Pinned files stay and do not count, so
// many pins never keep a newly opened book out of the list.
void AppPreferences::trimRecentFiles(QStringList& files) const {
    int unpinned = 0;
    files.removeIf([&](const QString& path) { return !pinnedFiles_.contains(path) && ++unpinned > kMaxRecentFiles; });
}

void AppPreferences::removeRecentFile(const QString& path) {
    pinnedFiles_.removeAll(path);
    if (recentFiles_.removeAll(path) == 0) return;
    save();
    emit recentFilesChanged();
}

void AppPreferences::clearHistory() {
    QStringList kept;
    for (const QString& path : std::as_const(recentFiles_)) {
        if (pinnedFiles_.contains(path)) kept.append(path);
    }
    recentFiles_ = kept;
    if (persist_) {
        QSettings settings{settingsFile_, QSettings::IniFormat};
        settings.remove(QStringLiteral("positions"));
    }
    save();
    emit recentFilesChanged();
}

bool AppPreferences::hasHistory() const {
    if (std::any_of(recentFiles_.cbegin(), recentFiles_.cend(),
                    [this](const QString& path) { return !pinnedFiles_.contains(path); }))
        return true;
    QSettings settings{settingsFile_, QSettings::IniFormat};
    settings.beginGroup(QStringLiteral("positions"));
    return !settings.childKeys().isEmpty();
}

void AppPreferences::overrideLanguage(const QString& language) {
    language_ = normalizedLanguage(language);
    applyLayoutDirection();
    persist_ = false; // QA/session override: never rewrite the user's choice
    emit languageChanged();
}

void AppPreferences::overrideThemeMode(const QString& mode) {
    themeMode_ = normalizedThemeMode(mode);
    persist_ = false;
    emit themeChanged();
}

void AppPreferences::save() const {
    if (!persist_) return;
    QSettings settings{settingsFile_, QSettings::IniFormat};
    settings.setValue(QStringLiteral("language"), language_);
    settings.setValue(QStringLiteral("theme"), themeMode_);
    settings.setValue(QStringLiteral("touchMode"), touchMode_);
    settings.setValue(QStringLiteral("readingColors"), readingColors_);
    settings.setValue(QStringLiteral("skin"), skin_);
    settings.setValue(QStringLiteral("skinColor"), themeColor_);
    settings.remove(QStringLiteral("themeColor"));
    settings.setValue(QStringLiteral("ribbonCollapsed"), ribbonCollapsed_);
    settings.setValue(QStringLiteral("statusBarMode"), statusBarMode_);
    settings.setValue(QStringLiteral("bookmarkTextSize"), bookmarkTextSize_);
    settings.setValue(QStringLiteral("wrapBookmarks"), wrapBookmarks_);
    settings.setValue(QStringLiteral("recentFiles"), recentFiles_);
    settings.setValue(QStringLiteral("navPanel"), navPanel_);
    settings.setValue(QStringLiteral("navPanelWidth"), navPanelWidth_);
    settings.setValue(QStringLiteral("rightPanel"), rightPanel_);
    settings.setValue(QStringLiteral("defaultPageDisplay"), defaultPageDisplay_);
    settings.setValue(QStringLiteral("defaultZoom"), defaultZoom_);
    settings.setValue(QStringLiteral("defaultReadingDirection"), defaultReadingDirection_);
    settings.setValue(QStringLiteral("rememberPosition"), rememberPosition_);
    settings.setValue(QStringLiteral("searchMatchCase"), searchMatchCase_);
    settings.setValue(QStringLiteral("searchWholeWords"), searchWholeWords_);
    settings.setValue(QStringLiteral("identityName"), identityName_);
    settings.setValue(QStringLiteral("identityOrganization"), identityOrganization_);
    settings.setValue(QStringLiteral("identityEmail"), identityEmail_);
    settings.setValue(QStringLiteral("recheckOnReturn"), recheckOnReturn_);
    settings.setValue(QStringLiteral("showDocumentStatus"), showDocumentStatus_);
    settings.setValue(QStringLiteral("pinnedFiles"), pinnedFiles_);
    settings.setValue(QStringLiteral("welcomeShown"), welcomeShown_);
    settings.setValue(QStringLiteral("updateCheckDays"), updateCheckDays_);
    settings.remove(QStringLiteral("autoCheckUpdates"));
    settings.setValue(QStringLiteral("lastUpdateCheck"), lastUpdateCheck_.isValid() ? lastUpdateCheck_.toString(Qt::ISODate) : QString{});
    settings.setValue(QStringLiteral("skippedUpdate"), skippedUpdate_);
}

void AppPreferences::applyLayoutDirection() const {
    const bool rtl = language_ == QStringLiteral("ar") || language_ == QStringLiteral("ur");
    QGuiApplication::setLayoutDirection(rtl ? Qt::RightToLeft : Qt::LeftToRight);
}

} // namespace atlas::app
