#include "app/settings/AppPreferences.h"

#include "app/annotations/AnnotationStyle.h"
#include "core/reader/TextSearch.h"

#include <QGuiApplication>
#include <QScreen>
#include <QColor>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMetaProperty>
#include <QRegularExpression>
#include <QSettings>
#include <QUrl>
#include <QStyleHints>

#include <algorithm>
#include <cmath>

namespace atlas::app {
namespace {
// A number as saved. One that cannot be read, in a damaged file, is the usual one again.
template <typename Number>
[[nodiscard]] Number numberIn(const QSettings& settings, const QString& key, Number usual, Number least, Number most) {
    bool read = false;
    const double saved = settings.value(key, usual).toDouble(&read);
    return read && std::isfinite(saved) ? static_cast<Number>(std::clamp(saved, static_cast<double>(least), static_cast<double>(most))) : usual;
}

[[nodiscard]] int normalizedUpdateDays(int days) {
    return days == 0 || days == 1 || days == 3 || days == 7 ? days : 3;
}
} // namespace

namespace {
// Navigation pane panels (Foxit left rail); anything else means "closed".
QString knownNavPanel(const QString& panel) {
    return panel == QStringLiteral("pages") || panel == QStringLiteral("bookmarks") || panel == QStringLiteral("signatures")
                   || panel == QStringLiteral("comments")
               ? panel
               : QString{};
}

QString knownRightPanel(const QString& panel) {
    return panel == QStringLiteral("search") || panel == QStringLiteral("format") ? panel : QString{};
}

constexpr const char* styledTools[] = {"pencil",  "marker",    "highlight", "underline", "strikeout", "squiggly",
                                       "line",    "arrow",     "rectangle", "ellipse",   "polygon",   "polyline",
                                       "cloud",   "note",      "typewriter", "textbox",  "callout",   "areaHighlight", "arc",
                                       "replaceText", "insertText"};

// `changes` over `style`; what is missing or makes no sense is left as it was.
QVariantMap changedStyle(const QString& tool, const QVariantMap& style, const QVariantMap& changes) {
    auto look = firstLookOf(tool);
    if (!look) return style;
    applyStyle(*look, style);
    applyStyle(*look, changes);
    if (tool == QStringLiteral("cloud") && look->cloud <= 0) look->cloud = 1;
    QVariantMap out = styleOf(*look);
    // Whole numbers as the reader wrote them, within what can be drawn.
    const auto number = [&](const QString& key, double least, double most) {
        bool ok = false;
        const double value = changes.value(key).toDouble(&ok);
        out.insert(key, ok && std::isfinite(value) ? std::clamp(value, least, most) : style.value(key, out.value(key)));
    };
    number(QStringLiteral("width"), 0.25, 72.0);
    if (const QString name = style.value(QStringLiteral("name")).toString().simplified().left(40); !name.isEmpty()) out.insert(QStringLiteral("name"), name);
    number(QStringLiteral("opacity"), 0.1, tool == QStringLiteral("marker") ? 0.9 : 1.0);
    if (look->kind == annotations::Kind::freeText) number(QStringLiteral("fontSize"), 4.0, 144.0);
    return out;
}

// Colours are stored as "#rrggbb", and no colour as nothing. `style` tells which parts are colours.
QVariantMap withColors(const QVariantMap& style, QVariantMap stored) {
    for (auto part = stored.begin(); part != stored.end(); ++part) {
        if (style.value(part.key()).typeId() != QMetaType::QColor) continue;
        *part = part->toString().isEmpty() ? QColor{Qt::transparent} : QColor{part->toString()};
    }
    return stored;
}
QVariant storedPart(const QVariant& part) {
    if (part.typeId() != QMetaType::QColor) return part;
    return part.value<QColor>().alpha() > 0 ? part.value<QColor>().name() : QString{};
}

QVariantMap cleanColorNames(const QVariantMap& names) {
    static const QRegularExpression color{QStringLiteral("^#[0-9a-f]{6}$")};
    QVariantMap out;
    for (auto name = names.cbegin(); name != names.cend(); ++name) {
        const QString text = name->toString().simplified().left(40);
        if (const QString key = name.key().toLower(); !text.isEmpty() && color.match(key).hasMatch()) out.insert(key, text);
    }
    return out;
}

QVariantMap cleanSummary(const QVariantMap& choices) {
    const auto oneOf = [&choices](const char* key, const QStringList& known, const QString& usual) {
        const QString given = choices.value(QLatin1String(key)).toString();
        return known.contains(given) ? given : usual;
    };
    const bool inches = QLocale::system().measurementSystem() == QLocale::ImperialUSSystem;
    return {{QStringLiteral("type"), oneOf("type", {QStringLiteral("pdf"), QStringLiteral("csv")}, QStringLiteral("pdf"))},
            {QStringLiteral("paper"), oneOf("paper", {QStringLiteral("A3"), QStringLiteral("A4"), QStringLiteral("A5"), QStringLiteral("Letter"), QStringLiteral("Legal")},
                                            inches ? QStringLiteral("Letter") : QStringLiteral("A4"))},
            {QStringLiteral("size"), oneOf("size", {QStringLiteral("small"), QStringLiteral("medium"), QStringLiteral("large")}, QStringLiteral("medium"))},
            {QStringLiteral("open"), choices.value(QStringLiteral("open"), true).toBool()}};
}

QVariantMap storedChoices(const QSettings& settings, const QString& group, const QStringList& keys) {
    QVariantMap choices;
    for (const QString& key : keys) {
        if (const QString stored = group + u'/' + key; settings.contains(stored)) choices.insert(key, settings.value(stored));
    }
    return choices;
}

QVariantMap cleanAutoBookmarks(const QVariantMap& choices) {
    return {{QStringLiteral("beginWith"), choices.value(QStringLiteral("beginWith")).toString().simplified().left(1000)},
            {QStringLiteral("leaveOut"), choices.value(QStringLiteral("leaveOut")).toString().simplified().left(1000)},
            {QStringLiteral("before"), choices.value(QStringLiteral("before"), false).toBool()},
            {QStringLiteral("noRepeats"), choices.value(QStringLiteral("noRepeats"), true).toBool()},
            {QStringLiteral("plain"), choices.value(QStringLiteral("plain"), false).toBool()},
            {QStringLiteral("matchCase"), choices.value(QStringLiteral("matchCase"), false).toBool()}};
}

QString knownBookmarkZoom(const QString& zoom) {
    return QStringList{QStringLiteral("actual"), QStringLiteral("page"), QStringLiteral("width"), QStringLiteral("visible")}.contains(zoom) ? zoom : QString{};
}

QVariantMap cleanBookmarkLook(const QVariantMap& look) {
    const QColor color{look.value(QStringLiteral("color")).toString()};
    return {{QStringLiteral("bold"), look.value(QStringLiteral("bold")).toBool()}, {QStringLiteral("italic"), look.value(QStringLiteral("italic")).toBool()},
            {QStringLiteral("color"), color.isValid() && color.alpha() > 0 ? color.name() : QString{}}};
}
} // namespace

AppPreferences::AppPreferences(QString settingsFile, QObject* parent)
    : QObject{parent}, settingsFile_{std::move(settingsFile)} {
    const QSettings settings{settingsFile_, QSettings::IniFormat};
    if (const QString saved = settings.value(QStringLiteral("language")).toString(); !saved.isEmpty() && saved != languageChoice_)
        languageChoice_ = normalizedLanguage(saved);
    language_ = languageChoice_ == QStringLiteral("system") ? windowsLanguage() : languageChoice_;
    themeMode_ = normalizedThemeMode(settings.value(QStringLiteral("theme"), themeMode_).toString());
    touchMode_ = settings.value(QStringLiteral("touchMode"), false).toBool();
    readingColors_ = numberIn(settings, QStringLiteral("readingColors"), 0, 0, 7);
    for (const auto& [key, color] : {std::pair{QStringLiteral("ownPaper"), &ownPaper_}, std::pair{QStringLiteral("ownInk"), &ownInk_}}) {
        if (const QColor saved{settings.value(key).toString()}; saved.isValid()) *color = saved.name();
    }
    pageGaps_ = settings.value(QStringLiteral("pageGaps"), true).toBool();
    skin_ = settings.value(QStringLiteral("skin"), skin_).toString() == QStringLiteral("classic")
        ? QStringLiteral("classic") : QStringLiteral("colorful");
    // "skinColor" counts DerekSol as 0. Settings from beta.3 have only the old
    // "themeColor", which had no DerekSol entry: shift it by one.
    if (settings.contains(QStringLiteral("skinColor")))
        themeColor_ = std::clamp(settings.value(QStringLiteral("skinColor"), 0).toInt(), 0, kThemeColorCount - 1);
    else if (settings.contains(QStringLiteral("themeColor")))
        themeColor_ = std::clamp(settings.value(QStringLiteral("themeColor"), 0).toInt() + 1, 1, kThemeColorCount - 1);
    ribbonCollapsed_ = settings.value(QStringLiteral("ribbonCollapsed"), false).toBool();
    statusBarMode_ = numberIn(settings, QStringLiteral("statusBarMode"), 0, 0, 2);
    bookmarkTextSize_ = std::clamp(settings.value(QStringLiteral("bookmarkTextSize"), kBookmarkTextDefault).toInt(),
                                   kBookmarkTextMin, kBookmarkTextMax);
    libraryCards_ = settings.value(QStringLiteral("libraryCards"), false).toBool();
    hideBookmarksAfterUse_ = settings.value(QStringLiteral("hideBookmarksAfterUse"), false).toBool();
    wrapBookmarks_ = settings.value(QStringLiteral("wrapBookmarks"), false).toBool();
    bookmarkZoom_ = knownBookmarkZoom(settings.value(QStringLiteral("bookmarkZoom")).toString());
    bookmarkLook_ = cleanBookmarkLook({{QStringLiteral("bold"), settings.value(QStringLiteral("bookmarkBold"))},
                                       {QStringLiteral("italic"), settings.value(QStringLiteral("bookmarkItalic"))},
                                       {QStringLiteral("color"), settings.value(QStringLiteral("bookmarkColor"))}});
    recentFiles_ = settings.value(QStringLiteral("recentFiles")).toStringList();
    recentLimit_ = numberIn(settings, QStringLiteral("recentLimit"), 20, 0, 100);
    const QStringList dates = settings.value(QStringLiteral("recentDates")).toStringList();
    for (qsizetype i = 0; i < std::min(dates.size(), recentFiles_.size()); ++i) recentDates_.insert(recentFiles_[i], dates[i]);
    {
        navPanel_ = knownNavPanel(settings.value(QStringLiteral("navPanel")).toString());
    }
    rightPanel_ = knownRightPanel(settings.value(QStringLiteral("rightPanel")).toString());
    rightPanelWidth_ = numberIn(settings, QStringLiteral("rightPanelWidth"), 300, 260, 560);
    for (const char* tool : styledTools) {
        const QString name = QString::fromLatin1(tool);
        const QVariantMap start = styleOf(*firstLookOf(name));
        QVariantMap chosen;
        for (const auto& key : start.keys()) {
            if (const QVariant value = settings.value(QStringLiteral("tools/%1/%2").arg(name, key)); value.isValid()) chosen.insert(key, value);
        }
        toolStyles_.insert(name, changedStyle(name, start, withColors(start, chosen)));
        QVariantList saved;
        for (const QString& line : settings.value(QStringLiteral("savedStyles/") + name).toStringList()) {
            const QVariantMap look = QJsonDocument::fromJson(line.toUtf8()).object().toVariantMap();
            if (saved.size() >= maxSavedStyles || look.isEmpty()) continue;
            QVariantMap named = start;
            named.insert(QStringLiteral("name"), look.value(QStringLiteral("name")));
            saved.append(changedStyle(name, named, withColors(start, look)));
        }
        if (!saved.isEmpty()) savedStyles_.insert(name, saved);
    }
    QVariantMap names;
    for (const QString& entry : settings.value(QStringLiteral("colorNames")).toStringList()) names.insert(entry.left(7), entry.mid(8));
    colorNames_ = cleanColorNames(names);
    keepTool_ = settings.value(QStringLiteral("keepTool"), false).toBool();
    noteWidth_ = numberIn(settings, QStringLiteral("noteWidth"), noteWidth_, 180, 800);
    noteTextSize_ = numberIn(settings, QStringLiteral("noteTextSize"), noteTextSize_, 10, 32);
    tidyShapes_ = settings.value(QStringLiteral("tidyShapes"), true).toBool();
    autoBookmarks_ = cleanAutoBookmarks(storedChoices(settings, QStringLiteral("autoBookmarks"), cleanAutoBookmarks({}).keys()));
    commentSummary_ = cleanSummary(storedChoices(settings, QStringLiteral("commentSummary"), cleanSummary({}).keys()));
    openNewNotes_ = settings.value(QStringLiteral("openNewNotes"), false).toBool();
    commentBar_ = settings.value(QStringLiteral("commentBar"), true).toBool();
    noteSigns_ = settings.value(QStringLiteral("noteSigns"), true).toBool();
    notesFollow_ = settings.value(QStringLiteral("notesFollow"), true).toBool();
    noteFont_ = settings.value(QStringLiteral("noteFont")).toString().simplified().left(100);
    for (const QString& color : settings.value(QStringLiteral("ownColors")).toStringList()) {
        if (const QColor own{color}; own.isValid() && ownColors_.size() < maxOwnColors) ownColors_.append(own.name());
    }
    inkChooses_ = settings.value(QStringLiteral("inkChooses"), false).toBool();
    wordsInNote_ = settings.value(QStringLiteral("wordsInNote"), false).toBool();
    singleKeys_ = settings.value(QStringLiteral("singleKeys"), false).toBool();
    eraserSize_ = numberIn(settings, QStringLiteral("eraserSize"), 12.0, 2.0, 72.0);
    eraserPartial_ = settings.value(QStringLiteral("eraserPartial"), true).toBool();
    joinStrokesMs_ = numberIn(settings, QStringLiteral("joinStrokesMs"), 2000, 0, 10000);
    penPressure_ = settings.value(QStringLiteral("penPressure"), true).toBool();
    pressureResponse_ = numberIn(settings, QStringLiteral("pressureResponse"), 1, 0, 2);
    steadyPen_ = settings.value(QStringLiteral("steadyPen"), false).toBool();
    penButton_ = numberIn(settings, QStringLiteral("penButton"), 0, 0, 2);
    defaultPageDisplay_ = numberIn(settings, QStringLiteral("defaultPageDisplay"), 1, 0, 4);
    defaultZoom_ = numberIn(settings, QStringLiteral("defaultZoom"), 0, 0, 4);
    defaultZoomPercent_ = numberIn(settings, QStringLiteral("defaultZoomPercent"), 100, 5, 6400);
    openingPanel_ = numberIn(settings, QStringLiteral("openingPanel"), 0, 0, 4);
    printedNumbers_ = settings.value(QStringLiteral("printedNumbers"), true).toBool();
    readingRuler_ = settings.value(QStringLiteral("readingRuler"), false).toBool();
    handSelectsText_ = settings.value(QStringLiteral("handSelectsText"), true).toBool();
    scrollLock_ = settings.value(QStringLiteral("scrollLock"), false).toBool();
    textBar_ = settings.value(QStringLiteral("textBar"), true).toBool();
    contrastPages_ = settings.value(QStringLiteral("contrastPages"), true).toBool();
    webAddresses_ = settings.value(QStringLiteral("webAddresses"), true).toBool();
    defaultReadingDirection_ = numberIn(settings, QStringLiteral("defaultReadingDirection"), 0, 0, 1);
    rememberPosition_ = settings.value(QStringLiteral("rememberPosition"), true).toBool();
    searchMatchCase_ = settings.value(QStringLiteral("searchMatchCase"), false).toBool();
    searchWholeWords_ = settings.value(QStringLiteral("searchWholeWords"), false).toBool();
    searchDiacritics_ = settings.value(QStringLiteral("searchDiacritics"), false).toBool();
    searchMatch_ = numberIn(settings, QStringLiteral("searchMatch"), 0, 0, 3);
    searchHighlightAll_ = settings.value(QStringLiteral("searchHighlightAll"), true).toBool();
    recentSearches_ = settings.value(QStringLiteral("recentSearches")).toStringList();
    recentCommands_ = settings.value(QStringLiteral("recentCommands")).toStringList();
    snapshotDpi_ = numberIn(settings, QStringLiteral("snapshotDpi"), 300, 72, 600);
    textCursor_ = settings.value(QStringLiteral("textCursor"), false).toBool();
    keepZoom_ = settings.value(QStringLiteral("keepZoom"), false).toBool();
    bookView_ = settings.value(QStringLiteral("bookView"), true).toBool();
    searchText_ = settings.value(QStringLiteral("searchText"), true).toBool();
    searchBookmarks_ = settings.value(QStringLiteral("searchBookmarks"), false).toBool();
    searchComments_ = settings.value(QStringLiteral("searchComments"), false).toBool();
    identityName_ = settings.value(QStringLiteral("identityName")).toString();
    identityOrganization_ = settings.value(QStringLiteral("identityOrganization")).toString();
    identityEmail_ = settings.value(QStringLiteral("identityEmail")).toString();
    recheckOnReturn_ = settings.value(QStringLiteral("recheckOnReturn"), true).toBool();
    showDocumentStatus_ = settings.value(QStringLiteral("showDocumentStatus"), true).toBool();
    pinnedFiles_ = settings.value(QStringLiteral("pinnedFiles")).toStringList();
    pinnedFolders_ = settings.value(QStringLiteral("pinnedFolders")).toStringList();
    removedFolders_ = settings.value(QStringLiteral("removedFolders")).toStringList();
    welcomeShown_ = settings.value(QStringLiteral("welcomeShown"), false).toBool();
    // Earlier builds stored an on/off switch that started off; "on" meant daily.
    updateCheckDays_ = settings.contains(QStringLiteral("updateCheckDays"))
        ? normalizedUpdateDays(numberIn(settings, QStringLiteral("updateCheckDays"), 3, 0, 365))
        : settings.value(QStringLiteral("autoCheckUpdates"), false).toBool() ? 1 : 3;
    lastUpdateCheck_ = QDateTime::fromString(settings.value(QStringLiteral("lastUpdateCheck")).toString(), Qt::ISODate);
    skippedUpdate_ = settings.value(QStringLiteral("skippedUpdate")).toString();
    noticedUpdate_ = settings.value(QStringLiteral("noticedUpdate")).toString();
    lastVersion_ = settings.value(QStringLiteral("lastVersion")).toString();
    triedUpdate_ = settings.value(QStringLiteral("triedUpdate")).toString();
    installUpdates_ = settings.value(QStringLiteral("installUpdates"), true).toBool();
    welcomeAgain_ = settings.value(QStringLiteral("welcomeAgain"), false).toBool();
    recentTabOrder_ = settings.value(QStringLiteral("recentTabOrder"), recentTabOrder_).toBool();
    wheelSwitchesTabs_ = settings.value(QStringLiteral("wheelSwitchesTabs"), wheelSwitchesTabs_).toBool();
    doubleClickClosesTab_ = settings.value(QStringLiteral("doubleClickClosesTab"), doubleClickClosesTab_).toBool();
    askBeforeCloseAll_ = settings.value(QStringLiteral("askBeforeCloseAll"), askBeforeCloseAll_).toBool();
    askBeforeClose_ = settings.value(QStringLiteral("askBeforeClose"), true).toBool();
    askBeforeSave_ = settings.value(QStringLiteral("askBeforeSave"), true).toBool();
    trustedSites_ = settings.value(QStringLiteral("trustedSites")).toStringList();
    windowPlace_ = settings.value(QStringLiteral("windowPlace")).toRect();
    windowMaximized_ = settings.value(QStringLiteral("windowMaximized"), false).toBool();
    navPanelWidth_ = numberIn(settings, QStringLiteral("navPanelWidth"), 240, 160, 480);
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

QString AppPreferences::firstKnownLanguage(const QStringList& windowsLanguages) {
    for (const QString& name : windowsLanguages) {
        const QString code = name.section(QLatin1Char('-'), 0, 0).section(QLatin1Char('_'), 0, 0).toLower();
        if (normalizedLanguage(code) == code) return code;
    }
    return QStringLiteral("en");
}

QString AppPreferences::windowsLanguage() { return firstKnownLanguage(QLocale::system().uiLanguages()); }

void AppPreferences::setLanguage(const QString& language) {
    const bool system = language == QStringLiteral("system");
    const QString code = system ? windowsLanguage() : normalizedLanguage(language);
    const QString choice = system ? language : code;
    if (code == language_ && choice == languageChoice_) return;
    languageChoice_ = choice;
    language_ = code;
    applyLayoutDirection();
    save();
    emit languageChanged();
}

void AppPreferences::setThemeMode(const QString& mode) {
    const QString normalized = normalizedThemeMode(mode);
    if (normalized == themeMode_ && !savedThemeMode_) return;
    savedThemeMode_.reset();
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

void AppPreferences::setOwnColors(const QColor& paper, const QColor& ink) {
    if (!paper.isValid() || !ink.isValid() || (paper.name() == ownPaper_ && ink.name() == ownInk_)) return;
    ownPaper_ = paper.name();
    ownInk_ = ink.name();
    save();
    emit ownPairChanged();
}

void AppPreferences::setPageGaps(bool value) {
    if (value == pageGaps_) return;
    pageGaps_ = value;
    save();
    emit pageGapsChanged();
}

void AppPreferences::setReadingColors(int colors) {
    colors = std::clamp(colors, 0, 7);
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

void AppPreferences::setLibraryCards(bool cards) {
    if (cards == libraryCards_) return;
    libraryCards_ = cards;
    save();
    emit libraryCardsChanged();
}

void AppPreferences::setHideBookmarksAfterUse(bool value) {
    if (value == hideBookmarksAfterUse_) return;
    hideBookmarksAfterUse_ = value;
    save();
    emit wrapBookmarksChanged();
}

void AppPreferences::setWrapBookmarks(bool wrap) {
    if (wrap == wrapBookmarks_) return;
    wrapBookmarks_ = wrap;
    save();
    emit wrapBookmarksChanged();
}

void AppPreferences::setBookmarkZoom(const QString& zoom) {
    if (knownBookmarkZoom(zoom) == bookmarkZoom_) return;
    bookmarkZoom_ = knownBookmarkZoom(zoom);
    save();
    emit newBookmarksChanged();
}

void AppPreferences::setBookmarkLook(const QVariantMap& look) {
    if (cleanBookmarkLook(look) == bookmarkLook_) return;
    bookmarkLook_ = cleanBookmarkLook(look);
    save();
    emit newBookmarksChanged();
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

void AppPreferences::setRightPanelWidth(int width) {
    width = std::clamp(width, 260, 560);
    if (width == rightPanelWidth_) return;
    rightPanelWidth_ = width;
    save();
    emit rightPanelChanged();
}

void AppPreferences::setRightPanel(const QString& panel) {
    const QString normalized = knownRightPanel(panel);
    if (normalized == rightPanel_) return;
    rightPanel_ = normalized;
    save();
    emit rightPanelChanged();
}

void AppPreferences::setToolStyle(const QString& tool, const QVariantMap& changes) {
    const auto known = toolStyles_.constFind(tool);
    if (known == toolStyles_.cend()) return;
    const QVariantMap before = known->toMap();
    const QVariantMap after = changedStyle(tool, before, changes);
    if (after == before) return;
    toolStyles_.insert(tool, after);
    save();
    emit toolStylesChanged();
}

void AppPreferences::setCommentSummary(const QVariantMap& choices) { setCommenting(commentSummary_, cleanSummary(choices)); }
void AppPreferences::setAutoBookmarks(const QVariantMap& choices) { setCommenting(autoBookmarks_, cleanAutoBookmarks(choices)); }

void AppPreferences::setColorNames(const QVariantMap& names) { setCommenting(colorNames_, cleanColorNames(names)); }

void AppPreferences::saveStyle(const QString& tool, const QVariantMap& look) {
    const auto start = toolStyles_.constFind(tool);
    if (start == toolStyles_.cend()) return;
    const QVariant kept = changedStyle(tool, start->toMap(), look);
    QVariantList list = savedStyles_.value(tool).toList();
    const auto same = [&kept](const QVariant& one) {
        QVariantMap look = one.toMap();
        look.remove(QStringLiteral("name"));
        return look == kept.toMap();
    };
    if (list.size() >= maxSavedStyles || std::ranges::any_of(list, same)) return;
    list.append(kept);
    savedStyles_.insert(tool, list);
    save();
    emit savedStylesChanged();
}

void AppPreferences::removeSavedStyle(const QString& tool, int index) {
    QVariantList list = savedStyles_.value(tool).toList();
    if (index < 0 || index >= list.size()) return;
    list.removeAt(index);
    if (list.isEmpty()) savedStyles_.remove(tool);
    else savedStyles_.insert(tool, list);
    save();
    emit savedStylesChanged();
}

void AppPreferences::nameSavedStyle(const QString& tool, int index, const QString& name) {
    QVariantList list = savedStyles_.value(tool).toList();
    if (index < 0 || index >= list.size()) return;
    QVariantMap look = list.at(index).toMap();
    if (const QString words = name.simplified().left(40); words.isEmpty()) look.remove(QStringLiteral("name"));
    else look.insert(QStringLiteral("name"), words);
    list[index] = look;
    savedStyles_.insert(tool, list);
    save();
    emit savedStylesChanged();
}

void AppPreferences::moveSavedStyle(const QString& tool, int from, int to) {
    QVariantList list = savedStyles_.value(tool).toList();
    if (from == to || std::min(from, to) < 0 || std::max(from, to) >= list.size()) return;
    list.move(from, to);
    savedStyles_.insert(tool, list);
    save();
    emit savedStylesChanged();
}

void AppPreferences::addOwnColor(const QColor& color) {
    if (!color.isValid() || color.alpha() == 0) return;
    QStringList next = ownColors_;
    next.removeAll(color.name());
    next.prepend(color.name());
    setCommenting(ownColors_, next.mid(0, maxOwnColors));
}

void AppPreferences::setEraserSize(qreal points) {
    if (std::isfinite(points)) setCommenting(eraserSize_, std::clamp<qreal>(points, 2.0, 72.0));
}

void AppPreferences::setJoinStrokesMs(int milliseconds) { setCommenting(joinStrokesMs_, std::clamp(milliseconds, 0, 10000)); }

void AppPreferences::setPressureResponse(int response) { setCommenting(pressureResponse_, std::clamp(response, 0, 2)); }

void AppPreferences::setWelcomeShown(bool value) {
    if (value == welcomeShown_) return;
    welcomeShown_ = value;
    save();
    emit welcomeChanged();
}

void AppPreferences::setWelcomeAgain(bool value) {
    if (value == welcomeAgain_) return;
    welcomeAgain_ = value;
    save();
    emit welcomeChanged();
}

void AppPreferences::setInstallUpdates(bool value) {
    if (value == installUpdates_) return;
    installUpdates_ = value;
    save();
    emit updatesChanged();
}

void AppPreferences::setNoticedUpdate(const QString& version) {
    if (version == noticedUpdate_) return;
    noticedUpdate_ = version;
    save();
}

void AppPreferences::setLastVersion(const QString& version) {
    if (version == lastVersion_) return;
    lastVersion_ = version;
    save();
}

void AppPreferences::setTriedUpdate(const QString& version) {
    if (version == triedUpdate_) return;
    triedUpdate_ = version;
    save();
}

QVariantMap AppPreferences::defaults() {
    const AppPreferences fresh{QString{}};
    QVariantMap values;
    const QMetaObject* meta = fresh.metaObject();
    for (int i = meta->propertyOffset(); i < meta->propertyCount(); ++i) values.insert(QString::fromLatin1(meta->property(i).name()), meta->property(i).read(&fresh));
    return values;
}

void AppPreferences::setAskBeforeClose(bool value) {
    if (value == askBeforeClose_) return;
    askBeforeClose_ = value;
    save();
    emit questionsChanged();
}

void AppPreferences::setAskBeforeSave(bool value) {
    if (value == askBeforeSave_) return;
    askBeforeSave_ = value;
    save();
    emit questionsChanged();
}

void AppPreferences::setTrustedSites(const QStringList& sites) {
    if (sites == trustedSites_) return;
    trustedSites_ = sites;
    save();
    emit questionsChanged();
}

QString AppPreferences::siteOf(const QString& link) const {
    const QUrl url{link};
    const QString scheme = url.scheme().toLower();
    // As the network sees it, so that letters of another script cannot pose as a known site.
    return scheme == QStringLiteral("https") || scheme == QStringLiteral("http") ? url.host(QUrl::FullyEncoded).toLower() : QString{};
}

bool AppPreferences::trustsLink(const QString& link) const {
    const QString site = siteOf(link);
    return !site.isEmpty() && trustedSites_.contains(site);
}

void AppPreferences::trustLink(const QString& link) {
    const QString site = siteOf(link);
    if (!site.isEmpty() && !trustedSites_.contains(site)) setTrustedSites(trustedSites_ + QStringList{site});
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
    value = std::clamp(value, 0, 4);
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
    value = std::clamp(value, 0, 4);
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

void AppPreferences::setSearchDiacritics(bool value) {
    if (value == searchDiacritics_) return;
    searchDiacritics_ = value;
    save();
    emit searchOptionsChanged();
}

void AppPreferences::setSearchMatch(int value) {
    value = std::clamp(value, 0, 3);
    if (value == searchMatch_) return;
    searchMatch_ = value;
    save();
    emit searchOptionsChanged();
}

int AppPreferences::searchFlags() const {
    return (searchMatchCase_ ? 1 : 0) | (searchWholeWords_ ? 2 : 0) | (searchDiacritics_ ? 4 : 0) | (searchMatch_ == 1 ? 8 : searchMatch_ == 2 ? 16 : searchMatch_ == 3 ? 32 : 0)
        | (searchText_ ? 0 : reader::kSearchNoText) | (searchBookmarks_ ? reader::kSearchBookmarks : 0) | (searchComments_ ? reader::kSearchComments : 0);
}

void AppPreferences::setSearchHighlightAll(bool value) {
    if (value == searchHighlightAll_) return;
    searchHighlightAll_ = value;
    save();
    emit searchHighlightAllChanged();
}

void AppPreferences::addRecentSearch(const QString& words) {
    const QString kept = words.simplified().left(200);
    if (kept.isEmpty() || (!recentSearches_.isEmpty() && recentSearches_.first() == kept)) return;
    recentSearches_.removeAll(kept);
    recentSearches_.prepend(kept);
    while (recentSearches_.size() > 10) recentSearches_.removeLast();
    save();
    emit recentSearchesChanged();
}

void AppPreferences::setSnapshotDpi(int value) {
    value = std::clamp(value, 72, 600);
    if (value == snapshotDpi_) return;
    snapshotDpi_ = value;
    save();
    emit readingDefaultsChanged();
}

void AppPreferences::setBookView(bool value) {
    if (value == bookView_) return;
    bookView_ = value;
    save();
    emit readingDefaultsChanged();
}

void AppPreferences::setTextCursor(bool value) {
    if (value == textCursor_) return;
    textCursor_ = value;
    save();
    emit readingDefaultsChanged();
}

void AppPreferences::setKeepZoom(bool value) {
    if (value == keepZoom_) return;
    keepZoom_ = value;
    save();
    emit readingDefaultsChanged();
}

void AppPreferences::setSearchText(bool value) {
    if (value == searchText_) return;
    searchText_ = value;
    save();
    emit searchOptionsChanged();
}

void AppPreferences::setSearchBookmarks(bool value) {
    if (value == searchBookmarks_) return;
    searchBookmarks_ = value;
    save();
    emit searchOptionsChanged();
}

void AppPreferences::setSearchComments(bool value) {
    if (value == searchComments_) return;
    searchComments_ = value;
    save();
    emit searchOptionsChanged();
}

// Identity text is kept exactly as typed (any script; nothing trimmed), but
// capped so a pasted document cannot bloat the settings file.
QString AppPreferences::systemUserName() { return qEnvironmentVariable("USERNAME").trimmed(); }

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

void AppPreferences::addRecentCommand(const QString& id) {
    recentCommands_.removeAll(id);
    recentCommands_.prepend(id);
    while (recentCommands_.size() > 5) recentCommands_.removeLast();
    save();
    emit recentSearchesChanged();
}

void AppPreferences::setPinned(const QString& path, bool pinned) {
    if (pinned == pinnedFiles_.contains(path)) return;
    if (pinned) pinnedFiles_.prepend(path);
    else pinnedFiles_.removeAll(path);
    save();
    emit recentFilesChanged();
}

static QString folderOf(const QString& path) {
    return QFileInfo{path}.path();
}

QStringList AppPreferences::recentFolders() const {
    QStringList folders = pinnedFolders_;
    for (const QString& path : recentFiles_) {
        if (folders.size() >= pinnedFolders_.size() + 6) break;
        const QString folder = folderOf(path);
        if (!folders.contains(folder, Qt::CaseInsensitive) && !removedFolders_.contains(folder, Qt::CaseInsensitive)) folders.append(folder);
    }
    return folders;
}

void AppPreferences::setFolderPinned(const QString& folder, bool pinned) {
    if (pinned == pinnedFolders_.contains(folder, Qt::CaseInsensitive)) return;
    if (pinned) pinnedFolders_.prepend(folder);
    else pinnedFolders_.removeIf([&](const QString& other) { return other.compare(folder, Qt::CaseInsensitive) == 0; });
    save();
    emit recentFilesChanged();
}

void AppPreferences::removeRecentFolder(const QString& folder) {
    pinnedFolders_.removeIf([&](const QString& other) { return other.compare(folder, Qt::CaseInsensitive) == 0; });
    if (!removedFolders_.contains(folder, Qt::CaseInsensitive)) removedFolders_.append(folder);
    save();
    emit recentFilesChanged();
}

static QString pathHash(const QString& path) { return QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha1).toHex()); }
static QString positionKey(const QString& path) { return QStringLiteral("positions/") + pathHash(path); }
static QString textNoticeKey(const QString& path) { return QStringLiteral("textNotices/") + pathHash(path); }

bool AppPreferences::textNoticeClosed(const QString& path) const {
    return QSettings{settingsFile_, QSettings::IniFormat}.contains(textNoticeKey(path));
}

void AppPreferences::closeTextNotice(const QString& path) {
    if (!persist_ || path.isEmpty()) return;
    QSettings{settingsFile_, QSettings::IniFormat}.setValue(textNoticeKey(path), 1);
}

static QString notePlacesKey(const QString& path) { return QStringLiteral("notePlaces/") + pathHash(path); }

QVariantMap AppPreferences::notePlaces(const QString& path) const {
    if (!rememberPosition_ || path.isEmpty()) return {};
    const QSettings settings{settingsFile_, QSettings::IniFormat};
    const QJsonObject kept = QJsonDocument::fromJson(settings.value(notePlacesKey(path)).toString().toUtf8()).object();
    QVariantMap places;
    for (auto one = kept.begin(); one != kept.end(); ++one) {
        const QJsonArray rect = one->toArray();
        if (rect.size() == 4) places.insert(one.key(), QRectF{rect[0].toDouble(), rect[1].toDouble(), rect[2].toDouble(), rect[3].toDouble()});
    }
    return places;
}

void AppPreferences::saveNotePlace(const QString& path, const QString& id, const QRectF& place) {
    if (!rememberPosition_ || !persist_ || path.isEmpty() || id.isEmpty()) return;
    constexpr qsizetype most = 500; // of one file
    QSettings settings{settingsFile_, QSettings::IniFormat};
    QJsonObject kept = QJsonDocument::fromJson(settings.value(notePlacesKey(path)).toString().toUtf8()).object();
    if (place == QRectF{}) kept.remove(id);
    else if (kept.contains(id) || kept.size() < most) kept.insert(id, QJsonArray{place.x(), place.y(), place.width(), place.height()});
    if (kept.isEmpty()) settings.remove(notePlacesKey(path));
    else settings.setValue(notePlacesKey(path), QString::fromUtf8(QJsonDocument{kept}.toJson(QJsonDocument::Compact)));
}

// A file found elsewhere brings what is remembered of it along.
static void moveRemembered(QSettings& settings, const QString& from, const QString& to) {
    for (QString (*const keyOf)(const QString&) : {positionKey, notePlacesKey, textNoticeKey}) {
        const QVariant value = settings.value(keyOf(from));
        if (value.isValid() && !settings.contains(keyOf(to))) settings.setValue(keyOf(to), value);
    }
}

QVariantMap AppPreferences::positionFor(const QString& path) const {
    if (!rememberPosition_ || path.isEmpty()) return {};
    const QSettings settings{settingsFile_, QSettings::IniFormat};
    const QString key = positionKey(path);
    const QVariantList values = settings.value(key).toList();
    // Four values, then the reading direction (beta.3), then the cover page and the
    // part of the page that was at the top and the left, how it was turned and how many pages there are (beta.4).
    if (values.size() < 4) return {};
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
    if (values.size() >= 6) position.insert(QStringLiteral("coverPage"), flag(5));
    if (values.size() >= 8) {
        position.insert(QStringLiteral("down"), values.at(6).toDouble());
        position.insert(QStringLiteral("across"), values.at(7).toDouble());
    }
    if (values.size() >= 9) position.insert(QStringLiteral("turns"), std::clamp(values.at(8).toInt(), 0, 3));
    if (values.size() >= 10) position.insert(QStringLiteral("pages"), values.at(9).toInt());
    return position;
}

void AppPreferences::movePosition(const QString& from, const QString& to) {
    if (!rememberPosition_ || !persist_) return;
    QSettings settings{settingsFile_, QSettings::IniFormat};
    moveRemembered(settings, from, to);
}

void AppPreferences::savePosition(const QString& path, int page, double zoom, int fitMode, int display,
                                  bool rightToLeft, bool coverPage, double down, double across, int turns, int pages) {
    if (!rememberPosition_ || !persist_ || path.isEmpty()) return;
    QSettings settings{settingsFile_, QSettings::IniFormat};
    settings.setValue(positionKey(path), QVariantList{page, zoom, fitMode, display, rightToLeft ? 1 : 0, coverPage ? 1 : 0, down, across, turns, pages});
}

void AppPreferences::movePlace(const QString& from, const QString& to, const QStringList& oldPaths, const QStringList& newPaths) {
    const QString before = from.endsWith(QLatin1Char('/')) ? from : from + QLatin1Char('/');
    const QString after = to.endsWith(QLatin1Char('/')) ? to : to + QLatin1Char('/');
    const auto moved = [&](const QString& path) { return path.compare(from, Qt::CaseInsensitive) == 0 ? to : path.startsWith(before, Qt::CaseInsensitive) ? after + path.mid(before.size()) : path; };
    for (QStringList* list : {&recentFiles_, &pinnedFiles_}) {
        for (QString& path : *list) {
            const QString now = moved(path);
            if (const auto date = recentDates_.value(path); !date.isEmpty()) recentDates_.insert(now, date);
            path = now;
        }
        list->removeDuplicates();
    }
    for (QString& folder : pinnedFolders_) {
        if (folder.compare(before.chopped(1), Qt::CaseInsensitive) == 0) folder = after.chopped(1);
        else folder = moved(folder);
    }
    if (rememberPosition_ && persist_) {
        QSettings settings{settingsFile_, QSettings::IniFormat};
        for (qsizetype i = 0; i < std::min(oldPaths.size(), newPaths.size()); ++i) moveRemembered(settings, oldPaths.at(i), newPaths.at(i));
    }
    save();
    emit recentFilesChanged();
}

void AppPreferences::addRecentFile(const QString& path) {
    if (path.isEmpty()) return;
    QStringList next = recentFiles_;
    next.removeAll(path);
    next.prepend(path);
    trimRecentFiles(next);
    recentFiles_ = next;
    removedFolders_.removeIf([folder = folderOf(path)](const QString& other) { return other.compare(folder, Qt::CaseInsensitive) == 0; });
    recentDates_.insert(path, QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    save();
    emit recentFilesChanged();
}

// Drops the oldest unpinned entries. Pinned files stay and do not count, so
// many pins never keep a newly opened book out of the list.
void AppPreferences::trimRecentFiles(QStringList& files) const {
    int unpinned = 0;
    files.removeIf([&](const QString& path) { return !pinnedFiles_.contains(path) && ++unpinned > recentLimit_; });
}

void AppPreferences::setRecentLimit(int limit) {
    limit = std::clamp(limit, 0, 100); // 0 keeps none but the pinned ones
    if (limit == recentLimit_) return;
    recentLimit_ = limit;
    trimRecentFiles(recentFiles_);
    save();
    emit recentFilesChanged();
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
    removedFolders_.clear();
    if (persist_) {
        QSettings settings{settingsFile_, QSettings::IniFormat};
        settings.remove(QStringLiteral("positions"));
        settings.remove(QStringLiteral("textNotices"));
        settings.remove(QStringLiteral("notePlaces"));
    }
    recentSearches_.clear();
    recentCommands_.clear();
    save();
    emit recentFilesChanged();
    emit recentSearchesChanged();
}

bool AppPreferences::hasHistory() const {
    if (std::any_of(recentFiles_.cbegin(), recentFiles_.cend(),
                    [this](const QString& path) { return !pinnedFiles_.contains(path); }))
        return true;
    const QStringList kept = QSettings{settingsFile_, QSettings::IniFormat}.childGroups();
    return std::ranges::any_of(QStringList{QStringLiteral("positions"), QStringLiteral("notePlaces"), QStringLiteral("textNotices")},
                               [&kept](const QString& group) { return kept.contains(group); });
}

void AppPreferences::overrideLanguage(const QString& language) {
    language_ = normalizedLanguage(language);
    applyLayoutDirection();
    emit languageChanged();
}

void AppPreferences::overrideThemeMode(const QString& mode) {
    if (!savedThemeMode_) savedThemeMode_ = themeMode_;
    themeMode_ = normalizedThemeMode(mode);
    emit themeChanged();
}

QRect AppPreferences::windowPlace(int width, int height) const {
    for (const QScreen* screen : QGuiApplication::screens()) {
        const QRect room = screen->availableGeometry();
        // Enough of the title bar has to be there to take hold of.
        const QRect bar{windowPlace_.topLeft(), QSize{windowPlace_.width(), 30}};
        const QRect seen = bar.intersected(room);
        if (windowPlace_.isEmpty() || seen.width() < std::min(200, bar.width()) || seen.height() < 20) continue;
        return {windowPlace_.topLeft(), windowPlace_.size().boundedTo(room.size())};
    }
    const QScreen* main = QGuiApplication::primaryScreen();
    const QRect room = main ? main->availableGeometry() : QRect{0, 0, width, height};
    QRect place{QPoint{}, QSize{width, height}.boundedTo(room.size())};
    place.moveCenter(room.center());
    return place;
}

void AppPreferences::saveWindowPlace(const QRect& place, bool maximized) {
    const QRect next = place.isEmpty() ? windowPlace_ : place;
    if (next == windowPlace_ && maximized == windowMaximized_) return;
    windowPlace_ = next;
    windowMaximized_ = maximized;
    save();
}

void AppPreferences::save() const {
    if (!persist_) return;
    QSettings settings{settingsFile_, QSettings::IniFormat};
    settings.setValue(QStringLiteral("language"), languageChoice_);
    settings.setValue(QStringLiteral("theme"), savedThemeMode_.value_or(themeMode_));
    settings.setValue(QStringLiteral("touchMode"), touchMode_);
    settings.setValue(QStringLiteral("readingColors"), readingColors_);
    settings.setValue(QStringLiteral("ownPaper"), ownPaper_);
    settings.setValue(QStringLiteral("ownInk"), ownInk_);
    settings.setValue(QStringLiteral("pageGaps"), pageGaps_);
    settings.setValue(QStringLiteral("skin"), skin_);
    settings.setValue(QStringLiteral("skinColor"), themeColor_);
    settings.remove(QStringLiteral("themeColor"));
    settings.setValue(QStringLiteral("ribbonCollapsed"), ribbonCollapsed_);
    settings.setValue(QStringLiteral("statusBarMode"), statusBarMode_);
    settings.setValue(QStringLiteral("bookmarkTextSize"), bookmarkTextSize_);
    settings.setValue(QStringLiteral("libraryCards"), libraryCards_);
    settings.setValue(QStringLiteral("hideBookmarksAfterUse"), hideBookmarksAfterUse_);
    settings.setValue(QStringLiteral("wrapBookmarks"), wrapBookmarks_);
    settings.setValue(QStringLiteral("bookmarkZoom"), bookmarkZoom_);
    settings.setValue(QStringLiteral("bookmarkBold"), bookmarkLook_.value(QStringLiteral("bold")));
    settings.setValue(QStringLiteral("bookmarkItalic"), bookmarkLook_.value(QStringLiteral("italic")));
    settings.setValue(QStringLiteral("bookmarkColor"), bookmarkLook_.value(QStringLiteral("color")));
    settings.setValue(QStringLiteral("recentFiles"), recentFiles_);
    settings.setValue(QStringLiteral("recentLimit"), recentLimit_);
    QStringList dates; // in the order of the files
    for (const QString& path : recentFiles_) dates.append(recentDates_.value(path));
    settings.setValue(QStringLiteral("recentDates"), dates);
    settings.setValue(QStringLiteral("navPanel"), navPanel_);
    settings.setValue(QStringLiteral("windowPlace"), windowPlace_);
    settings.setValue(QStringLiteral("windowMaximized"), windowMaximized_);
    settings.setValue(QStringLiteral("navPanelWidth"), navPanelWidth_);
    settings.setValue(QStringLiteral("rightPanel"), rightPanel_);
    settings.setValue(QStringLiteral("rightPanelWidth"), rightPanelWidth_);
    for (auto tool = toolStyles_.cbegin(); tool != toolStyles_.cend(); ++tool) {
        const QVariantMap style = tool->toMap();
        for (auto part = style.cbegin(); part != style.cend(); ++part)
            settings.setValue(QStringLiteral("tools/%1/%2").arg(tool.key(), part.key()), storedPart(*part));
    }
    for (const char* tool : styledTools) {
        const QString name = QString::fromLatin1(tool);
        QStringList lines;
        for (const auto& look : savedStyles_.value(name).toList()) {
            QJsonObject line;
            const QVariantMap parts = look.toMap();
            for (auto part = parts.cbegin(); part != parts.cend(); ++part) line.insert(part.key(), QJsonValue::fromVariant(storedPart(*part)));
            lines << QString::fromUtf8(QJsonDocument{line}.toJson(QJsonDocument::Compact));
        }
        const QString key = QStringLiteral("savedStyles/") + name;
        if (lines.isEmpty()) settings.remove(key);
        else settings.setValue(key, lines);
    }
    QStringList names;
    for (auto name = colorNames_.cbegin(); name != colorNames_.cend(); ++name) names << name.key() + u' ' + name->toString();
    settings.setValue(QStringLiteral("colorNames"), names);
    settings.setValue(QStringLiteral("keepTool"), keepTool_);
    settings.setValue(QStringLiteral("noteWidth"), noteWidth_);
    settings.setValue(QStringLiteral("noteTextSize"), noteTextSize_);
    settings.setValue(QStringLiteral("tidyShapes"), tidyShapes_);
    settings.setValue(QStringLiteral("wordsInNote"), wordsInNote_);
    settings.setValue(QStringLiteral("openNewNotes"), openNewNotes_);
    settings.setValue(QStringLiteral("commentBar"), commentBar_);
    settings.setValue(QStringLiteral("noteSigns"), noteSigns_);
    settings.setValue(QStringLiteral("notesFollow"), notesFollow_);
    settings.setValue(QStringLiteral("noteFont"), noteFont_);
    settings.setValue(QStringLiteral("ownColors"), ownColors_);
    settings.setValue(QStringLiteral("inkChooses"), inkChooses_);
    for (auto choice = autoBookmarks_.cbegin(); choice != autoBookmarks_.cend(); ++choice)
        settings.setValue(QStringLiteral("autoBookmarks/") + choice.key(), *choice);
    for (auto choice = commentSummary_.cbegin(); choice != commentSummary_.cend(); ++choice)
        settings.setValue(QStringLiteral("commentSummary/") + choice.key(), *choice);
    settings.setValue(QStringLiteral("singleKeys"), singleKeys_);
    settings.setValue(QStringLiteral("eraserSize"), eraserSize_);
    settings.setValue(QStringLiteral("eraserPartial"), eraserPartial_);
    settings.setValue(QStringLiteral("joinStrokesMs"), joinStrokesMs_);
    settings.setValue(QStringLiteral("penPressure"), penPressure_);
    settings.setValue(QStringLiteral("pressureResponse"), pressureResponse_);
    settings.setValue(QStringLiteral("steadyPen"), steadyPen_);
    settings.setValue(QStringLiteral("penButton"), penButton_);
    settings.setValue(QStringLiteral("defaultPageDisplay"), defaultPageDisplay_);
    settings.setValue(QStringLiteral("defaultZoom"), defaultZoom_);
    settings.setValue(QStringLiteral("defaultZoomPercent"), defaultZoomPercent_);
    settings.setValue(QStringLiteral("openingPanel"), openingPanel_);
    settings.setValue(QStringLiteral("printedNumbers"), printedNumbers_);
    settings.setValue(QStringLiteral("readingRuler"), readingRuler_);
    settings.setValue(QStringLiteral("handSelectsText"), handSelectsText_);
    settings.setValue(QStringLiteral("scrollLock"), scrollLock_);
    settings.setValue(QStringLiteral("webAddresses"), webAddresses_);
    settings.setValue(QStringLiteral("textBar"), textBar_);
    settings.setValue(QStringLiteral("contrastPages"), contrastPages_);
    settings.setValue(QStringLiteral("defaultReadingDirection"), defaultReadingDirection_);
    settings.setValue(QStringLiteral("rememberPosition"), rememberPosition_);
    settings.setValue(QStringLiteral("searchMatchCase"), searchMatchCase_);
    settings.setValue(QStringLiteral("searchWholeWords"), searchWholeWords_);
    settings.setValue(QStringLiteral("searchDiacritics"), searchDiacritics_);
    settings.setValue(QStringLiteral("searchMatch"), searchMatch_);
    settings.setValue(QStringLiteral("searchHighlightAll"), searchHighlightAll_);
    settings.setValue(QStringLiteral("recentSearches"), recentSearches_);
    settings.setValue(QStringLiteral("recentCommands"), recentCommands_);
    settings.setValue(QStringLiteral("snapshotDpi"), snapshotDpi_);
    settings.setValue(QStringLiteral("keepZoom"), keepZoom_);
    settings.setValue(QStringLiteral("textCursor"), textCursor_);
    settings.setValue(QStringLiteral("bookView"), bookView_);
    settings.setValue(QStringLiteral("searchText"), searchText_);
    settings.setValue(QStringLiteral("searchBookmarks"), searchBookmarks_);
    settings.setValue(QStringLiteral("searchComments"), searchComments_);
    settings.setValue(QStringLiteral("identityName"), identityName_);
    settings.setValue(QStringLiteral("identityOrganization"), identityOrganization_);
    settings.setValue(QStringLiteral("identityEmail"), identityEmail_);
    settings.setValue(QStringLiteral("recheckOnReturn"), recheckOnReturn_);
    settings.setValue(QStringLiteral("showDocumentStatus"), showDocumentStatus_);
    settings.setValue(QStringLiteral("pinnedFiles"), pinnedFiles_);
    settings.setValue(QStringLiteral("pinnedFolders"), pinnedFolders_);
    settings.setValue(QStringLiteral("removedFolders"), removedFolders_);
    settings.setValue(QStringLiteral("welcomeShown"), welcomeShown_);
    settings.setValue(QStringLiteral("updateCheckDays"), updateCheckDays_);
    settings.remove(QStringLiteral("autoCheckUpdates"));
    settings.setValue(QStringLiteral("lastUpdateCheck"), lastUpdateCheck_.isValid() ? lastUpdateCheck_.toString(Qt::ISODate) : QString{});
    settings.setValue(QStringLiteral("skippedUpdate"), skippedUpdate_);
    settings.setValue(QStringLiteral("noticedUpdate"), noticedUpdate_);
    settings.setValue(QStringLiteral("triedUpdate"), triedUpdate_);
    settings.setValue(QStringLiteral("lastVersion"), lastVersion_);
    settings.setValue(QStringLiteral("installUpdates"), installUpdates_);
    settings.setValue(QStringLiteral("welcomeAgain"), welcomeAgain_);
    settings.setValue(QStringLiteral("askBeforeSave"), askBeforeSave_);
    settings.setValue(QStringLiteral("askBeforeClose"), askBeforeClose_);
    settings.setValue(QStringLiteral("recentTabOrder"), recentTabOrder_);
    settings.setValue(QStringLiteral("wheelSwitchesTabs"), wheelSwitchesTabs_);
    settings.setValue(QStringLiteral("doubleClickClosesTab"), doubleClickClosesTab_);
    settings.setValue(QStringLiteral("askBeforeCloseAll"), askBeforeCloseAll_);
    settings.setValue(QStringLiteral("trustedSites"), trustedSites_);
}

void AppPreferences::applyLayoutDirection() const {
    const bool rtl = language_ == QStringLiteral("ar") || language_ == QStringLiteral("ur");
    QGuiApplication::setLayoutDirection(rtl ? Qt::RightToLeft : Qt::LeftToRight);
}

} // namespace atlas::app
