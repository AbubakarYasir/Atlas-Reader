// Preferences that the reader relies on (N4.4): per-book position memory,
// pinned recent files and Clear History. Uses a temporary settings file.
#include "app/settings/AppPreferences.h"

#include <QColor>
#include <QGuiApplication>
#include <QMetaProperty>
#include <QScreen>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimeZone>

#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

using atlas::app::AppPreferences;

// Something else than the setting has now, tried until the setting takes it.
QVariantList others(const QVariant& now) {
    switch (now.typeId()) {
    case QMetaType::Bool: return {!now.toBool()};
    case QMetaType::Int: {
        QVariantList tries;
        for (const int by : {1, -1, 2, 4, 20, 50, -20, 150, 900}) tries << now.toInt() + by;
        return tries;
    }
    case QMetaType::Double: return {now.toDouble() + 3, now.toDouble() - 1};
    case QMetaType::QString: return {QStringLiteral("ur"), QStringLiteral("dark"), QStringLiteral("fitWidth"), QStringLiteral("comments"),
                                     QStringLiteral("format"), QStringLiteral("classic"), QStringLiteral("red"), QStringLiteral("page"),
                                     QStringLiteral("Arial"), QStringLiteral("ابو بکر")};
    case QMetaType::QStringList: return {QStringList{QStringLiteral("example.org")}};
    case QMetaType::QVariantMap: return {QVariantMap{{QStringLiteral("bold"), true}, {QStringLiteral("#ff0000"), QStringLiteral("proof")},
                                                             {QStringLiteral("plain"), true}, {QStringLiteral("noRepeats"), true},
                                                             {QStringLiteral("open"), false}},
                                                 QVariantMap{{QStringLiteral("plain"), false}, {QStringLiteral("noRepeats"), false},
                                                             {QStringLiteral("open"), true}}};
    default: return {};
    }
}

// Every setting that can be changed is still changed at the next start.
void everySettingIsKept(const QString& file) {
    const QMetaObject& all = AppPreferences::staticMetaObject;
    int kept = 0;
    std::string lost;
    for (int i = all.propertyOffset(); i < all.propertyCount(); ++i) {
        const QMetaProperty setting = all.property(i);
        if (!setting.isWritable()) continue;
        QFile::remove(file);
        QVariant wanted;
        {
            AppPreferences prefs{file};
            const QVariant before = setting.read(&prefs);
            for (const QVariant& other : others(before)) {
                setting.write(&prefs, other);
                if (setting.read(&prefs) != before) break;
            }
            wanted = setting.read(&prefs);
            if (wanted == before) { lost += std::string{" "} + setting.name() + " (could not be changed)"; continue; }
        }
        AppPreferences again{file};
        if (setting.read(&again) == wanted) ++kept;
        else lost += std::string{" "} + setting.name();
    }
    require(lost.empty(), "Settings not kept:" + lost);
    require(kept > 70, "Every setting was looked at.");
}

// A settings file with nonsense in it still opens, and what is read from it can be used:
// writing it back changes nothing, so every value was brought into its range.
void damagedFileOpens(const QString& file) {
    QFile::remove(file);
    const QMetaObject& all = AppPreferences::staticMetaObject;
    {
        AppPreferences prefs{file};
        for (int i = all.propertyOffset(); i < all.propertyCount(); ++i) {
            const QMetaProperty setting = all.property(i);
            if (!setting.isWritable()) continue;
            const QVariant before = setting.read(&prefs);
            for (const QVariant& other : others(before)) {
                setting.write(&prefs, other);
                if (setting.read(&prefs) != before) break;
            }
        }
    }
    const QStringList keys = QSettings{file, QSettings::IniFormat}.allKeys();
    for (const QVariant& nonsense : QVariantList{QStringLiteral("xyz"), -999999, 1e99, QString{}, QStringList{QStringLiteral("a"), QStringLiteral("b")}}) {
        QFile::remove(file);
        {
            QSettings raw{file, QSettings::IniFormat};
            for (const QString& key : keys) raw.setValue(key, nonsense);
        }
        AppPreferences prefs{file};
        for (int i = all.propertyOffset(); i < all.propertyCount(); ++i) {
            const QMetaProperty setting = all.property(i);
            const QVariant read = setting.read(&prefs);
            if (!setting.isWritable()) continue;
            setting.write(&prefs, read);
            require(setting.read(&prefs) == read, std::string{"Out of range: "} + setting.name() + " from " + nonsense.toString().toStdString());
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    QGuiApplication app{argc, argv};
    try {
        QTemporaryDir dir;
        require(dir.isValid(), "temporary directory");
        const QString file = dir.filePath(QStringLiteral("settings.ini"));
        const QString book = QStringLiteral("C:/Books/كتاب.pdf");
        everySettingIsKept(dir.filePath(QStringLiteral("each.ini")));
        damagedFileOpens(dir.filePath(QStringLiteral("damaged.ini")));
        {
            atlas::app::AppPreferences prefs{file};
            require(prefs.positionFor(book).isEmpty(), "A new book has no saved position.");
            prefs.savePosition(book, 42, 1.5, 0, 2);
            const QVariantMap saved = prefs.positionFor(book);
            require(saved.value(QStringLiteral("page")).toInt() == 42 &&
                        qFuzzyCompare(saved.value(QStringLiteral("zoom")).toDouble(), 1.5) &&
                        saved.value(QStringLiteral("display")).toInt() == 2,
                    "A saved position must come back.");

            const QString moved = QStringLiteral("D:/New/كتاب.pdf");
            prefs.movePosition(book, moved);
            require(prefs.positionFor(moved).value(QStringLiteral("page")).toInt() == 42, "A file found elsewhere keeps its place.");
            prefs.savePosition(moved, 7, 1.0, 0, 1);
            prefs.movePosition(book, moved);
            require(prefs.positionFor(moved).value(QStringLiteral("page")).toInt() == 7, "A place of its own is not replaced.");
            {
                atlas::app::AppPreferences shelf{dir.filePath(QStringLiteral("shelf.ini"))};
                const QString was = QStringLiteral("D:/Books/a/one.pdf");
                const QString now = QStringLiteral("E:/Library/Books/a/one.pdf");
                shelf.addRecentFile(QStringLiteral("D:/Books two/two.pdf"));
                shelf.addRecentFile(was);
                shelf.setPinned(was, true);
                shelf.savePosition(was, 12, 1.0, 1, 1, false, false, 0.0, 0.0, 0, 300);
                shelf.movePlace(QStringLiteral("D:/Books"), QStringLiteral("E:/Library/Books"), {was}, {now});
                require(shelf.recentFiles() == QStringList{now, QStringLiteral("D:/Books two/two.pdf")} && shelf.pinnedFiles() == QStringList{now},
                        "Recent and pinned files go with their folder, and no other.");
                require(shelf.positionFor(now).value(QStringLiteral("page")).toInt() == 12 && shelf.positionFor(now).value(QStringLiteral("pages")).toInt() == 300,
                        "And the place in the book.");
            }
            {
                atlas::app::AppPreferences shelf{dir.filePath(QStringLiteral("folders.ini"))};
                const QStringList drives{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")};
                for (const QString& name : drives) shelf.addRecentFile(QStringLiteral("D:/%1/book.pdf").arg(name));
                shelf.addRecentFile(QStringLiteral("D:/a/second.pdf"));
                require(shelf.recentFolders() == QStringList{QStringLiteral("D:/a"), QStringLiteral("D:/c"), QStringLiteral("D:/b")}, "The folder used last comes first, once.");
                shelf.setFolderPinned(QStringLiteral("D:/b"), true);
                shelf.removeRecentFolder(QStringLiteral("D:/c"));
                require(shelf.recentFolders() == QStringList{QStringLiteral("D:/b"), QStringLiteral("D:/a")}, "A pinned one leads, a removed one is gone.");
                require(shelf.recentFiles().size() == 4, "Its files stay in their list.");
                shelf.addRecentFile(QStringLiteral("D:/c/book.pdf"));
                require(shelf.recentFolders().contains(QStringLiteral("D:/c")), "It is back once a file in it is opened.");
                shelf.removeRecentFolder(QStringLiteral("D:/c"));
                shelf.movePlace(QStringLiteral("D:/b"), QStringLiteral("E:/b"), {}, {});
                require(atlas::app::AppPreferences{dir.filePath(QStringLiteral("folders.ini"))}.recentFolders()
                            == QStringList{QStringLiteral("E:/b"), QStringLiteral("D:/a")}, "Kept for the next start, and moved with its folder.");
            }
            for (int i = 0; i < 7; ++i) prefs.addRecentCommand(QString::number(i));
            prefs.addRecentCommand(QStringLiteral("4"));
            require(prefs.recentCommands() == QStringList{QStringLiteral("4"), QStringLiteral("6"), QStringLiteral("5"), QStringLiteral("3"), QStringLiteral("2")},
                    "The last five commands, each once, the newest first.");
            require(prefs.bookView(), "A book is shown as it asks to be, unless the reader says otherwise.");
            prefs.setBookView(false);

            for (int i = 0; i < 30; ++i) prefs.addRecentFile(QStringLiteral("C:/Books/%1.pdf").arg(i));
            prefs.setPinned(QStringLiteral("C:/Books/25.pdf"), true);
            for (int i = 30; i < 60; ++i) prefs.addRecentFile(QStringLiteral("C:/Books/%1.pdf").arg(i));
            require(prefs.recentFiles().contains(QStringLiteral("C:/Books/25.pdf")),
                    "A pinned file must survive the Recent list limit.");
            const auto unpinned = prefs.recentFiles().size() - 1;
            for (int i = 0; i < 60; ++i) prefs.setPinned(QStringLiteral("C:/Books/%1.pdf").arg(i), true);
            prefs.addRecentFile(QStringLiteral("C:/Books/new.pdf"));
            require(prefs.recentFiles().first() == QStringLiteral("C:/Books/new.pdf"),
                    "A newly opened book is listed however many books are pinned.");
            for (int i = 0; i < 60; ++i)
                if (i != 25) prefs.setPinned(QStringLiteral("C:/Books/%1.pdf").arg(i), false);
            prefs.addRecentFile(QStringLiteral("C:/Books/newer.pdf"));
            require(prefs.recentFiles().size() == unpinned + 1, "Without the pins the list is back at its limit.");
            require(prefs.hasHistory(), "There is a history to clear.");
            require(QDateTime::fromString(prefs.recentDate(QStringLiteral("C:/Books/newer.pdf")), Qt::ISODate).isValid(),
                    "The list knows when a file was opened.");
            prefs.setRecentLimit(10);
            require(prefs.recentFiles().size() == 11, "A shorter list drops the oldest at once, not the pinned.");
        }
        {
            atlas::app::AppPreferences prefs{file};
            require(prefs.positionFor(book).value(QStringLiteral("page")).toInt() == 42,
                    "Positions must persist across restarts.");
            // Read back from the file, the values must be numbers: QML compares the
            // fit mode with ===, and a string "1" reopened every book at a fixed zoom.
            const QVariantMap reread = prefs.positionFor(book);
            require(reread.value(QStringLiteral("fit")).typeId() == QMetaType::Int
                        && reread.value(QStringLiteral("page")).typeId() == QMetaType::Int
                        && reread.value(QStringLiteral("display")).typeId() == QMetaType::Int
                        && reread.value(QStringLiteral("zoom")).typeId() == QMetaType::Double,
                    "A reopened position has numbers, not text.");
            require(prefs.pinnedFiles() == QStringList{QStringLiteral("C:/Books/25.pdf")}, "Pins must persist.");
            require(!prefs.bookView(), "The choice about the book's own view persists.");
            require(prefs.recentLimit() == 10 && !prefs.recentDate(QStringLiteral("C:/Books/newer.pdf")).isEmpty(),
                    "The length of the list and its dates are kept.");
            prefs.closeTextNotice(book);
            require(prefs.textNoticeClosed(book) && !prefs.textNoticeClosed(QStringLiteral("C:/Books/25.pdf")), "The notice about missing text is closed for one book.");
            prefs.clearHistory();
            require(!prefs.textNoticeClosed(book), "Clear History forgets that the notice was closed.");
            require(prefs.recentFiles() == QStringList{QStringLiteral("C:/Books/25.pdf")},
                    "Clear History keeps pinned files only.");
            require(prefs.positionFor(book).isEmpty(), "Clear History forgets reading positions.");
            require(!prefs.hasHistory(), "With only pinned files left there is nothing to clear.");
            // N5.3 Identity and Security: exact text in any script, defaults on.
            require(prefs.recheckOnReturn() && prefs.showDocumentStatus(), "Security options default on.");
            prefs.setIdentityName(QStringLiteral("  أبو بكر ياسر  "));
            prefs.setIdentityOrganization(QStringLiteral("ڈیرک سول"));
            prefs.setIdentityEmail(QStringLiteral("reader@example.org"));
            prefs.setRecheckOnReturn(false);
            prefs.setNavPanel(QStringLiteral("nonsense"));
            require(prefs.navPanel().isEmpty(), "Unknown navigation panels are closed.");
            prefs.setNavPanel(QStringLiteral("signatures"));
            prefs.setIdentityName(QString(1000, QLatin1Char('x')));
            require(prefs.identityName().size() == 256, "Identity text is capped.");
            prefs.setIdentityName(QStringLiteral("  أبو بكر ياسر  "));
            // ADR-0011: welcome once; updates are looked for every 3 days unless changed.
            require(!prefs.welcomeShown() && prefs.updateCheckDays() == 3 && !prefs.lastUpdateCheck().isValid()
                        && prefs.skippedUpdate().isEmpty(),
                    "A new profile has seen no welcome and checks for updates every 3 days.");
            prefs.setWelcomeShown(true);
            require(prefs.installUpdates() && prefs.askBeforeSave() && prefs.askBeforeClose() && prefs.trustedSites().isEmpty() && !prefs.welcomeAgain(), "What a new profile asks.");
            prefs.setInstallUpdates(false);
            prefs.setAskBeforeSave(false);
            prefs.setAskBeforeClose(false);
            require(prefs.recentTabOrder() && prefs.wheelSwitchesTabs() && !prefs.doubleClickClosesTab() && prefs.askBeforeCloseAll(), "Tabs begin as in Foxit.");
            prefs.setRecentTabOrder(false);
            prefs.setWheelSwitchesTabs(false);
            prefs.setDoubleClickClosesTab(true);
            prefs.setAskBeforeCloseAll(false);
            const QVariantMap usual = atlas::app::AppPreferences::defaults();
            require(usual.value(QStringLiteral("askBeforeClose")).toBool() && usual.value(QStringLiteral("recentTabOrder")).toBool()
                        && usual.value(QStringLiteral("recentLimit")).toInt() == 20 && !usual.value(QStringLiteral("doubleClickClosesTab")).toBool(),
                    "The usual settings are those of a new profile.");
            require(prefs.commentBar() && !prefs.openNewNotes(), "Comments begin as they always did.");
            require(prefs.noteSigns() && !prefs.inkChooses(), "A sign at each note, and the pencil draws on drawings.");
            prefs.setNoteSigns(false);
            prefs.setInkChooses(true);
            prefs.setCommentBar(false);
            prefs.setOpenNewNotes(true);
            prefs.trustLink(QStringLiteral("https://Shamela.WS/book/1?x=y"));
            prefs.trustLink(QStringLiteral("https://shamela.ws/other"));
            prefs.trustLink(QStringLiteral("mailto:a@shamela.ws"));
            require(prefs.trustedSites() == QStringList{QStringLiteral("shamela.ws")} && prefs.trustsLink(QStringLiteral("http://shamela.ws")), "One site, once.");
            for (const char* other : {"https://shamela.ws.example.com", "https://shamela.ws@example.com/", "https://www.shamela.ws", "file:///shamela.ws",
                                      "https://sh\xd0\xb0mela.ws"})
                require(!prefs.trustsLink(QString::fromUtf8(other)), other);
            prefs.setUpdateCheckDays(0);
            require(!prefs.autoCheckUpdates(), "Never turns automatic checks off.");
            prefs.setUpdateCheckDays(5);
            require(prefs.updateCheckDays() == 3, "An unknown interval falls back to 3 days.");
            prefs.setUpdateCheckDays(7);
            prefs.setSkippedUpdate(QStringLiteral("2.0.0-beta.3"));
            prefs.setLastUpdateCheck(QDateTime(QDate(2026, 11, 30), QTime(9, 15), QTimeZone::utc()));
            prefs.setRememberPosition(false);
            prefs.savePosition(book, 7, 1.0, 1, 1);
            require(prefs.positionFor(book).isEmpty(), "With remembering off, nothing is saved.");
        }
        {
            atlas::app::AppPreferences prefs{file};
            require(prefs.identityName() == QStringLiteral("  أبو بكر ياسر  ") &&
                        prefs.identityOrganization() == QStringLiteral("ڈیرک سول") &&
                        prefs.identityEmail() == QStringLiteral("reader@example.org"),
                    "Identity persists exactly as typed.");
            require(!prefs.recheckOnReturn() && prefs.showDocumentStatus(), "Security options persist.");
            require(!prefs.recentTabOrder() && !prefs.wheelSwitchesTabs() && prefs.doubleClickClosesTab() && !prefs.askBeforeCloseAll(), "Tab choices persist.");
            require(prefs.navPanel() == QStringLiteral("signatures"), "The Signatures panel stays open across restarts.");
            require(!prefs.installUpdates() && !prefs.askBeforeSave() && !prefs.askBeforeClose() && !prefs.commentBar() && !prefs.noteSigns() && prefs.inkChooses() && prefs.openNewNotes() && prefs.trustsLink(QStringLiteral("https://shamela.ws/x")), "What is not asked again stays so.");
            require(prefs.welcomeShown() && prefs.updateCheckDays() == 7 && prefs.skippedUpdate() == QStringLiteral("2.0.0-beta.3")
                        && prefs.lastUpdateCheck() == QDateTime(QDate(2026, 11, 30), QTime(9, 15), QTimeZone::utc()),
                    "Welcome and update choices persist.");
        }
        {
            // DerekSol is the default skin colour; a beta.3 colour keeps its colour.
            const QString fresh = dir.filePath(QStringLiteral("fresh.ini"));
            require(atlas::app::AppPreferences{fresh}.themeColor() == 0, "DerekSol is the default skin colour.");
            const QString old = dir.filePath(QStringLiteral("old.ini"));
            {
                QSettings legacy{old, QSettings::IniFormat};
                legacy.setValue(QStringLiteral("themeColor"), 2); // beta.3 "sky"
            }
            atlas::app::AppPreferences migrated{old};
            require(migrated.themeColor() == 3, "A beta.3 skin colour must keep its colour after DerekSol was added.");
            require(migrated.bookmarkTextSize() == 14, "Bookmark text starts at 14 px.");
            migrated.setBookmarkTextSize(99);
            require(migrated.bookmarkTextSize() == 32, "Bookmark text size is capped.");
            migrated.setBookmarkTextSize(18);
            require(!migrated.wrapBookmarks(), "Long bookmarks are on one line by default, as in Foxit.");
            require(migrated.defaultReadingDirection() == 0, "Books read left to right unless the reader chooses otherwise.");
            migrated.setDefaultReadingDirection(1);
            require(!migrated.textCursor(), "The text cursor is off until it is asked for.");
            require(!migrated.keepZoom() && migrated.snapshotDpi() == 300, "Links set the zoom and pictures are 300 dpi unless changed.");
            migrated.setKeepZoom(true);
            migrated.setTextCursor(true);
            migrated.setSnapshotDpi(5000);
            migrated.setDefaultZoom(4);
            require(migrated.handSelectsText() && migrated.webAddresses() && migrated.printedNumbers() && !migrated.scrollLock() && !migrated.readingRuler() && migrated.openingPanel() == 0, "Reading as usual.");
            migrated.setDefaultZoomPercent(9000);
            migrated.setDefaultPageDisplay(4);
            migrated.setOpeningPanel(2);
            migrated.setHandSelectsText(false);
            migrated.setReadingRuler(true);
            migrated.setWebAddresses(false);
            migrated.setPrintedNumbers(false);
            migrated.setScrollLock(true);
            migrated.savePosition(QStringLiteral("C:/books/turned.pdf"), 4, 1.0, 1, 2, false, false, 0.0, 0.0, 3);
            const QRect room = QGuiApplication::primaryScreen()->availableGeometry();
            const QRect middle = migrated.windowPlace(500, 400);
            require(room.contains(middle) && middle.size() == QSize(500, 400), "The first time the window stands in the middle.");
            migrated.saveWindowPlace({room.right() + 5000, 100, 600, 500}, false);
            require(migrated.windowPlace(500, 400) == middle, "A screen that is gone is not used.");
            migrated.saveWindowPlace({room.x() + 40, room.y() + 30, 620, 510}, false);
            migrated.saveWindowPlace({}, true);
            migrated.setSearchDiacritics(true);
            migrated.setSearchMatch(3);
            require(migrated.searchFlags() & 32, "Words near each other.");
            migrated.setSearchMatch(2);
            require(migrated.searchFlags() == (4 | 16), "One number for the search options.");
            for (int i = 0; i < 12; ++i) migrated.addRecentSearch(QStringLiteral("word %1 ").arg(i));
            migrated.addRecentSearch(QStringLiteral("word 5"));
            migrated.savePosition(QStringLiteral("C:/books/urdu.pdf"), 7, 1.0, 1, 2, true);
            migrated.savePosition(QStringLiteral("C:/books/english.pdf"), 3, 1.0, 1, 2, false);
            migrated.savePosition(QStringLiteral("C:/books/cover.pdf"), 4, 1.0, 1, 2, false, true, 0.25, 0.5);
            migrated.setWrapBookmarks(true);
            migrated.setBookmarkZoom(QStringLiteral("width"));
            migrated.setBookmarkLook({{QStringLiteral("bold"), true}, {QStringLiteral("color"), QStringLiteral("#ff0000")}});
            migrated.setThemeColor(3);
            atlas::app::AppPreferences reread{old};
            require(reread.bookmarkTextSize() == 18 && reread.themeColor() == 3 && reread.wrapBookmarks(),
                    "Text size, wrapping and skin colour persist.");
            require(reread.bookmarkZoom() == QStringLiteral("width") && reread.bookmarkLook().value(QStringLiteral("bold")).toBool() && !reread.bookmarkLook().value(QStringLiteral("italic")).toBool()
                        && reread.bookmarkLook().value(QStringLiteral("color")).toString() == QStringLiteral("#ff0000"), "The zoom and look of new bookmarks persist.");
            reread.setBookmarkZoom(QStringLiteral("nonsense"));
            require(reread.bookmarkZoom().isEmpty(), "Only a zoom Atlas knows.");
            require(reread.defaultReadingDirection() == 1, "The default reading direction persists.");
            require(reread.searchFlags() == (4 | 16) && reread.recentSearches().size() == 10 && reread.recentSearches().first() == QStringLiteral("word 5")
                        && reread.recentSearches().count(QStringLiteral("word 5")) == 1, "The last ten searches are kept, each once.");
            require(reread.windowMaximized() && reread.windowPlace(500, 400) == QRect(room.x() + 40, room.y() + 30, 620, 510), "The window comes back, and what it was before it was maximised.");
            require(reread.positionFor(QStringLiteral("C:/books/turned.pdf")).value(QStringLiteral("turns")).toInt() == 3, "The page stays turned.");
            require(reread.textCursor(), "The text cursor stays on.");
            require(reread.keepZoom() && reread.snapshotDpi() == 600 && reread.defaultZoom() == 4 && reread.defaultZoomPercent() == 6400, "Zoom and picture settings persist, within their limits.");
            require(reread.defaultPageDisplay() == 4 && reread.openingPanel() == 2 && !reread.handSelectsText() && !reread.webAddresses() && !reread.printedNumbers() && reread.scrollLock() && reread.readingRuler(),
                    "The choices for reading persist.");
            require(reread.positionFor(QStringLiteral("C:/books/urdu.pdf")).value(QStringLiteral("rightToLeft")).toBool()
                        && !reread.positionFor(QStringLiteral("C:/books/english.pdf")).value(QStringLiteral("rightToLeft")).toBool(),
                    "Each book keeps its own reading direction.");
            require(reread.positionFor(QStringLiteral("C:/books/cover.pdf")).value(QStringLiteral("down")).toDouble() == 0.25
                        && reread.positionFor(QStringLiteral("C:/books/cover.pdf")).value(QStringLiteral("across")).toDouble() == 0.5,
                    "The part of the page comes back too.");
            require(reread.positionFor(QStringLiteral("C:/books/cover.pdf")).value(QStringLiteral("coverPage")).toBool()
                        && !reread.positionFor(QStringLiteral("C:/books/urdu.pdf")).value(QStringLiteral("coverPage")).toBool(),
                    "Each book remembers whether its cover stands alone.");
        }
        {
            // Comment tools: each keeps its own style, within what can be drawn.
            const QString ini = dir.filePath(QStringLiteral("tools.ini"));
            const auto style = [](const atlas::app::AppPreferences& prefs, const char* tool) {
                return prefs.toolStyles().value(QString::fromLatin1(tool)).toMap();
            };
            {
                atlas::app::AppPreferences prefs{ini};
                require(!prefs.keepTool() && prefs.joinStrokesMs() == 2000, "After one comment the Hand is back, and quick strokes join, as in Foxit.");
                require(style(prefs, "typewriter").value(QStringLiteral("fontSize")).toDouble() == 9.0
                            && style(prefs, "typewriter").value(QStringLiteral("color")).value<QColor>() == QColor(0, 0, 255),
                        "Typed text starts blue, 9 pt.");
                prefs.setToolStyle(QStringLiteral("pencil"), {{QStringLiteral("color"), QColor(1, 2, 3)}, {QStringLiteral("width"), 500.0}});
                prefs.setToolStyle(QStringLiteral("marker"), {{QStringLiteral("opacity"), 1.0}});
                prefs.setToolStyle(QStringLiteral("line"), {{QStringLiteral("color"), QStringLiteral("not a colour")}, {QStringLiteral("width"), QStringLiteral("x")}});
                require(style(prefs, "rectangle").value(QStringLiteral("fill")).value<QColor>().alpha() == 0
                            && !style(prefs, "pencil").contains(QStringLiteral("fill")) && style(prefs, "arrow").contains(QStringLiteral("dash"))
                            && style(prefs, "arrow").value(QStringLiteral("toEnd")).toString() == QStringLiteral("openArrow")
                            && style(prefs, "line").value(QStringLiteral("toEnd")).toString() == QStringLiteral("none"),
                        "Shapes start empty; an arrow starts with its head.");
                prefs.setToolStyle(QStringLiteral("arrow"), {{QStringLiteral("fromEnd"), QStringLiteral("circle")}, {QStringLiteral("toEnd"), QStringLiteral("hook")}});
                prefs.setToolStyle(QStringLiteral("cloud"), {{QStringLiteral("cloud"), 2}});
                prefs.setToolStyle(QStringLiteral("textbox"), {{QStringLiteral("frame"), QColor(9, 8, 7)}, {QStringLiteral("fill"), QStringLiteral("#ffffff")},
                                                              {QStringLiteral("family"), QStringLiteral("Urdu Typesetting")}, {QStringLiteral("bold"), true},
                                                              {QStringLiteral("align"), QStringLiteral("center")}});
                prefs.setToolStyle(QStringLiteral("rectangle"), {{QStringLiteral("fill"), QStringLiteral("#ffed00")}, {QStringLiteral("dash"), QStringLiteral("8 3 2 3")}});
                prefs.setToolStyle(QStringLiteral("rectangle"), {{QStringLiteral("dash"), QStringLiteral("x")}});
                prefs.setToolStyle(QStringLiteral("ellipse"), {{QStringLiteral("fill"), QColor(1, 2, 3)}});
                prefs.setToolStyle(QStringLiteral("ellipse"), {{QStringLiteral("fill"), QStringLiteral("transparent")}});
                prefs.setToolStyle(QStringLiteral("stapler"), {{QStringLiteral("width"), 3.0}});
                prefs.setRightPanel(QStringLiteral("format"));
                prefs.setNavPanel(QStringLiteral("comments"));
                prefs.setEraserSize(1000);
                prefs.setKeepTool(false);
                prefs.setWordsInNote(true);
                prefs.setSingleKeys(true);
                prefs.setNoteWidth(5000);
                prefs.setCommentSummary({{"type", QStringLiteral("csv")}, {"paper", QStringLiteral("napkin")}, {"size", QStringLiteral("large")}, {"open", false}});
                prefs.setAutoBookmarks({{"beginWith", QStringLiteral("مسئلہ, Lesson")}, {"plain", true}, {"noRepeats", false}, {"replace", true}});
                prefs.setNoteTextSize(17);
                prefs.setColorNames({{QStringLiteral("#FF0000"), QStringLiteral("  دلیل ")}, {QStringLiteral("#33cc00"), QStringLiteral(" ")},
                                     {QStringLiteral("red"), QStringLiteral("no")}});
                const QVariantMap look{{QStringLiteral("color"), QColor(4, 5, 6)}, {QStringLiteral("fill"), QColor(Qt::transparent)},
                                       {QStringLiteral("width"), 6.0}, {QStringLiteral("dash"), QStringLiteral("4 4")}, {QStringLiteral("kind"), QStringLiteral("x")}};
                prefs.saveStyle(QStringLiteral("rectangle"), look);
                prefs.saveStyle(QStringLiteral("rectangle"), look);
                for (int i = 0; i < 12; ++i) prefs.saveStyle(QStringLiteral("pencil"), {{QStringLiteral("width"), 1.0 + i}});
                prefs.removeSavedStyle(QStringLiteral("pencil"), 0);
                prefs.removeSavedStyle(QStringLiteral("pencil"), 40);
                prefs.saveStyle(QStringLiteral("stapler"), look);
                prefs.nameSavedStyle(QStringLiteral("rectangle"), 0, QStringLiteral("  دلیل "));
                prefs.saveStyle(QStringLiteral("rectangle"), look); // the same look, by now with a name
                prefs.moveSavedStyle(QStringLiteral("pencil"), 0, 2);
                prefs.moveSavedStyle(QStringLiteral("pencil"), 0, 40);
                for (const char* color : {"#112233", "#223344", "#334455", "#445566", "#556677", "#667788", "#445566"}) prefs.addOwnColor(QColor(color));
                prefs.addOwnColor(QColor(Qt::transparent));
                prefs.saveNotePlace(QStringLiteral("a.pdf"), QStringLiteral("one"), QRectF(-40, 12, 300, 200));
                prefs.saveNotePlace(QStringLiteral("a.pdf"), QStringLiteral("two"), QRectF(5, 5, 0, 0));
                prefs.saveNotePlace(QStringLiteral("a.pdf"), QStringLiteral("two"), {});
                prefs.movePosition(QStringLiteral("a.pdf"), QStringLiteral("b.pdf"));
                prefs.setNotesFollow(false);
                prefs.setNoteFont(QStringLiteral("Amiri"));
            }
            const atlas::app::AppPreferences prefs{ini};
            require(style(prefs, "pencil").value(QStringLiteral("color")).value<QColor>() == QColor(1, 2, 3)
                        && style(prefs, "pencil").value(QStringLiteral("width")).toDouble() == 72.0
                        && style(prefs, "highlight").value(QStringLiteral("color")).value<QColor>() != QColor(1, 2, 3),
                    "One tool's style is kept and leaves the others alone.");
            require(style(prefs, "marker").value(QStringLiteral("opacity")).toDouble() < 1.0, "A marker never hides the words.");
            require(style(prefs, "line").value(QStringLiteral("width")).toDouble() == 1.5
                        && style(prefs, "line").value(QStringLiteral("color")).value<QColor>() == QColor(255, 0, 0),
                    "A style that makes no sense changes nothing.");
            require(style(prefs, "rectangle").value(QStringLiteral("fill")).value<QColor>() == QColor(255, 237, 0)
                        && style(prefs, "rectangle").value(QStringLiteral("dash")).toString() == QStringLiteral("8 3 2 3")
                        && style(prefs, "ellipse").value(QStringLiteral("fill")).value<QColor>().alpha() == 0,
                    "Fill, no fill and dashes are remembered.");
            require(style(prefs, "arrow").value(QStringLiteral("fromEnd")).toString() == QStringLiteral("circle")
                        && style(prefs, "arrow").value(QStringLiteral("toEnd")).toString() == QStringLiteral("openArrow")
                        && style(prefs, "cloud").value(QStringLiteral("cloud")).toInt() == 2 && !style(prefs, "note").contains(QStringLiteral("toEnd")),
                    "Line ends and clouds are remembered; an end that does not exist changes nothing.");
            const QVariantMap box = style(prefs, "textbox");
            require(box.value(QStringLiteral("frame")).value<QColor>() == QColor(9, 8, 7) && box.value(QStringLiteral("fill")).value<QColor>() == QColor(Qt::white)
                        && box.value(QStringLiteral("family")).toString() == QStringLiteral("Urdu Typesetting") && box.value(QStringLiteral("bold")).toBool()
                        && !box.value(QStringLiteral("italic")).toBool() && box.value(QStringLiteral("align")).toString() == QStringLiteral("center")
                        && style(prefs, "callout").value(QStringLiteral("family")).toString().isEmpty(),
                    "The look of typed words is remembered for each tool.");
            require(prefs.ownColors() == QStringList({QStringLiteral("#445566"), QStringLiteral("#667788"), QStringLiteral("#556677"), QStringLiteral("#334455"), QStringLiteral("#223344")}),
                    "The last five colours, each once, the newest first.");
            require(prefs.notePlaces(QStringLiteral("a.pdf")) == QVariantMap{{QStringLiteral("one"), QRectF(-40, 12, 300, 200)}}
                        && prefs.notePlaces(QStringLiteral("b.pdf")).size() == 1 && prefs.notePlaces(QStringLiteral("c.pdf")).isEmpty(),
                    "Notes are found where they were left, also when the file has moved.");
            require(!prefs.notesFollow() && prefs.noteFont() == QStringLiteral("Amiri"), "Notes keep their font and whether they follow.");
            require(prefs.colorNames() == QVariantMap{{QStringLiteral("#ff0000"), QStringLiteral("دلیل")}}, "Names of colours are kept, empty ones are not.");
            require(prefs.noteWidth() == 800 && prefs.noteTextSize() == 17, "Pop-up notes keep their width and text size.");
            const QVariantMap choices = prefs.autoBookmarks();
            require(choices.value("beginWith").toString() == QStringLiteral("مسئلہ, Lesson") && choices.value("plain").toBool()
                        && !choices.value("noRepeats").toBool() && !choices.contains("replace"),
                    "The choices of Auto Create Bookmarks are kept, and nothing else.");
            const QVariantMap summary = prefs.commentSummary();
            require(summary.value("type").toString() == QStringLiteral("csv") && summary.value("size").toString() == QStringLiteral("large") && !summary.value("open").toBool()
                        && (summary.value("paper").toString() == QStringLiteral("A4") || summary.value("paper").toString() == QStringLiteral("Letter")),
                    "The choices for a summary are kept; paper nobody sells is the usual one.");
            const QVariantList kept = prefs.savedStyles().value(QStringLiteral("rectangle")).toList();
            require(kept.size() == 1 && prefs.savedStyles().size() == 2 && kept.front().toMap().value(QStringLiteral("name")) == QStringLiteral("دلیل"),
                    "A look is kept once, and only for tools that exist.");
            const QVariantMap one = kept.front().toMap();
            require(one.value(QStringLiteral("color")).value<QColor>() == QColor(4, 5, 6) && one.value(QStringLiteral("fill")).value<QColor>().alpha() == 0
                        && one.value(QStringLiteral("width")).toDouble() == 6.0 && one.value(QStringLiteral("dash")).toString() == QStringLiteral("4 4")
                        && !one.contains(QStringLiteral("kind")),
                    "With every part of it.");
            const QVariantList pencils = prefs.savedStyles().value(QStringLiteral("pencil")).toList();
            require(pencils.size() == 8 && pencils.front().toMap().value(QStringLiteral("width")).toDouble() == 3.0
                        && pencils.at(2).toMap().value(QStringLiteral("width")).toDouble() == 2.0,
                    "Nine at most, one deleted and one moved.");
            require(!prefs.toolStyles().contains(QStringLiteral("stapler")), "Only tools that exist have a style.");
            require(prefs.rightPanel() == QStringLiteral("format") && prefs.navPanel() == QStringLiteral("comments")
                        && prefs.eraserSize() == 72.0 && !prefs.keepTool() && prefs.wordsInNote() && prefs.singleKeys(),
                    "The Comments and Format panels and the eraser are remembered.");
        }
        {
            // Nobody has to read English to find the setting for another language.
            using atlas::app::AppPreferences;
            require(AppPreferences::firstKnownLanguage({QStringLiteral("ur-PK"), QStringLiteral("en-US")}) == QStringLiteral("ur")
                        && AppPreferences::firstKnownLanguage({QStringLiteral("fr-FR"), QStringLiteral("ar_EG")}) == QStringLiteral("ar")
                        && AppPreferences::firstKnownLanguage({QStringLiteral("de")}) == QStringLiteral("en")
                        && AppPreferences::firstKnownLanguage({QStringLiteral("arn")}) == QStringLiteral("en"),
                    "The first Windows language that Atlas speaks, or English.");
            {
                const QString fresh = dir.filePath(QStringLiteral("first.ini"));
                AppPreferences first{fresh};
                require(first.languageChoice() == QStringLiteral("system") && first.language() == AppPreferences::windowsLanguage(),
                        "The first start speaks the language of Windows.");
                first.setLanguage(first.language());
                require(AppPreferences{fresh}.languageChoice() == first.language(), "A language that was picked stays.");
                first.setLanguage(QStringLiteral("system"));
                require(AppPreferences{fresh}.languageChoice() == QStringLiteral("system"), "Windows can lead again.");
            }
            // Starting with a forced language once stopped everything from being saved,
            // so the welcome window came back at every start.
            const QString ini = dir.filePath(QStringLiteral("forced.ini"));
            { atlas::app::AppPreferences prefs{ini}; prefs.setLanguage(QStringLiteral("ur")); prefs.setThemeMode(QStringLiteral("dark")); }
            {
                atlas::app::AppPreferences prefs{ini};
                prefs.overrideLanguage(QStringLiteral("en"));
                prefs.overrideThemeMode(QStringLiteral("light"));
                prefs.setWelcomeShown(true);
            }
            {
                atlas::app::AppPreferences prefs{ini};
                require(prefs.welcomeShown() && prefs.language() == QStringLiteral("ur") && prefs.themeMode() == QStringLiteral("dark"),
                        "A forced language or theme lasts one run and everything else is saved.");
                prefs.overrideLanguage(QStringLiteral("ar"));
                prefs.setLanguage(QStringLiteral("ar"));
                prefs.overrideThemeMode(QStringLiteral("light"));
                prefs.setThemeMode(QStringLiteral("system"));
            }
            {
                atlas::app::AppPreferences prefs{ini};
                require(prefs.language() == QStringLiteral("ar") && prefs.themeMode() == QStringLiteral("system"),
                        "A choice the user makes replaces the forced one and is saved.");
                prefs.setLanguage(QStringLiteral("en"));
            }
        }
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << "app preferences tests passed\n";
    return 0;
}
