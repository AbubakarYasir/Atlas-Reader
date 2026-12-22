#pragma once

// Interface preferences shared by every view (language, theme, touch mode,
// reading colours). Stored locally in the profile as preferences.ini.

#include <QDateTime>
#include <QHash>
#include <QColor>
#include <QObject>
#include <QRect>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <algorithm>
#include <optional>

namespace atlas::app {

class AppPreferences final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY languageChanged)
    Q_PROPERTY(QString languageChoice READ languageChoice WRITE setLanguage NOTIFY languageChanged) // or "system"
    Q_PROPERTY(QString windowsLanguage READ windowsLanguage CONSTANT)
    Q_PROPERTY(QString themeMode READ themeMode WRITE setThemeMode NOTIFY themeChanged)
    Q_PROPERTY(bool dark READ dark NOTIFY themeChanged)
    Q_PROPERTY(bool touchMode READ touchMode WRITE setTouchMode NOTIFY touchModeChanged)
    Q_PROPERTY(QString ownPaper READ ownPaper NOTIFY ownPairChanged) // the reader's own pair, "#rrggbb"
    Q_PROPERTY(QString ownInk READ ownInk NOTIFY ownPairChanged)
    Q_PROPERTY(bool pageGaps READ pageGaps WRITE setPageGaps NOTIFY pageGapsChanged)
    Q_PROPERTY(int readingColors READ readingColors WRITE setReadingColors NOTIFY readingColorsChanged)
    Q_PROPERTY(QString skin READ skin WRITE setSkin NOTIFY skinChanged)
    Q_PROPERTY(int themeColor READ themeColor WRITE setThemeColor NOTIFY skinChanged)
    Q_PROPERTY(bool ribbonCollapsed READ ribbonCollapsed WRITE setRibbonCollapsed NOTIFY ribbonCollapsedChanged)
    Q_PROPERTY(int statusBarMode READ statusBarMode WRITE setStatusBarMode NOTIFY statusBarModeChanged)
    Q_PROPERTY(int bookmarkTextSize READ bookmarkTextSize WRITE setBookmarkTextSize NOTIFY bookmarkTextSizeChanged)
    Q_PROPERTY(bool libraryCards READ libraryCards WRITE setLibraryCards NOTIFY libraryCardsChanged)
    Q_PROPERTY(bool hideBookmarksAfterUse READ hideBookmarksAfterUse WRITE setHideBookmarksAfterUse NOTIFY wrapBookmarksChanged)
    Q_PROPERTY(bool wrapBookmarks READ wrapBookmarks WRITE setWrapBookmarks NOTIFY wrapBookmarksChanged)
    Q_PROPERTY(QString bookmarkZoom READ bookmarkZoom WRITE setBookmarkZoom NOTIFY newBookmarksChanged) // of new ones: "" (inherit), actual, page, width or visible
    Q_PROPERTY(QVariantMap bookmarkLook READ bookmarkLook WRITE setBookmarkLook NOTIFY newBookmarksChanged) // of new ones: {bold, italic, color}
    Q_PROPERTY(QString navPanel READ navPanel WRITE setNavPanel NOTIFY navPanelChanged)
    Q_PROPERTY(bool windowMaximized READ windowMaximized CONSTANT) // as the window was left
    Q_PROPERTY(int navPanelWidth READ navPanelWidth WRITE setNavPanelWidth NOTIFY navPanelChanged)
    Q_PROPERTY(int rightPanelWidth READ rightPanelWidth WRITE setRightPanelWidth NOTIFY rightPanelChanged)
    Q_PROPERTY(QString rightPanel READ rightPanel WRITE setRightPanel NOTIFY rightPanelChanged)
    Q_PROPERTY(int defaultPageDisplay READ defaultPageDisplay WRITE setDefaultPageDisplay NOTIFY readingDefaultsChanged)
    Q_PROPERTY(int defaultZoom READ defaultZoom WRITE setDefaultZoom NOTIFY readingDefaultsChanged)
    // Reading direction for books opened the first time: 0 left to right,
    // 1 right to left (Facing spreads and page turning, as Reverse View).
    Q_PROPERTY(int defaultReadingDirection READ defaultReadingDirection WRITE setDefaultReadingDirection NOTIFY readingDefaultsChanged)
    Q_PROPERTY(bool rememberPosition READ rememberPosition WRITE setRememberPosition NOTIFY readingDefaultsChanged)
    Q_PROPERTY(bool searchMatchCase READ searchMatchCase WRITE setSearchMatchCase NOTIFY searchOptionsChanged)
    Q_PROPERTY(bool searchText READ searchText WRITE setSearchText NOTIFY searchOptionsChanged) // where to look
    Q_PROPERTY(bool searchBookmarks READ searchBookmarks WRITE setSearchBookmarks NOTIFY searchOptionsChanged)
    Q_PROPERTY(bool searchComments READ searchComments WRITE setSearchComments NOTIFY searchOptionsChanged)
    Q_PROPERTY(int snapshotDpi READ snapshotDpi WRITE setSnapshotDpi NOTIFY readingDefaultsChanged) // of copied pictures
    Q_PROPERTY(int defaultZoomPercent READ defaultZoomPercent WRITE setDefaultZoomPercent NOTIFY readingDefaultsChanged) // of defaultZoom 4
    // What a book opened for the first time does with the panel at the side:
    // 0 leaves it as it is, 1 closes it, 2 Bookmarks, 3 Pages, 4 Comments.
    Q_PROPERTY(int openingPanel READ openingPanel WRITE setOpeningPanel NOTIFY readingDefaultsChanged)
    Q_PROPERTY(bool printedNumbers READ printedNumbers WRITE setPrintedNumbers NOTIFY readingDefaultsChanged) // pages by the numbers the book gives them
    Q_PROPERTY(bool readingRuler READ readingRuler WRITE setReadingRuler NOTIFY readingDefaultsChanged)
    Q_PROPERTY(bool handSelectsText READ handSelectsText WRITE setHandSelectsText NOTIFY readingDefaultsChanged)
    Q_PROPERTY(bool contrastPages READ contrastPages WRITE setContrastPages NOTIFY readingDefaultsChanged) // pages take the colours of a Windows contrast theme
    Q_PROPERTY(bool textBar READ textBar WRITE setTextBar NOTIFY readingDefaultsChanged) // shown beside selected words
    Q_PROPERTY(bool scrollLock READ scrollLock WRITE setScrollLock NOTIFY readingDefaultsChanged) // its buttons are in the status bar
    Q_PROPERTY(bool webAddresses READ webAddresses WRITE setWebAddresses NOTIFY readingDefaultsChanged) // printed ones work as links
    Q_PROPERTY(bool bookView READ bookView WRITE setBookView NOTIFY readingDefaultsChanged) // the layout and direction set in the book
    Q_PROPERTY(bool textCursor READ textCursor WRITE setTextCursor NOTIFY readingDefaultsChanged) // the arrow keys go through the text (F7)
    Q_PROPERTY(bool keepZoom READ keepZoom WRITE setKeepZoom NOTIFY readingDefaultsChanged) // links and bookmarks leave the zoom alone
    Q_PROPERTY(bool searchDiacritics READ searchDiacritics WRITE setSearchDiacritics NOTIFY searchOptionsChanged)
    Q_PROPERTY(int searchMatch READ searchMatch WRITE setSearchMatch NOTIFY searchOptionsChanged) // reader::SearchMatch
    Q_PROPERTY(int searchFlags READ searchFlags NOTIFY searchOptionsChanged) // all of these, for reader::searchOptions
    Q_PROPERTY(bool searchHighlightAll READ searchHighlightAll WRITE setSearchHighlightAll NOTIFY searchHighlightAllChanged)
    Q_PROPERTY(QStringList recentSearches READ recentSearches NOTIFY recentSearchesChanged)
    Q_PROPERTY(QStringList recentCommands READ recentCommands NOTIFY recentSearchesChanged)
    Q_PROPERTY(bool searchWholeWords READ searchWholeWords WRITE setSearchWholeWords NOTIFY searchOptionsChanged)
    Q_PROPERTY(QStringList pinnedFiles READ pinnedFiles NOTIFY recentFilesChanged)
    // N5.3 Preferences → Identity: who you are, for notes, bookmarks and exports
    // you create. Kept in this file only; never sent anywhere.
    Q_PROPERTY(QString systemUserName READ systemUserName CONSTANT) // signs comments until a name is given
    Q_PROPERTY(QString identityName READ identityName WRITE setIdentityName NOTIFY identityChanged)
    Q_PROPERTY(QString identityOrganization READ identityOrganization WRITE setIdentityOrganization NOTIFY identityChanged)
    Q_PROPERTY(QString identityEmail READ identityEmail WRITE setIdentityEmail NOTIFY identityChanged)
    // N5.3 Preferences → Security.
    Q_PROPERTY(bool recheckOnReturn READ recheckOnReturn WRITE setRecheckOnReturn NOTIFY securityChanged)
    Q_PROPERTY(bool showDocumentStatus READ showDocumentStatus WRITE setShowDocumentStatus NOTIFY securityChanged)
    // Comment tools (N6.4). Each tool keeps its own style: toolStyles.<tool> has color,
    // opacity, width (points) and fontSize (points). setToolStyle changes some of them.
    Q_PROPERTY(QVariantMap toolStyles READ toolStyles NOTIFY toolStylesChanged)
    Q_PROPERTY(bool keepTool READ keepTool WRITE setKeepTool NOTIFY commentingChanged)
    // What a colour means to the reader, by "#rrggbb": "proof", "doubt" (shown instead of its name).
    Q_PROPERTY(QVariantMap colorNames READ colorNames WRITE setColorNames NOTIFY commentingChanged)
    // Looks kept to use again, by tool: up to maxSavedStyles maps like the ones of toolStyles.
    Q_PROPERTY(QVariantMap savedStyles READ savedStyles NOTIFY savedStylesChanged)
    Q_PROPERTY(QStringList ownColors READ ownColors NOTIFY commentingChanged) // "#rrggbb", the newest first
    Q_PROPERTY(int noteWidth READ noteWidth WRITE setNoteWidth NOTIFY commentingChanged)       // of a new pop-up note, in pixels
    Q_PROPERTY(int noteTextSize READ noteTextSize WRITE setNoteTextSize NOTIFY commentingChanged) // in pixels
    Q_PROPERTY(QString noteFont READ noteFont WRITE setNoteFont NOTIFY commentingChanged) // "": the one of the program
    Q_PROPERTY(bool notesFollow READ notesFollow WRITE setNotesFollow NOTIFY commentingChanged) // a note stays in view while its page is
    Q_PROPERTY(bool tidyShapes READ tidyShapes WRITE setTidyShapes NOTIFY commentingChanged) // the pencil held still makes a rough shape tidy
    Q_PROPERTY(QVariantMap commentSummary READ commentSummary WRITE setCommentSummary NOTIFY commentingChanged) // the last choices of Summarize Comments: type, paper, size, open
    Q_PROPERTY(QVariantMap autoBookmarks READ autoBookmarks WRITE setAutoBookmarks NOTIFY commentingChanged) // the last choices of Auto Create Bookmarks
    Q_PROPERTY(bool openNewNotes READ openNewNotes WRITE setOpenNewNotes NOTIFY commentingChanged)
    Q_PROPERTY(bool commentBar READ commentBar WRITE setCommentBar NOTIFY commentingChanged) // the small bar at a chosen comment
    Q_PROPERTY(bool noteSigns READ noteSigns WRITE setNoteSigns NOTIFY commentingChanged)    // on the page, at marks and shapes with a note
    Q_PROPERTY(bool inkChooses READ inkChooses WRITE setInkChooses NOTIFY commentingChanged) // a click with the pencil on a drawing chooses it
    Q_PROPERTY(bool wordsInNote READ wordsInNote WRITE setWordsInNote NOTIFY commentingChanged) // the marked words go into the note
    Q_PROPERTY(bool singleKeys READ singleKeys WRITE setSingleKeys NOTIFY commentingChanged)    // one letter chooses a tool
    Q_PROPERTY(qreal eraserSize READ eraserSize WRITE setEraserSize NOTIFY commentingChanged) // points across
    Q_PROPERTY(bool eraserPartial READ eraserPartial WRITE setEraserPartial NOTIFY commentingChanged)
    Q_PROPERTY(int joinStrokesMs READ joinStrokesMs WRITE setJoinStrokesMs NOTIFY commentingChanged) // 0: never
    Q_PROPERTY(bool penPressure READ penPressure WRITE setPenPressure NOTIFY commentingChanged)
    Q_PROPERTY(int pressureResponse READ pressureResponse WRITE setPressureResponse NOTIFY commentingChanged) // 0 soft, 1 medium, 2 hard
    Q_PROPERTY(bool steadyPen READ steadyPen WRITE setSteadyPen NOTIFY commentingChanged)
    // The button on the side of the pen: 0 right-click, 1 eraser, 2 lasso.
    Q_PROPERTY(int penButton READ penButton WRITE setPenButton NOTIFY commentingChanged)
    Q_PROPERTY(QStringList recentFiles READ recentFiles NOTIFY recentFilesChanged)
    Q_PROPERTY(QStringList recentFolders READ recentFolders NOTIFY recentFilesChanged)
    Q_PROPERTY(QStringList pinnedFolders READ pinnedFolders NOTIFY recentFilesChanged)
    Q_PROPERTY(int recentLimit READ recentLimit WRITE setRecentLimit NOTIFY recentFilesChanged)
    // ADR-0011: the welcome dialog was shown once; updates are checked only
    // when asked unless the user turned on automatic checks (off by default).
    Q_PROPERTY(bool welcomeShown READ welcomeShown WRITE setWelcomeShown NOTIFY welcomeChanged)
    Q_PROPERTY(bool autoCheckUpdates READ autoCheckUpdates WRITE setAutoCheckUpdates NOTIFY updatesChanged)
    // How often Atlas looks for a new version by itself: every 1, 3 (default)
    // or 7 days, or 0 for never (only when Check for Updates is pressed).
    Q_PROPERTY(int updateCheckDays READ updateCheckDays WRITE setUpdateCheckDays NOTIFY updatesChanged)
    // A new version is installed when Atlas closes; off: it is downloaded and waits.
    Q_PROPERTY(bool installUpdates READ installUpdates WRITE setInstallUpdates NOTIFY updatesChanged)
    Q_PROPERTY(bool welcomeAgain READ welcomeAgain WRITE setWelcomeAgain NOTIFY welcomeChanged) // also at the next start
    // Questions the reader does not want again.
    Q_PROPERTY(bool recentTabOrder READ recentTabOrder WRITE setRecentTabOrder NOTIFY tabsChanged) // Ctrl+Tab goes to the tab used last
    Q_PROPERTY(bool wheelSwitchesTabs READ wheelSwitchesTabs WRITE setWheelSwitchesTabs NOTIFY tabsChanged)
    Q_PROPERTY(bool doubleClickClosesTab READ doubleClickClosesTab WRITE setDoubleClickClosesTab NOTIFY tabsChanged)
    Q_PROPERTY(bool askBeforeCloseAll READ askBeforeCloseAll WRITE setAskBeforeCloseAll NOTIFY tabsChanged)
    Q_PROPERTY(bool askBeforeClose READ askBeforeClose WRITE setAskBeforeClose NOTIFY questionsChanged)
    Q_PROPERTY(bool askBeforeSave READ askBeforeSave WRITE setAskBeforeSave NOTIFY questionsChanged)
    Q_PROPERTY(QStringList trustedSites READ trustedSites WRITE setTrustedSites NOTIFY questionsChanged)
    Q_PROPERTY(QDateTime lastUpdateCheck READ lastUpdateCheck NOTIFY updatesChanged)

public:
    explicit AppPreferences(QString settingsFile, QObject* parent = nullptr);

    [[nodiscard]] QString language() const { return language_; }
    [[nodiscard]] QString languageChoice() const { return languageChoice_; }
    void setLanguage(const QString& language); // en, ar, ur, or "system" for the language of Windows
    // The first of the reader's Windows languages that Atlas speaks.
    [[nodiscard]] static QString firstKnownLanguage(const QStringList& windowsLanguages);
    [[nodiscard]] static QString windowsLanguage();
    // What every setting is in a new profile, by name.
    Q_INVOKABLE static QVariantMap defaults();
    [[nodiscard]] QString themeMode() const { return themeMode_; }
    void setThemeMode(const QString& mode);
    [[nodiscard]] bool dark() const;
    [[nodiscard]] bool touchMode() const { return touchMode_; }
    void setTouchMode(bool enabled);
    [[nodiscard]] QString ownPaper() const { return ownPaper_; }
    [[nodiscard]] QString ownInk() const { return ownInk_; }
    Q_INVOKABLE void setOwnColors(const QColor& paper, const QColor& ink);
    [[nodiscard]] bool pageGaps() const { return pageGaps_; }
    void setPageGaps(bool value);
    [[nodiscard]] int readingColors() const { return readingColors_; }
    void setReadingColors(int colors);

    // Skins (Foxit model): "classic" neutral title bar or "colorful" in the theme colour.
    [[nodiscard]] QString skin() const { return skin_; }
    void setSkin(const QString& skin);
    [[nodiscard]] int themeColor() const { return themeColor_; }
    void setThemeColor(int index);
    [[nodiscard]] bool ribbonCollapsed() const { return ribbonCollapsed_; }
    void setRibbonCollapsed(bool collapsed);
    // 0 show, 1 auto-hide, 2 hide (View > View Setting > Status Bar).
    [[nodiscard]] int statusBarMode() const { return statusBarMode_; }
    void setStatusBarMode(int mode);
    // Text size of the bookmark tree in pixels at 100% (Foxit: A+ / A-, pinch, Ctrl+wheel).
    [[nodiscard]] int bookmarkTextSize() const { return bookmarkTextSize_; }
    void setBookmarkTextSize(int size);
    // Foxit: Options → Wrap Long Bookmarks. Off: one line, full title on hover.
    [[nodiscard]] bool libraryCards() const { return libraryCards_; }
    void setLibraryCards(bool cards);
    [[nodiscard]] bool hideBookmarksAfterUse() const { return hideBookmarksAfterUse_; }
    void setHideBookmarksAfterUse(bool value);
    [[nodiscard]] bool wrapBookmarks() const { return wrapBookmarks_; }
    void setWrapBookmarks(bool wrap);
    [[nodiscard]] QString bookmarkZoom() const { return bookmarkZoom_; }
    void setBookmarkZoom(const QString& zoom);
    [[nodiscard]] QVariantMap bookmarkLook() const { return bookmarkLook_; }
    void setBookmarkLook(const QVariantMap& look);
    static constexpr int kBookmarkTextMin = 10;
    static constexpr int kBookmarkTextMax = 32;
    static constexpr int kBookmarkTextDefault = 14;
    // Navigation pane: open panel ("" = hidden, "pages", …) and its width.
    [[nodiscard]] QString navPanel() const { return navPanel_; }
    void setNavPanel(const QString& panel);
    [[nodiscard]] bool windowMaximized() const { return windowMaximized_; }
    // Where the window was left, or the middle of the main screen when it would not be seen there.
    Q_INVOKABLE QRect windowPlace(int width, int height) const;
    Q_INVOKABLE void saveWindowPlace(const QRect& place, bool maximized); // an empty place keeps the last one
    [[nodiscard]] int navPanelWidth() const { return navPanelWidth_; }
    void setNavPanelWidth(int width);
    [[nodiscard]] int rightPanelWidth() const { return rightPanelWidth_; }
    void setRightPanelWidth(int width);
    // Right panel: "" hidden or "search".
    [[nodiscard]] QString rightPanel() const { return rightPanel_; }
    void setRightPanel(const QString& panel);
    // Page Display defaults (Preferences → Page Display): 0 single … 3 continuous facing, 4 by the shape of the page;
    // zoom 0 fit width, 1 fit page, 2 actual size, 3 fit height, 4 defaultZoomPercent.
    [[nodiscard]] int defaultPageDisplay() const { return defaultPageDisplay_; }
    void setDefaultPageDisplay(int value);
    [[nodiscard]] int defaultZoom() const { return defaultZoom_; }
    [[nodiscard]] int defaultReadingDirection() const { return defaultReadingDirection_; }
    void setDefaultReadingDirection(int value);
    void setDefaultZoom(int value);
    [[nodiscard]] bool rememberPosition() const { return rememberPosition_; }
    void setRememberPosition(bool value);
    [[nodiscard]] bool searchMatchCase() const { return searchMatchCase_; }
    void setSearchMatchCase(bool value);
    [[nodiscard]] bool searchText() const { return searchText_; }
    void setSearchText(bool value);
    [[nodiscard]] bool searchBookmarks() const { return searchBookmarks_; }
    void setSearchBookmarks(bool value);
    [[nodiscard]] bool searchComments() const { return searchComments_; }
    void setSearchComments(bool value);
    [[nodiscard]] bool searchDiacritics() const { return searchDiacritics_; }
    void setSearchDiacritics(bool value);
    [[nodiscard]] int searchMatch() const { return searchMatch_; }
    void setSearchMatch(int value);
    [[nodiscard]] int searchFlags() const;
    [[nodiscard]] bool searchHighlightAll() const { return searchHighlightAll_; }
    void setSearchHighlightAll(bool value);
    [[nodiscard]] QStringList recentSearches() const { return recentSearches_; }
    [[nodiscard]] QStringList recentCommands() const { return recentCommands_; } // run from the title bar's search
    Q_INVOKABLE void addRecentCommand(const QString& id);
    Q_INVOKABLE void addRecentSearch(const QString& words);
    [[nodiscard]] bool searchWholeWords() const { return searchWholeWords_; }
    void setSearchWholeWords(bool value);
    [[nodiscard]] int defaultZoomPercent() const { return defaultZoomPercent_; }
    void setDefaultZoomPercent(int percent) { setReading(defaultZoomPercent_, std::clamp(percent, 5, 6400)); }
    [[nodiscard]] int openingPanel() const { return openingPanel_; }
    void setOpeningPanel(int choice) { setReading(openingPanel_, std::clamp(choice, 0, 4)); }
    [[nodiscard]] bool printedNumbers() const { return printedNumbers_; }
    void setPrintedNumbers(bool printed) { setReading(printedNumbers_, printed); }
    [[nodiscard]] bool readingRuler() const { return readingRuler_; }
    void setReadingRuler(bool on) { setReading(readingRuler_, on); }
    [[nodiscard]] bool handSelectsText() const { return handSelectsText_; }
    void setHandSelectsText(bool on) { setReading(handSelectsText_, on); }
    [[nodiscard]] bool contrastPages() const { return contrastPages_; }
    void setContrastPages(bool on) { setReading(contrastPages_, on); }
    [[nodiscard]] bool textBar() const { return textBar_; }
    void setTextBar(bool on) { setReading(textBar_, on); }
    [[nodiscard]] bool scrollLock() const { return scrollLock_; }
    void setScrollLock(bool on) { setReading(scrollLock_, on); }
    [[nodiscard]] bool webAddresses() const { return webAddresses_; }
    void setWebAddresses(bool on) { setReading(webAddresses_, on); }
    [[nodiscard]] int snapshotDpi() const { return snapshotDpi_; }
    void setSnapshotDpi(int value);
    [[nodiscard]] bool keepZoom() const { return keepZoom_; }
    [[nodiscard]] bool textCursor() const { return textCursor_; }
    void setTextCursor(bool value);
    void setKeepZoom(bool value);
    [[nodiscard]] bool bookView() const { return bookView_; }
    void setBookView(bool value);
    [[nodiscard]] static QString systemUserName();
    [[nodiscard]] QString identityName() const { return identityName_; }
    void setIdentityName(const QString& value);
    [[nodiscard]] QString identityOrganization() const { return identityOrganization_; }
    void setIdentityOrganization(const QString& value);
    [[nodiscard]] QString identityEmail() const { return identityEmail_; }
    void setIdentityEmail(const QString& value);
    [[nodiscard]] bool recheckOnReturn() const { return recheckOnReturn_; }
    void setRecheckOnReturn(bool value);
    [[nodiscard]] bool showDocumentStatus() const { return showDocumentStatus_; }
    void setShowDocumentStatus(bool value);
    [[nodiscard]] bool welcomeShown() const { return welcomeShown_; }
    void setWelcomeShown(bool value);
    [[nodiscard]] bool autoCheckUpdates() const { return updateCheckDays_ > 0; }
    void setAutoCheckUpdates(bool value);
    [[nodiscard]] int updateCheckDays() const { return updateCheckDays_; }
    void setUpdateCheckDays(int days);
    [[nodiscard]] QDateTime lastUpdateCheck() const { return lastUpdateCheck_; }
    void setLastUpdateCheck(const QDateTime& when);
    // A version the user chose to skip; newer ones are still offered.
    [[nodiscard]] bool installUpdates() const { return installUpdates_; }
    void setInstallUpdates(bool value);
    [[nodiscard]] bool welcomeAgain() const { return welcomeAgain_; }
    void setWelcomeAgain(bool value);
    [[nodiscard]] bool recentTabOrder() const { return recentTabOrder_; }
    void setRecentTabOrder(bool on) { setAnd(recentTabOrder_, on, &AppPreferences::tabsChanged); }
    [[nodiscard]] bool wheelSwitchesTabs() const { return wheelSwitchesTabs_; }
    void setWheelSwitchesTabs(bool on) { setAnd(wheelSwitchesTabs_, on, &AppPreferences::tabsChanged); }
    [[nodiscard]] bool doubleClickClosesTab() const { return doubleClickClosesTab_; }
    void setDoubleClickClosesTab(bool on) { setAnd(doubleClickClosesTab_, on, &AppPreferences::tabsChanged); }
    [[nodiscard]] bool askBeforeCloseAll() const { return askBeforeCloseAll_; }
    void setAskBeforeCloseAll(bool on) { setAnd(askBeforeCloseAll_, on, &AppPreferences::tabsChanged); }
    [[nodiscard]] bool askBeforeClose() const { return askBeforeClose_; }
    void setAskBeforeClose(bool value);
    [[nodiscard]] bool askBeforeSave() const { return askBeforeSave_; }
    void setAskBeforeSave(bool value);
    [[nodiscard]] QStringList trustedSites() const { return trustedSites_; }
    void setTrustedSites(const QStringList& sites);
    // The site a web link leads to ("example.com"), empty for anything else.
    Q_INVOKABLE QString siteOf(const QString& link) const;
    Q_INVOKABLE bool trustsLink(const QString& link) const;
    Q_INVOKABLE void trustLink(const QString& link);
    // The version the reader was told of, and the one setup was last started for.
    [[nodiscard]] QString noticedUpdate() const { return noticedUpdate_; }
    void setNoticedUpdate(const QString& version);
    [[nodiscard]] QString lastVersion() const { return lastVersion_; } // the Atlas that ran last
    void setLastVersion(const QString& version);
    [[nodiscard]] QString triedUpdate() const { return triedUpdate_; }
    void setTriedUpdate(const QString& version);
    [[nodiscard]] QString skippedUpdate() const { return skippedUpdate_; }
    void setSkippedUpdate(const QString& version);
    [[nodiscard]] QVariantMap toolStyles() const { return toolStyles_; }
    Q_INVOKABLE void setToolStyle(const QString& tool, const QVariantMap& changes);
    [[nodiscard]] bool keepTool() const { return keepTool_; }
    void setKeepTool(bool keep) { setCommenting(keepTool_, keep); }
    [[nodiscard]] QVariantMap colorNames() const { return colorNames_; }
    void setColorNames(const QVariantMap& names);
    static constexpr int maxSavedStyles = 9;
    [[nodiscard]] QVariantMap savedStyles() const { return savedStyles_; }
    Q_INVOKABLE void saveStyle(const QString& tool, const QVariantMap& look); // nothing when it is kept already
    Q_INVOKABLE void removeSavedStyle(const QString& tool, int index);
    Q_INVOKABLE void nameSavedStyle(const QString& tool, int index, const QString& name); // under "name" in its map
    Q_INVOKABLE void moveSavedStyle(const QString& tool, int from, int to);
    static constexpr int maxOwnColors = 5;
    [[nodiscard]] QStringList ownColors() const { return ownColors_; }
    Q_INVOKABLE void addOwnColor(const QColor& color);
    [[nodiscard]] int noteWidth() const { return noteWidth_; }
    void setNoteWidth(int width) { setCommenting(noteWidth_, std::clamp(width, 180, 800)); }
    [[nodiscard]] int noteTextSize() const { return noteTextSize_; }
    void setNoteTextSize(int size) { setCommenting(noteTextSize_, std::clamp(size, 10, 32)); }
    [[nodiscard]] bool tidyShapes() const { return tidyShapes_; }
    void setTidyShapes(bool tidy) { setCommenting(tidyShapes_, tidy); }
    [[nodiscard]] QVariantMap commentSummary() const { return commentSummary_; }
    void setCommentSummary(const QVariantMap& choices);
    [[nodiscard]] QVariantMap autoBookmarks() const { return autoBookmarks_; }
    void setAutoBookmarks(const QVariantMap& choices);
    [[nodiscard]] bool openNewNotes() const { return openNewNotes_; }
    void setOpenNewNotes(bool open) { setCommenting(openNewNotes_, open); }
    [[nodiscard]] bool commentBar() const { return commentBar_; }
    void setCommentBar(bool show) { setCommenting(commentBar_, show); }
    [[nodiscard]] QString noteFont() const { return noteFont_; }
    void setNoteFont(const QString& family) { setCommenting(noteFont_, family.simplified().left(100)); }
    [[nodiscard]] bool notesFollow() const { return notesFollow_; }
    void setNotesFollow(bool on) { setCommenting(notesFollow_, on); }
    [[nodiscard]] bool noteSigns() const { return noteSigns_; }
    void setNoteSigns(bool show) { setCommenting(noteSigns_, show); }
    [[nodiscard]] bool inkChooses() const { return inkChooses_; }
    void setInkChooses(bool on) { setCommenting(inkChooses_, on); }
    [[nodiscard]] bool wordsInNote() const { return wordsInNote_; }
    void setWordsInNote(bool copy) { setCommenting(wordsInNote_, copy); }
    [[nodiscard]] bool singleKeys() const { return singleKeys_; }
    void setSingleKeys(bool on) { setCommenting(singleKeys_, on); }
    [[nodiscard]] qreal eraserSize() const { return eraserSize_; }
    void setEraserSize(qreal points);
    [[nodiscard]] bool eraserPartial() const { return eraserPartial_; }
    void setEraserPartial(bool partial) { setCommenting(eraserPartial_, partial); }
    [[nodiscard]] int joinStrokesMs() const { return joinStrokesMs_; }
    void setJoinStrokesMs(int milliseconds);
    [[nodiscard]] bool penPressure() const { return penPressure_; }
    void setPenPressure(bool on) { setCommenting(penPressure_, on); }
    [[nodiscard]] int pressureResponse() const { return pressureResponse_; }
    void setPressureResponse(int response);
    [[nodiscard]] int penButton() const { return penButton_; }
    void setPenButton(int choice) { setCommenting(penButton_, std::clamp(choice, 0, 2)); }
    [[nodiscard]] bool steadyPen() const { return steadyPen_; }
    void setSteadyPen(bool on) { setCommenting(steadyPen_, on); }
    [[nodiscard]] QStringList pinnedFiles() const { return pinnedFiles_; }
    Q_INVOKABLE void setPinned(const QString& path, bool pinned);
    // The notice that a book has no text to search or copy, closed once, stays closed for that book.
    Q_INVOKABLE bool textNoticeClosed(const QString& path) const;
    Q_INVOKABLE void closeTextNotice(const QString& path);
    // Last reading position per file (History): page, zoom, fit, display.
    Q_INVOKABLE QVariantMap positionFor(const QString& path) const;
    // Where the reader left pop-up notes in this file, by comment: how far from its own place
    // and how large, in pixels. Kept and forgotten with the positions. An empty rect forgets one.
    Q_INVOKABLE QVariantMap notePlaces(const QString& path) const;
    Q_INVOKABLE void saveNotePlace(const QString& path, const QString& id, const QRectF& place);
    // The file was found again elsewhere: its place, unless there is one already.
    Q_INVOKABLE void movePosition(const QString& from, const QString& to);
    Q_INVOKABLE void savePosition(const QString& path, int page, double zoom, int fitMode, int display,
                                  bool rightToLeft = false, bool coverPage = false, double down = 0.0, double across = 0.0, int turns = 0, int pages = 0);
    // A folder or a book was found elsewhere: its recent and pinned files, and the places of the given books.
    Q_INVOKABLE void movePlace(const QString& from, const QString& to, const QStringList& oldPaths, const QStringList& newPaths);
    // Most recent first, at most recentLimit paths besides the pinned ones.
    [[nodiscard]] QStringList recentFiles() const { return recentFiles_; }
    Q_INVOKABLE void addRecentFile(const QString& path);
    Q_INVOKABLE void removeRecentFile(const QString& path);
    Q_INVOKABLE QString recentDate(const QString& path) const { return recentDates_.value(path); } // when it was opened last
    // The pinned folders, then up to six more that hold the files opened last.
    [[nodiscard]] QStringList recentFolders() const;
    [[nodiscard]] QStringList pinnedFolders() const { return pinnedFolders_; }
    Q_INVOKABLE void setFolderPinned(const QString& folder, bool pinned);
    Q_INVOKABLE void removeRecentFolder(const QString& folder); // until a file in it is opened again
    [[nodiscard]] int recentLimit() const { return recentLimit_; }
    void setRecentLimit(int limit);
    // Preferences → History: forget unpinned recent files and saved reading positions.
    Q_INVOKABLE void clearHistory();
    // Something to clear: an unpinned recent file or a saved reading position.
    Q_INVOKABLE bool hasHistory() const;

    static constexpr int kThemeColorCount = 7; // 0 = DerekSol (default), then the Atlas colours

    // From the command line, for this run. Every other setting is still saved, and
    // so is a language or theme the user then picks.
    void overrideLanguage(const QString& language);
    void overrideThemeMode(const QString& mode);
    // A test run leaves the profile as it found it.
    void saveNothing() { persist_ = false; }

    [[nodiscard]] static QString normalizedLanguage(const QString& value);
    [[nodiscard]] static QString normalizedThemeMode(const QString& value);

signals:
    void identityChanged();
    void welcomeChanged();
    void updatesChanged();
    void questionsChanged();
    void tabsChanged();
    void securityChanged();
    void languageChanged();
    void themeChanged();
    void touchModeChanged();
    void ownPairChanged();
    void pageGapsChanged();
    void readingColorsChanged();
    void skinChanged();
    void ribbonCollapsedChanged();
    void statusBarModeChanged();
    void bookmarkTextSizeChanged();
    void libraryCardsChanged();
    void wrapBookmarksChanged();
    void newBookmarksChanged();
    void recentFilesChanged();
    void navPanelChanged();
    void rightPanelChanged();
    void readingDefaultsChanged();
    void searchOptionsChanged();
    void searchHighlightAllChanged();
    void recentSearchesChanged();
    void toolStylesChanged();
    void savedStylesChanged();
    void commentingChanged();

private:
    void trimRecentFiles(QStringList& files) const;
    template <typename T> void setReading(T& value, T next) { setAnd(value, next, &AppPreferences::readingDefaultsChanged); }
    template <typename T> void setAnd(T& value, T next, void (AppPreferences::*changed)()) {
        if (value == next) return;
        value = next;
        save();
        emit (this->*changed)();
    }
    template <typename T> void setCommenting(T& value, T next) { setAnd(value, std::move(next), &AppPreferences::commentingChanged); }
    void save() const;
    void applyLayoutDirection() const;

    QString settingsFile_;
    QString language_{QStringLiteral("en")};
    QString languageChoice_{QStringLiteral("system")};
    QString themeMode_{QStringLiteral("system")};
    bool touchMode_{};
    QString ownPaper_{QStringLiteral("#e6e6e6")};
    QString ownInk_{QStringLiteral("#1f1f1f")};
    bool pageGaps_{true};
    int readingColors_{};
    QString skin_{QStringLiteral("colorful")};
    int themeColor_{};
    bool ribbonCollapsed_{};
    int statusBarMode_{};
    int bookmarkTextSize_{kBookmarkTextDefault};
    bool libraryCards_{};
    bool hideBookmarksAfterUse_{};
    bool wrapBookmarks_{false};
    QString bookmarkZoom_;
    QVariantMap bookmarkLook_;
    QStringList recentFiles_;
    QHash<QString, QString> recentDates_;
    int recentLimit_{20};
    QString navPanel_;
    QRect windowPlace_;
    bool windowMaximized_{};
    int navPanelWidth_{240};
    QString rightPanel_;
    int rightPanelWidth_{300};
    int defaultPageDisplay_{1};
    int defaultZoom_{};
    int defaultZoomPercent_{100};
    int openingPanel_{};
    bool printedNumbers_{true};
    bool readingRuler_{};
    bool handSelectsText_{true};
    bool textBar_{true};
    bool contrastPages_{true};
    bool scrollLock_{};
    bool webAddresses_{true};
    int defaultReadingDirection_{};
    bool rememberPosition_{true};
    bool searchMatchCase_{};
    bool searchWholeWords_{};
    bool searchDiacritics_{};
    int searchMatch_{};
    bool searchHighlightAll_{true};
    QStringList recentSearches_;
    QStringList recentCommands_;
    int snapshotDpi_{300};
    bool keepZoom_{};
    bool textCursor_{};
    bool bookView_{true};
    bool searchText_{true};
    bool searchBookmarks_{};
    bool searchComments_{};
    QString identityName_;
    QString identityOrganization_;
    QString identityEmail_;
    bool recheckOnReturn_{true};
    bool showDocumentStatus_{true};
    QVariantMap toolStyles_;
    QVariantMap colorNames_;
    QVariantMap savedStyles_;
    bool keepTool_{false};
    int noteWidth_{248};
    int noteTextSize_{14};
    bool tidyShapes_{true};
    bool wordsInNote_{false};
    bool openNewNotes_{false};
    bool commentBar_{true};
    bool noteSigns_{true};
    bool notesFollow_{true};
    QString noteFont_;
    QStringList ownColors_;
    bool inkChooses_{false};
    QVariantMap autoBookmarks_;
    QVariantMap commentSummary_;
    bool singleKeys_{false};
    qreal eraserSize_{12.0};
    bool eraserPartial_{true};
    int joinStrokesMs_{2000};
    bool penPressure_{true};
    int pressureResponse_{1};
    bool steadyPen_{};
    int penButton_{};
    QStringList pinnedFiles_;
    QStringList pinnedFolders_;
    QStringList removedFolders_;
    bool welcomeShown_{};
    int updateCheckDays_{3};
    QDateTime lastUpdateCheck_;
    QString skippedUpdate_;
    QString noticedUpdate_;
    QString triedUpdate_;
    QString lastVersion_;
    bool installUpdates_{true};
    bool welcomeAgain_{};
    bool askBeforeSave_{true};
    bool askBeforeClose_{true};
    bool recentTabOrder_{true};
    bool wheelSwitchesTabs_{true};
    bool doubleClickClosesTab_{false};
    bool askBeforeCloseAll_{true};
    QStringList trustedSites_;
    bool persist_{true};
    // The user's own choice while a command line one is in use.
    std::optional<QString> savedThemeMode_;
};

} // namespace atlas::app
