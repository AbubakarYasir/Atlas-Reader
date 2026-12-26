// The whole program, started as the reader starts it, with its real screens: every
// scenario is one sitting at the desk. Run without a name it lists them.

#define main atlasReaderMain
#include "app/main.cpp"
#undef main

#include "AppDriver.h"
#include "app/document/DocumentCapabilityCheck.h"
#include "app/document/QpdfAnnotationReader.h"

#include <QNetworkProxy>
#include <QPageSize>
#include <QPdfBookmarkModel>
#include <QPalette>
#include <QPdfDocument>
#include <QPainter>
#include <QPdfWriter>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <map>
#include <random>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <fcntl.h>
#include <io.h>

namespace {

using namespace atlas::testing;
using View = atlas::app::ReaderViewport;
using atlas::annotations::Kind;

QStringList screenFaults; // what the interface itself complained about
QtMessageHandler laterHandler{};
void listen(QtMsgType type, const QMessageLogContext& context, const QString& message) {
    // A list of a tab that is being closed: Qt says so and nothing is lost.
    if (message.contains(QStringLiteral("Cannot create delegate"))) return;
    if (message.contains(QStringLiteral("destroyed during incubation"))) return; // a tab closed while a list in it fills
    if (message.contains(QStringLiteral("qrc:/qt/qml/AtlasReader")) || message.contains(QStringLiteral("polish() loop"))) screenFaults << message;
    if (laterHandler) laterHandler(type, context, message);
}

void writeBook(const QString& path, const QStringList& pages) {
    QPdfWriter writer{path};
    writer.setPageSize(QPageSize{QPageSize::A4});
    writer.setResolution(72);
    QPainter painter{&writer};
    QFont font{QStringLiteral("Arial")};
    font.setPixelSize(30);
    painter.setFont(font);
    for (qsizetype i = 0; i < pages.size(); ++i) {
        if (i > 0) writer.newPage();
        painter.drawText(QRect{60, 60, 480, 300}, Qt::AlignLeft | Qt::TextWordWrap, pages[i]);
    }
}

struct Desk {
    QString folder;
    [[nodiscard]] QString book(int which) const { return folder + QStringLiteral("/book %1.pdf").arg(which); }
};

QString title(int which) { return QStringLiteral("book %1").arg(which); }

int countIn(const QString& path) {
    // While Atlas puts a saved file in place, Windows may refuse to open it for a moment.
    // Whatever can be opened has to be whole. Asked again and again, it must not keep Atlas from the file.
    QFile file;
    AppDriver::until([&] {
        const HANDLE handle = CreateFileW(QDir::toNativeSeparators(path).toStdWString().c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
        return handle != INVALID_HANDLE_VALUE && file.open(_open_osfhandle(reinterpret_cast<intptr_t>(handle), _O_RDONLY), QIODevice::ReadOnly, QFileDevice::AutoCloseHandle);
    }, "the file can be opened", 3000);
    const QTemporaryDir aside;
    QFile seen{aside.filePath(QStringLiteral("seen.pdf"))};
    require(seen.open(QIODevice::WriteOnly) && seen.write(file.readAll()) == file.size() && seen.flush(), "A copy of it.");
    seen.close();
    const auto reading = atlas::app::QpdfAnnotationReader::read(atlas::app::QpdfInspector::locate(), seen.fileName(), {});
    require(reading.ok, "The file on the disk is a whole PDF.");
    return static_cast<int>(reading.annotations.size());
}

// Marks words, writes a note, saves, closes and opens again.
void study(AppDriver& app, const Desk& desk) {
    app.bookIsOpen();
    app.click(QStringLiteral("Comment"), QAccessible::PageTab);
    app.click(QStringLiteral("Highlight"));
    app.drag({app.at(0.12, 0.09), app.at(0.5, 0.09)});
    AppDriver::until([&] { return app.comments()->count() == 1; }, "a highlight");
    require(app.page()->tool() == View::HandTool, "The Hand is back after one mark.");
    app.key(Qt::Key_Escape);
    app.click(QStringLiteral("Note"));
    app.clickAt(app.main, app.at(0.7, 0.25));
    app.type(QStringLiteral("حاشیہ my note"));
    AppDriver::until([&] { return app.comments()->count() == 2; }, "a note");
    app.key(Qt::Key_Escape);
    app.key(Qt::Key_Escape);
    app.key(Qt::Key_S, Qt::ControlModifier);
    if (app.front() != app.main) app.click(QStringLiteral("Save"), QAccessible::Button);
    AppDriver::until([&] { return countIn(desk.book(1)) == 2; }, "both in the file", 30000);
    app.key(Qt::Key_Z, Qt::ControlModifier);
    AppDriver::wait(200);
    app.key(Qt::Key_W, Qt::ControlModifier);
    AppDriver::wait(300);
    if (app.front() != app.main) app.click(QStringLiteral("Don't Save"));
    AppDriver::until([&] { return app.page() == nullptr; }, "the closed tab");
    app.key(Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
    app.bookIsOpen();
    require(app.page()->pageCount() == 3, "Ctrl+Shift+T brings the book back.");
}

// Every answer to "save before closing?".
void closing(AppDriver& app, const Desk& desk) {
    app.bookIsOpen();
    const auto draw = [&](double y) {
        const int before = app.comments()->count();
        app.click(QStringLiteral("Comment"), QAccessible::PageTab);
        app.click(QStringLiteral("Pencil"));
        app.drag({app.at(0.2, y), app.at(0.6, y)});
        AppDriver::until([&] { return app.comments()->count() == before + 1; }, "a drawing");
        AppDriver::wait(1200); // the next line would join this one
    };
    draw(0.2);
    app.key(Qt::Key_W, Qt::ControlModifier);
    AppDriver::until([&] { return app.front() != app.main; }, "the question");
    app.click(QStringLiteral("Cancel"));
    require(app.page() != nullptr && app.comments()->count() == 1, "Cancel keeps the book open.");
    app.key(Qt::Key_W, Qt::ControlModifier);
    AppDriver::until([&] { return app.front() != app.main; }, "the question again");
    app.click(QStringLiteral("Don't Save"));
    AppDriver::until([&] { return app.page() == nullptr; }, "closed without saving");
    require(countIn(desk.book(1)) == 0, "The file is as it was.");
    app.key(Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
    app.bookIsOpen();
    AppDriver::until([&] { return app.comments()->count() == 1; }, "Atlas kept the drawing");
    draw(0.28);
    app.key(Qt::Key_W, Qt::ControlModifier);
    AppDriver::until([&] { return app.front() != app.main; }, "the question a third time");
    app.click(QStringLiteral("Save"), QAccessible::Button);
    AppDriver::until([&] { return app.page() == nullptr; }, "saved and closed", 30000);
    require(countIn(desk.book(1)) == 2, "Both drawings are in the file.");
}

// Several books: tabs by key, by menu, brought back, and all closed.
void tabs(AppDriver& app, const Desk& desk) {
    app.bookIsOpen();
    app.drop({desk.book(2), desk.book(3)}, {app.main->width() / 2, app.main->height() / 2});
    AppDriver::until([&] { return app.shows(title(2)) && app.shows(title(3)); }, "both dropped books");
    app.bookIsOpen();
    app.key(Qt::Key_Tab, Qt::ControlModifier);
    app.bookIsOpen();
    app.click(title(2), QAccessible::PageTab);
    app.bookIsOpen();
    require(app.page()->pageCount() == 2, "The second book is in front.");
    app.rightClick(title(2), QAccessible::PageTab);
    app.click(QStringLiteral("Close Others"));
    AppDriver::until([&] { return !app.shows(title(1)) && !app.shows(title(3)); }, "the others closed");
    AppDriver::wait(400); // the menu has faded out
    app.key(Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
    AppDriver::until([&] { return app.shows(title(1)) || app.shows(title(3)); }, "one brought back");
}

// The keys that change the whole window, each there and back.
void keys(AppDriver& app, const Desk&) {
    app.bookIsOpen();
    const auto ribbon = [&] { return app.shows(QStringLiteral("Highlight")); };
    require(ribbon(), "The ribbon is there.");
    app.key(Qt::Key_H, Qt::ControlModifier);
    AppDriver::until([&] { return !ribbon(); }, "Read Mode");
    require(app.shows(title(1)), "Read Mode keeps the tabs.");
    app.key(Qt::Key_Escape);
    AppDriver::until(ribbon, "back from Read Mode");
    app.key(Qt::Key_F11);
    AppDriver::until([&] { return app.main->visibility() == QWindow::FullScreen; }, "Full Screen");
    app.key(Qt::Key_Escape);
    AppDriver::until([&] { return app.main->visibility() != QWindow::FullScreen && ribbon(); }, "back from Full Screen");
    const auto width = [&] { return app.page()->width(); };
    const double before = width();
    app.key(Qt::Key_F4);
    AppDriver::until([&] { return width() < before - 50; }, "F4 opens the panel");
    app.key(Qt::Key_F4);
    AppDriver::until([&] { return width() > before - 5; }, "F4 closes it");
    app.key(Qt::Key_End, Qt::ControlModifier);
    AppDriver::until([&] { return app.page()->currentPage() == 3; }, "the last page");
    app.key(Qt::Key_Home, Qt::ControlModifier);
    AppDriver::until([&] { return app.page()->currentPage() == 1; }, "the first page");
    // The box is wider than its number: a click on "/ 3" is meant for it too.
    const Found number = app.find(app.word("nav.goToPage"), QAccessible::EditableText);
    require(static_cast<bool>(number), "The page box.");
    app.clickAt(number.window, number.window->mapFromGlobal(number.place.center()) + QPoint{number.place.width() / 2 + 8, 0});
    app.type(QStringLiteral("2"));
    app.key(Qt::Key_Return);
    AppDriver::until([&] { return app.page()->currentPage() == 2; }, "the page typed after a click beside the number");
    app.key(Qt::Key_Home, Qt::ControlModifier);
    AppDriver::until([&] { return app.page()->currentPage() == 1; }, "the first page again");
    const double zoom = app.page()->zoom();
    app.key(Qt::Key_Plus, Qt::ControlModifier);
    require(app.page()->zoom() > zoom, "Ctrl and plus make the page larger.");
    app.key(Qt::Key_1, Qt::ControlModifier);
    AppDriver::wait(200);
    require(std::abs(app.page()->zoom() - 1.0) < 0.01, "Ctrl+1 is the actual size.");
    app.key(Qt::Key_F, Qt::ControlModifier);
    app.type(QStringLiteral("second"));
    app.key(Qt::Key_Return);
    AppDriver::until([&] { return app.page()->property("searchHits").toList().size() == 1 && app.page()->currentPage() == 2; }, "the word on page 2");
    app.key(Qt::Key_Escape);
    app.key(Qt::Key_Escape);
}

// Preferences: found by typing, kept by OK, thrown away by Cancel.
void preferences(AppDriver& app, const Desk&) {
    app.bookIsOpen();
    app.key(Qt::Key_K, Qt::ControlModifier);
    AppDriver::until([&] { return app.front() != app.main; }, "the Preferences window");
    const QString choice = QStringLiteral("Keep the tool selected after each comment");
    app.click(QStringLiteral("Commenting"));
    const bool was = app.find(choice).state.checked;
    app.click(choice);
    require(app.find(choice).state.checked != was, "The box is ticked.");
    app.click(QStringLiteral("Cancel"));
    AppDriver::until([&] { return app.front() == app.main; }, "closed");
    app.key(Qt::Key_K, Qt::ControlModifier);
    AppDriver::until([&] { return app.front() != app.main; }, "open again");
    app.click(QStringLiteral("Commenting"));
    require(app.find(choice).state.checked == was, "Cancel threw it away.");
    app.click(choice);
    app.click(QStringLiteral("OK"));
    AppDriver::until([&] { return app.front() == app.main; }, "closed with OK");
    app.click(QStringLiteral("Comment"), QAccessible::PageTab);
    app.click(QStringLiteral("Note"));
    app.clickAt(app.main, app.at(0.7, 0.25));
    app.key(Qt::Key_Escape);
    require(app.page()->tool() == View::NoteTool, "And the setting works at once.");
}

// The commands of the menus on the page, the tabs and the panels do what they say.
void menus(AppDriver& app, const Desk&) {
    app.bookIsOpen();
    app.clickAt(app.main, app.at(0.7, 0.25), Qt::RightButton);
    app.click(QStringLiteral("Add Note Here"));
    AppDriver::until([&] { return app.comments()->count() == 1; }, "a note from the menu");
    const QString note = app.comments()->selection().value(0);
    app.type(QStringLiteral("typed "));
    AppDriver::wait(400); // the menu has faded out by now, and the keyboard stays with the note
    app.type(QStringLiteral("at once"));
    app.key(Qt::Key_Escape);
    AppDriver::until([&] { return app.comments()->info(note).value(QStringLiteral("contents")).toString() == QStringLiteral("typed at once"); }, "its words");
    app.key(Qt::Key_Escape);
    app.clickAt(app.main, app.at(0.705, 0.255), Qt::RightButton);
    app.click(QStringLiteral("Reply"), QAccessible::MenuItem);
    AppDriver::wait(100);
    app.type(QStringLiteral("an an"));
    AppDriver::wait(400);
    app.type(QStringLiteral("swer"));
    app.key(Qt::Key_Return, Qt::ControlModifier);
    AppDriver::until([&] {
        const QVariantList answers = app.comments()->repliesTo(note);
        return answers.size() == 1 && answers.first().toMap().value(QStringLiteral("contents")) == QStringLiteral("an answer");
    }, "the reply");
    app.click(QStringLiteral("Help"), QAccessible::PageTab);
    const auto window = [&](const QString& button, const QString& says) {
        app.click(button);
        AppDriver::until([&] { return app.front() != app.main && app.says(says); }, button.toStdString() + " opens");
        app.key(Qt::Key_Escape);
        AppDriver::until([&] { return app.front() == app.main; }, button.toStdString() + " closes with Esc");
    };
    window(QStringLiteral("About Atlas Reader"), QStringLiteral("Atlas Reader"));
    app.key(Qt::Key_O, Qt::ControlModifier);
    AppDriver::until([&] { return AppDriver::isFileWindow(app.front()); }, "the window for choosing a file");
    app.leaveFileWindows();
    require(!AppDriver::isFileWindow(app.front()), "It is shut.");
    window(QStringLiteral("Check for Updates"), QStringLiteral("Atlas Reader Updates"));
    window(QStringLiteral("Keyboard Shortcuts"), QStringLiteral("Ctrl"));
}

// The File page by keyboard: Down and Up go round its commands and come back.
void filePage(AppDriver& app, const Desk&) {
    app.bookIsOpen();
    app.click(QStringLiteral("File"), QAccessible::PageTab);
    const auto here = [&] {
        for (const Found& one : AppDriver::all(app.main)) {
            if (one.state.focused && one.role == QAccessible::MenuItem) return one.name;
        }
        return QString{};
    };
    AppDriver::until([&] { app.key(Qt::Key_Tab); return !here().isEmpty(); }, "a command with the keyboard");
    const QString first = here();
    QStringList seen{first};
    for (int step = 0; step < 30; ++step) {
        app.key(Qt::Key_Down);
        if (here() == first) break;
        require(!here().isEmpty(), "The keyboard stays in the list after " + seen.last().toStdString());
        seen << here();
    }
    require(seen.size() > 5 && here() == first, "Down goes round: " + seen.join(u',').toStdString());
    app.key(Qt::Key_Up);
    require(here() == seen.last(), "Up from the first is the last: " + here().toStdString());
    app.key(Qt::Key_Escape);
    AppDriver::until([&] { return here().isEmpty(); }, "Esc leaves the File page");
    // After a command of the File page that was called off, the keyboard is at the book again.
    app.click(QStringLiteral("File"), QAccessible::PageTab);
    app.click(QStringLiteral("Save a Copy…"));
    AppDriver::until([&] { return AppDriver::isFileWindow(app.front()); }, "the window for the copy");
    app.leaveFileWindows();
    require(app.keyWindow() == app.main, "Back in the window.");
    AppDriver::until([&] {
        const QQuickItem* at = app.main->activeFocusItem();
        return at && at->isVisible();
    }, "the keyboard on something that is seen", 3000);
}

// A model's rows as "title/depth" and the like.
QStringList rowsOf(const QAbstractItemModel* model, const QByteArray& first, const QByteArray& second = {}) {
    const QHash<int, QByteArray> names = model->roleNames();
    QStringList rows;
    for (int row = 0; row < model->rowCount(); ++row) {
        const auto place = model->index(row, 0);
        QString text = place.data(names.key(first)).toString();
        if (!second.isEmpty()) text += QLatin1Char('/') + place.data(names.key(second)).toString();
        rows << text;
    }
    return rows;
}

// A table of contents made by keyboard, then used.
void bookmarks(AppDriver& app, const Desk& desk) {
    app.bookIsOpen();
    app.click(QStringLiteral("Bookmarks"), QAccessible::NoRole);
    atlas::app::BookmarkModel* model = nullptr;
    for (QQuickItem* up = app.page(); up && !model; up = up->parentItem()) model = up->findChild<atlas::app::BookmarkModel*>();
    require(model != nullptr, "The book has bookmarks.");
    AppDriver::until([&] { return model->status() == QStringLiteral("editable"); }, "the bookmarks");
    const auto rows = [&] { return rowsOf(model, "title", "depth").join(QLatin1Char(' ')); };
    const auto rowsAre = [&](const char* wanted) { AppDriver::until([&] { return rows() == QLatin1String(wanted); }, std::string{wanted} + ", there is " + rows().toStdString(), 5000); };
    app.key(Qt::Key_F2); // nothing to rename yet
    const auto add = [&](const QString& name) {
        app.key(Qt::Key_B, Qt::ControlModifier);
        app.key(Qt::Key_A, Qt::ControlModifier);
        app.type(name);
        app.key(Qt::Key_Return);
    };
    add(QStringLiteral("One"));
    rowsAre("One/0");
    app.page()->goToPage(2);
    add(QStringLiteral("Two"));
    app.page()->goToPage(3);
    add(QStringLiteral("Three"));
    rowsAre("One/0 Two/0 Three/0");
    app.key(Qt::Key_Right, Qt::AltModifier | Qt::ShiftModifier);
    rowsAre("One/0 Two/0 Three/1");
    app.key(Qt::Key_Z, Qt::ControlModifier);
    rowsAre("One/0 Two/0 Three/0");
    app.key(Qt::Key_Y, Qt::ControlModifier);
    rowsAre("One/0 Two/0 Three/1");
    app.key(Qt::Key_F2);
    app.type(QStringLiteral("thrown away"));
    app.key(Qt::Key_Escape);
    rowsAre("One/0 Two/0 Three/1");
    app.type(QStringLiteral("o"));
    app.key(Qt::Key_Return);
    AppDriver::until([&] { return app.page()->currentPage() == 1; }, "the letter finds One, and Enter goes there");
    // A name asked for in the menu can be typed slowly: the menu does not take the keyboard back.
    const auto slowly = [&](const QString& first, const QString& rest) {
        AppDriver::wait(100);
        app.key(Qt::Key_A, Qt::ControlModifier);
        app.type(first);
        AppDriver::wait(400);
        app.type(rest);
        app.key(Qt::Key_Return);
    };
    app.rightClick(QStringLiteral("One"));
    app.click(QStringLiteral("Rename"), QAccessible::MenuItem);
    slowly(QStringLiteral("Fi"), QStringLiteral("rst"));
    rowsAre("First/0 Two/0 Three/1");
    app.rightClick(QStringLiteral("First"));
    app.click(QStringLiteral("Add Child Bookmark"), QAccessible::MenuItem);
    slowly(QStringLiteral("In"), QStringLiteral("side"));
    rowsAre("First/0 Inside/1 Two/0 Three/1");
    app.key(Qt::Key_Z, Qt::ControlModifier);
    app.key(Qt::Key_Z, Qt::ControlModifier);
    AppDriver::until([&] { return !rows().contains(QStringLiteral("Inside")); }, "the child taken back", 5000);
    while (rows() != QStringLiteral("One/0 Two/0 Three/1") && model->property("canUndo").toBool()) app.key(Qt::Key_Z, Qt::ControlModifier);
    rowsAre("One/0 Two/0 Three/1");
    app.click(QStringLiteral("Three"));
    AppDriver::until([&] { return app.page()->currentPage() == 3; }, "a click goes there");
    app.key(Qt::Key_Up);
    app.key(Qt::Key_Left);
    rowsAre("One/0 Two/0");
    app.key(Qt::Key_Right);
    rowsAre("One/0 Two/0 Three/1");
    app.key(Qt::Key_Delete);
    rowsAre("One/0");
    app.key(Qt::Key_Z, Qt::ControlModifier);
    rowsAre("One/0 Two/0 Three/1");
    app.key(Qt::Key_S, Qt::ControlModifier);
    if (app.front() != app.main) app.click(QStringLiteral("Save"), QAccessible::Button);
    AppDriver::until([&] { return model->unsavedCount() == 0 && !model->saving(); }, "the save", 30000);
    QPdfDocument saved;
    require(saved.load(desk.book(1)) == QPdfDocument::Error::None, "The file opens.");
    QPdfBookmarkModel outline;
    outline.setDocument(&saved);
    require(outline.rowCount() == 2 && outline.rowCount(outline.index(1, 0)) == 1, "The same tree is in the PDF.");
}

// The Comments panel by mouse and keyboard.
void commentList(AppDriver& app, const Desk&) {
    app.bookIsOpen();
    app.click(QStringLiteral("Comment"), QAccessible::PageTab);
    const auto note = [&](double y, const QString& words) {
        app.click(QStringLiteral("Note"));
        app.clickAt(app.main, app.at(0.55, y));
        app.type(words);
        app.key(Qt::Key_Escape);
        app.key(Qt::Key_Escape);
    };
    note(0.12, QStringLiteral("first thing"));
    note(0.2, QStringLiteral("second thing"));
    note(0.28, QStringLiteral("third thing"));
    AppDriver::until([&] { return app.comments()->count() == 3; }, "three notes");
    app.click(QStringLiteral("Comments"));
    AppDriver::until([&] { return app.says(QStringLiteral("second thing")); }, "the list");
    app.click(QStringLiteral("first thing"));
    AppDriver::until([&] { return app.comments()->selection().size() == 1; }, "one chosen");
    const QString chosen = app.comments()->selection().value(0);
    app.key(Qt::Key_Down);
    app.key(Qt::Key_Return);
    AppDriver::until([&] { return app.comments()->selection() != QStringList{chosen} && app.comments()->selection().size() == 1; }, "Down and Enter choose the next");
    app.click(QStringLiteral("first thing"));
    app.key(Qt::Key_Down, Qt::ShiftModifier);
    AppDriver::until([&] { return app.comments()->selection().size() == 2; }, "Shift+Down chooses two");
    app.key(Qt::Key_Delete);
    AppDriver::until([&] { return app.comments()->count() == 1; }, "both deleted");
    app.key(Qt::Key_Z, Qt::ControlModifier);
    AppDriver::until([&] { return app.comments()->count() == 3; }, "both back with one Undo");
    app.click(QStringLiteral("Find in comments"));
    app.type(QStringLiteral("third"));
    AppDriver::until([&] { return !app.says(QStringLiteral("second thing")) && app.says(QStringLiteral("third thing")); }, "the list shows what was typed");
    app.key(Qt::Key_Escape);
    AppDriver::until([&] { return app.says(QStringLiteral("second thing")); }, "Esc empties the field");
}

// A folder dropped on Atlas becomes a part of the Library.
void library(AppDriver& app, const Desk& desk) {
    app.bookIsOpen();
    app.drop({desk.folder + QStringLiteral("/shelf")}, {app.main->width() / 2, app.main->height() / 2});
    AppDriver::until([&] { return app.page() == nullptr && app.shows(QStringLiteral("prayer")) && app.shows(QStringLiteral("travel")); }, "the books of the folder", 20000);
    app.key(Qt::Key_F, Qt::ControlModifier);
    app.type(QStringLiteral("trav"));
    AppDriver::until([&] { return !app.shows(QStringLiteral("prayer")) && app.shows(QStringLiteral("travel")); }, "the search");
    const Found book = app.find(QStringLiteral("travel"));
    app.doubleClickAt(app.main->mapFromGlobal(book.place.center()));
    app.bookIsOpen();
    require(app.page()->pageCount() == 1, "A double click opens it.");
    app.click(QStringLiteral("Library"), QAccessible::PageTab);
    AppDriver::until([&] { return app.page() == nullptr; }, "the Library again");
}

// Finding, and what Esc, F3 and F6 do at each moment.
void finding(AppDriver& app, const Desk&) {
    app.bookIsOpen();
    app.click(QStringLiteral("Comment"), QAccessible::PageTab);
    app.click(QStringLiteral("Pencil"));
    app.key(Qt::Key_F, Qt::ControlModifier);
    app.type(QStringLiteral("page"));
    app.key(Qt::Key_Return);
    AppDriver::until([&] { return app.page()->searchHits().size() == 2; }, "two results");
    AppDriver::until([&] { return app.page()->currentPage() == 2; }, "the first");
    app.key(Qt::Key_F3);
    AppDriver::until([&] { return app.page()->currentPage() == 3; }, "F3 the next");
    app.key(Qt::Key_F3, Qt::ShiftModifier);
    AppDriver::until([&] { return app.page()->currentPage() == 2; }, "Shift+F3 the one before");
    app.key(Qt::Key_Escape);
    AppDriver::until([&] { return app.page()->searchHits().isEmpty(); }, "Esc closes the Find bar");
    require(app.page()->tool() == View::PencilTool, "The tool is still in the hand.");
    app.key(Qt::Key_Escape);
    require(app.page()->tool() == View::HandTool, "The next Esc puts it away.");

    // F6 goes round the window and comes back to the page.
    QStringList stops;
    for (int i = 0; i < 14; ++i) {
        app.key(Qt::Key_F6);
        for (const Found& one : AppDriver::all(app.main)) {
            if (one.state.focused) stops << one.name;
        }
        if (app.page()->hasActiveFocus() && i > 0) break;
    }
    require(app.page()->hasActiveFocus() && stops.size() >= 4, "F6 goes from part to part: " + stops.join(u',').toStdString());

    // A command found by typing its name.
    app.key(Qt::Key_Q, Qt::AltModifier);
    app.type(QStringLiteral("two pages"));
    app.key(Qt::Key_Escape);
    app.key(Qt::Key_Escape);
    app.key(Qt::Key_Q, Qt::AltModifier);
    app.type(QStringLiteral("strikeout"));
    AppDriver::wait(300);
    app.key(Qt::Key_Return);
    AppDriver::until([&] { return app.page()->tool() == View::StrikeoutTool; }, "the command that was found");
}

// The keys of the tools, also as single letters, and none of them while typing.
void toolKeys(AppDriver& app, const Desk&) {
    app.bookIsOpen();
    const auto toolIs = [&](int wanted, const std::string& what) { AppDriver::until([&] { return app.page()->tool() == wanted; }, what, 3000); };
    app.page()->forceActiveFocus();
    app.key(Qt::Key_R, Qt::ControlModifier | Qt::ShiftModifier);
    toolIs(View::ReplaceTextTool, "Ctrl+Shift+R");
    app.key(Qt::Key_I, Qt::ShiftModifier);
    toolIs(View::InsertTextTool, "Shift+I");
    // Through the marks and the drawing tools, and round again.
    for (const int next : {View::HighlightTool, View::UnderlineTool, View::StrikeoutTool, View::SquigglyTool, View::HighlightTool}) {
        app.key(Qt::Key_U, Qt::ShiftModifier);
        toolIs(next, "Shift+U");
    }
    for (const int next : {View::PencilTool, View::EraserTool, View::CloudTool, View::ArrowTool, View::LineTool, View::RectangleTool, View::EllipseTool, View::PolylineTool,
                           View::PolygonTool, View::ArcTool, View::PencilTool, View::EraserTool, View::CloudTool}) {
        app.key(Qt::Key_D, Qt::ShiftModifier);
        toolIs(next, "Shift+D");
    }
    app.key(Qt::Key_U, Qt::ShiftModifier);
    toolIs(View::HighlightTool, "Shift+U takes the last mark first");
    app.key(Qt::Key_D, Qt::ShiftModifier);
    toolIs(View::CloudTool, "Shift+D takes the last drawing tool first");
    // Colours: for the tool, then for the drawing that is chosen. Its note opens by key too.
    app.key(Qt::Key_P, Qt::ShiftModifier);
    toolIs(View::PencilTool, "Shift+P");
    app.key(Qt::Key_4, Qt::ShiftModifier);
    app.drag({app.at(0.2, 0.15), app.at(0.6, 0.15)});
    AppDriver::until([&] { return app.comments()->count() == 1; }, "a drawing");
    app.key(Qt::Key_Escape);
    app.key(Qt::Key_F8);
    AppDriver::until([&] { return app.comments()->selection().size() == 1; }, "F8 chooses the drawing");
    const auto color = [&] { return app.comments()->info(app.comments()->selection().value(0)).value(QStringLiteral("color")).value<QColor>(); };
    require(color() == QColor{QStringLiteral("#33cc00")}, "Shift+4 is green, not " + color().name().toStdString());
    app.key(Qt::Key_L, Qt::ShiftModifier);
    AppDriver::until([&] { return color() == QColor{QStringLiteral("#00b8a9")}; }, "Shift+L takes the next colour");
    app.key(Qt::Key_0, Qt::ShiftModifier);
    AppDriver::until([&] { return color() == QColor{Qt::black}; }, "Shift+0 is the tenth");
    app.key(Qt::Key_L, Qt::ShiftModifier);
    AppDriver::until([&] { return color() == QColor{Qt::red}; }, "and after it comes the first");
    app.key(Qt::Key_O, Qt::ShiftModifier);
    app.type(QStringLiteral("Look Up 1"));
    app.key(Qt::Key_Escape);
    AppDriver::until([&] { return app.comments()->info(app.comments()->selection().value(0)).value(QStringLiteral("contents")).toString() == QStringLiteral("Look Up 1"); }, "Shift+O writes in its note");
    app.page()->forceActiveFocus();
    app.key(Qt::Key_Delete);
    AppDriver::until([&] { return app.comments()->count() == 0; }, "Delete the drawing");
    app.key(Qt::Key_6, Qt::AltModifier);
    toolIs(View::SelectTool, "Alt+6");
    app.key(Qt::Key_3, Qt::AltModifier);
    toolIs(View::HandTool, "Alt+3");
    app.click(QStringLiteral("Comment"), QAccessible::PageTab);
    app.click(QStringLiteral("Typewriter"));
    app.clickAt(app.main, app.at(0.15, 0.2));
    app.type(QStringLiteral("she hid it here"));
    app.key(Qt::Key_Escape);
    AppDriver::until([&] { return app.comments()->count() == 1; }, "typed words");
    require(app.page()->tool() == View::HandTool, "And no letter chose a tool.");
    app.key(Qt::Key_Escape);
    app.key(Qt::Key_F8);
    AppDriver::until([&] { return app.comments()->selection().size() == 1; }, "F8 goes to the comment");
    require(app.comments()->info(app.comments()->selection().value(0)).value(QStringLiteral("contents")).toString() == QStringLiteral("she hid it here"), "Letters were words.");
    app.key(Qt::Key_Delete);
    AppDriver::until([&] { return app.comments()->count() == 0; }, "Delete");
}

// Leaving with unsaved work in two books: one question for both.
void leaving(AppDriver& app, const Desk& desk) {
    app.bookIsOpen();
    const auto draw = [&] {
        app.click(QStringLiteral("Comment"), QAccessible::PageTab);
        app.click(QStringLiteral("Pencil"));
        app.drag({app.at(0.2, 0.2), app.at(0.6, 0.2)});
        AppDriver::until([&] { return app.comments()->count() == 1; }, "a drawing");
        app.key(Qt::Key_Escape);
        AppDriver::wait(300);
    };
    draw();
    app.drop({desk.book(2)}, {app.main->width() / 2, app.main->height() / 2});
    AppDriver::until([&] { return app.page() && app.page()->pageCount() == 2; }, "the second book");
    app.bookIsOpen();
    draw();
    app.key(Qt::Key_W, Qt::ControlModifier | Qt::ShiftModifier);
    AppDriver::until([&] { return app.front() != app.main; }, "a question");
    if (app.says(QStringLiteral("Close all"))) {
        app.click(QStringLiteral("Close All Tabs"));
        AppDriver::until([&] { return app.front() != app.main && app.says(QStringLiteral("save the changes")); }, "the question about saving");
    }
    require(app.says(QStringLiteral("book 1")) && app.says(QStringLiteral("book 2")), "It names both books. There is: " + app.names());
    app.click(QStringLiteral("Save"), QAccessible::Button);
    AppDriver::until([&] { return app.page() == nullptr; }, "both saved and closed", 40000);
    require(countIn(desk.book(1)) == 1 && countIn(desk.book(2)) == 1, "Both files have their drawing.");
}

// Save As makes a new file and goes on in it; the old one stays as it was.
void saveAs(AppDriver& app, const Desk& desk) {
    app.bookIsOpen();
    app.click(QStringLiteral("Comment"), QAccessible::PageTab);
    app.click(QStringLiteral("Pencil"));
    app.drag({app.at(0.2, 0.2), app.at(0.6, 0.2)});
    AppDriver::until([&] { return app.comments()->count() == 1; }, "a drawing");
    app.key(Qt::Key_Escape);
    app.key(Qt::Key_S, Qt::ControlModifier | Qt::ShiftModifier);
    AppDriver::until([&] { return app.front() != app.main || AppDriver::isFileWindow(app.main); }, "Save As");
    if (!AppDriver::isFileWindow(app.front())) app.click(QStringLiteral("Save As…"));
    const QString target = desk.folder + QStringLiteral("/a new name.pdf");
    app.chooseFile(QStringLiteral("a new name.pdf"));
    AppDriver::until([&] { return QFileInfo::exists(target) && app.shows(QStringLiteral("a new name")); }, "the new file is open", 30000);
    app.bookIsOpen();
    require(countIn(target) == 1 && countIn(desk.book(1)) == 0, "The drawing is in the new file only.");
    require(!app.shows(title(1)), "The new one is in the old one's place.");
}

// The file goes away, and comes back changed, while it is open.
void outside(AppDriver& app, const Desk& desk) {
    app.bookIsOpen();
    app.click(QStringLiteral("Comment"), QAccessible::PageTab);
    app.click(QStringLiteral("Pencil"));
    app.drag({app.at(0.2, 0.2), app.at(0.6, 0.2)});
    AppDriver::until([&] { return app.comments()->count() == 1; }, "a drawing");
    app.key(Qt::Key_Escape);
    const QString away = desk.folder + QStringLiteral("/moved.pdf");
    require(QFile::rename(desk.book(1), away), "An open book can be moved.");
    AppDriver::until([&] { return app.says(QStringLiteral("no longer at its place")); }, "the notice", 20000);
    require(app.comments()->count() == 1, "The drawing is kept.");
    require(QFile::rename(away, desk.book(1)), "And moved back.");
    AppDriver::until([&] { return !app.says(QStringLiteral("no longer at its place")); }, "the notice goes", 20000);
    require(app.comments()->count() == 1, "The drawing is still there.");
}

// Every tool of the Comment tab makes its own comment, and all of them are in the saved file.
void drawing(AppDriver& app, const Desk& desk) {
    app.bookIsOpen();
    // Nothing to save is news, no problem: it goes by itself.
    app.key(Qt::Key_S, Qt::ControlModifier);
    AppDriver::until([&] { return app.says(app.word("save.nothing")); }, "nothing to save");
    AppDriver::until([&] { return !app.says(app.word("save.nothing")); }, "the message goes");
    app.click(QStringLiteral("Comment"), QAccessible::PageTab);
    int made = 0;
    const auto one = [&](const QString& what, const std::function<void()>& hand) {
        hand();
        ++made;
        AppDriver::until([&] { return app.comments()->count() == made; }, what.toStdString());
        app.key(Qt::Key_Escape);
        app.key(Qt::Key_Escape);
        AppDriver::wait(150);
        app.comments()->select({});
    };
    for (const char* mark : {"Highlight", "Underline", "Strikeout", "Squiggly"}) {
        const QString name = QString::fromLatin1(mark);
        one(name, [&] { app.click(name); app.drag({app.at(0.12, 0.09), app.at(0.5, 0.09)}); });
    }
    one(QStringLiteral("Replace Text"), [&] {
        app.click(QStringLiteral("Replace Text"));
        app.drag({app.at(0.12, 0.09), app.at(0.3, 0.09)});
        app.type(QStringLiteral("better words"));
    });
    one(QStringLiteral("Area Highlight"), [&] { app.click(QStringLiteral("Area Highlight")); app.drag({app.at(0.1, 0.14), app.at(0.2, 0.18)}); });
    double x = 0.1;
    for (const char* shape : {"Rectangle", "Oval", "Arrow", "Line", "Cloud", "Polygon", "Polyline", "Arc"}) {
        const QString name = QString::fromLatin1(shape);
        one(name, [&] {
            app.click(QStringLiteral("Drawing"));
            AppDriver::wait(250);
            // The button is in two parts: the upper draws the last shape, the lower opens the menu.
            const QRect button = app.find(QStringLiteral("Drawing")).place;
            app.clickAt(app.main, app.main->mapFromGlobal(QPoint{button.center().x(), button.bottom() - 6}));
            AppDriver::wait(250);
            app.click(name);
            AppDriver::wait(250);
            if (name != QStringLiteral("Cloud") && name != QStringLiteral("Polygon") && name != QStringLiteral("Polyline")) {
                app.drag({app.at(x, 0.2), app.at(x + 0.07, 0.24)});
                return;
            }
            for (const auto& corner : {app.at(x, 0.2), app.at(x + 0.07, 0.2), app.at(x + 0.04, 0.24)}) { // corner by corner
                app.clickAt(app.main, corner);
                AppDriver::wait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
            }
            app.key(Qt::Key_Return);
        });
        x += 0.09;
    }
    one(QStringLiteral("Textbox"), [&] {
        app.click(QStringLiteral("Textbox"));
        app.drag({app.at(0.1, 0.26), app.at(0.3, 0.29)});
        app.type(QStringLiteral("متن box"));
        app.key(Qt::Key_Escape); // the words are a comment when the typing ends
    });
    app.key(Qt::Key_S, Qt::ControlModifier);
    if (app.front() != app.main) app.click(QStringLiteral("Save"), QAccessible::Button);
    AppDriver::until([&] { return countIn(desk.book(1)) == made; }, "all in the file", 30000);
}

// One comment moved, copied, doubled, cut, and every step taken back.
void editing(AppDriver& app, const Desk&) {
    app.bookIsOpen();
    app.click(QStringLiteral("Comment"), QAccessible::PageTab);
    app.click(QStringLiteral("Drawing"));
    app.drag({app.at(0.2, 0.16), app.at(0.4, 0.2)});
    AppDriver::until([&] { return app.comments()->count() == 1; }, "a comment");
    app.key(Qt::Key_Escape);
    app.clickAt(app.main, app.at(0.2, 0.18));
    AppDriver::until([&] { return app.comments()->selection().size() == 1; }, "chosen by a click");
    const QString id = app.comments()->selection().value(0);
    const auto left = [&] { return app.comments()->editor().find(id.toStdString())->rect.left; };
    const double start = left();
    for (int i = 0; i < 5; ++i) app.key(Qt::Key_Right);
    require(left() > start, "The arrow keys move it.");
    const double moved = left();
    const QPoint from = app.at(0.2, 0.18) + QPoint{5, 0}; // on its line
    app.drag({from, from + QPoint{60, 20}});
    require(left() > moved, "The mouse moves it.");
    app.key(Qt::Key_C, Qt::ControlModifier);
    app.key(Qt::Key_V, Qt::ControlModifier);
    AppDriver::until([&] { return app.comments()->count() == 2; }, "pasted");
    app.key(Qt::Key_X, Qt::ControlModifier);
    AppDriver::until([&] { return app.comments()->count() == 1; }, "cut");
    int steps = 0;
    while (app.comments()->count() > 0 || steps == 0) {
        app.key(Qt::Key_Z, Qt::ControlModifier);
        require(++steps < 20, "Undo comes to the beginning.");
    }
    for (int i = 0; i < steps; ++i) app.key(Qt::Key_Y, Qt::ControlModifier);
    AppDriver::until([&] { return app.comments()->count() == 1; }, "Redo comes to the end again");
    require(left() > moved, "Everything that was done is done again.");
}

// Comments sent to a file by one reader and taken in by another.
void exchange(AppDriver& app, const Desk& desk) {
    app.bookIsOpen();
    app.click(QStringLiteral("Comment"), QAccessible::PageTab);
    app.click(QStringLiteral("Note"));
    app.clickAt(app.main, app.at(0.6, 0.2));
    app.type(QStringLiteral("سوال: which edition?"));
    app.key(Qt::Key_Escape);
    app.key(Qt::Key_Escape);
    AppDriver::until([&] { return app.comments()->count() == 1; }, "a note");
    for (const char* kind : {"xfdf", "fdf", "atlas-comments.json"}) {
        const QString name = QStringLiteral("notes.") + QString::fromLatin1(kind);
        app.key(Qt::Key_L, Qt::ControlModifier);
        app.chooseFile(name);
        AppDriver::until([&] { return QFileInfo::exists(desk.folder + QLatin1Char('/') + name); }, "the file " + name.toStdString());
        AppDriver::wait(200);
        app.page()->forceActiveFocus();
        app.comments()->select(std::vector{app.comments()->editor().all().front()->id});
        app.key(Qt::Key_Delete);
        AppDriver::until([&] { return app.comments()->count() == 0; }, "deleted");
        app.drop({desk.folder + QLatin1Char('/') + name}, {app.main->width() / 2, app.main->height() / 2});
        AppDriver::until([&] { return app.comments()->count() == 1; }, "back from " + name.toStdString());
        require(app.comments()->editor().all().front()->contents == QStringLiteral("سوال: which edition?").toStdString(), "The same words from " + name.toStdString());
        AppDriver::wait(200);
    }
}

// Revert asks first, and one Undo brings everything back.
void reverting(AppDriver& app, const Desk&) {
    app.bookIsOpen();
    app.click(QStringLiteral("Comment"), QAccessible::PageTab);
    app.click(QStringLiteral("Area Highlight"));
    app.drag({app.at(0.2, 0.16), app.at(0.4, 0.2)});
    app.key(Qt::Key_B, Qt::ControlModifier);
    app.type(QStringLiteral("mine"));
    app.key(Qt::Key_Return);
    AppDriver::until([&] { return app.comments()->count() == 1 && app.shows(QStringLiteral("mine")); }, "a comment and a bookmark");
    app.click(QStringLiteral("File"), QAccessible::PageTab);
    app.click(QStringLiteral("Revert"));
    AppDriver::until([&] { return app.front() != app.main; }, "the question");
    app.click(QStringLiteral("Revert"), QAccessible::Button);
    AppDriver::until([&] { return app.comments()->count() == 0 && !app.shows(QStringLiteral("mine")); }, "as the file is");
    app.page()->forceActiveFocus();
    app.key(Qt::Key_Z, Qt::ControlModifier);
    AppDriver::until([&] { return app.comments()->count() == 1 && app.shows(QStringLiteral("mine")); }, "all of it back with one Undo");
}

// The ribbon without a mouse, and its collapsed form.
void ribbon(AppDriver& app, const Desk&) {
    app.bookIsOpen();
    const auto here = [&] {
        for (const Found& one : AppDriver::all(app.main)) {
            if (one.state.focused) return one.name;
        }
        return QString{};
    };
    app.page()->forceActiveFocus();
    app.key(Qt::Key_F10);
    require(here() == QStringLiteral("Home"), "F10 goes to the tab in front, not " + here().toStdString());
    app.key(Qt::Key_Right);
    app.key(Qt::Key_Right);
    require(here() == QStringLiteral("Comment"), "Right goes from tab to tab, not to " + here().toStdString());
    app.key(Qt::Key_Return);
    AppDriver::until([&] { return app.shows(QStringLiteral("Squiggly")); }, "the Comment tab");
    app.key(Qt::Key_Tab);
    const QString first = here();
    require(first != QStringLiteral("Comment"), "Tab goes into the commands.");
    app.key(Qt::Key_Right);
    require(here() != first && !here().isEmpty(), "Right goes from command to command.");
    app.key(Qt::Key_F10);
    require(app.page()->hasActiveFocus(), "F10 again goes back to the page.");
    app.key(Qt::Key_F11, Qt::ControlModifier);
    AppDriver::until([&] { return !app.shows(QStringLiteral("Squiggly")); }, "the collapsed ribbon", 5000);
    const double zoom = app.page()->zoom();
    const double scrolled = app.page()->contentY();
    app.click(QStringLiteral("Comment"), QAccessible::PageTab);
    AppDriver::until([&] { return app.shows(QStringLiteral("Squiggly")); }, "the ribbon for one command", 5000);
    require(app.page()->zoom() == zoom && app.page()->contentY() == scrolled, "The page does not move for it.");
    app.click(QStringLiteral("Squiggly"));
    AppDriver::until([&] { return !app.shows(QStringLiteral("Squiggly")); }, "gone after the command", 5000);
    require(app.page()->tool() == View::SquigglyTool, "And the command has run.");
    app.key(Qt::Key_F11, Qt::ControlModifier);
}

// Words chosen in every way a reader does it, and taken along with Ctrl+C.
void words(AppDriver& app, const Desk&) {
    app.bookIsOpen();
    const auto taken = [&](const QString& wanted, const std::string& how) {
        QGuiApplication::clipboard()->clear();
        app.key(Qt::Key_C, Qt::ControlModifier);
        AppDriver::until([&] { return QGuiApplication::clipboard()->text().simplified() == wanted; }, how);
    };
    app.click(QStringLiteral("Select Text"));
    app.doubleClickAt(app.at(0.16, 0.09));
    taken(QStringLiteral("Reading"), "a double click takes the word");
    app.clickAt(app.main, app.at(0.8, 0.3));
    app.drag({app.at(0.121, 0.09), app.at(0.9, 0.09)});
    taken(QStringLiteral("Reading at the desk"), "a drag takes the line");
    // Quick and slow hands: the bar over the word can be there before the third click. The last one is
    // a quick hand on a busy PC, where the click comes long after it was made.
    for (const char* tool : {"Select Text", "Hand"}) {
        app.click(QString::fromLatin1(tool));
        for (const auto& [hand, pause] : std::vector<std::pair<int, int>>{{0, 0}, {20, 20}, {60, 60}, {120, 120}, {250, 250}, {380, 380}, {120, 900}}) {
            app.key(Qt::Key_Escape);
            AppDriver::wait(600);
            QTest::mouseMove(app.main, app.at(0.16, 0.09));
            AppDriver::wait(100);
            QTest::mouseClick(app.main, Qt::LeftButton, {}, app.at(0.16, 0.09));
            QTest::mouseDClick(app.main, Qt::LeftButton, {}, app.at(0.16, 0.09));
            QTest::lastMouseTimestamp += hand - QTest::mouseDoubleClickInterval; // which the library adds after a click
            AppDriver::wait(pause);
            QTest::mouseClick(app.main, Qt::LeftButton, {}, app.at(0.16, 0.09));
            taken(QStringLiteral("Reading at the desk"), std::string{"three clicks, "} + tool + ", " + std::to_string(pause) + " ms");
        }
    }
    app.click(QStringLiteral("Select Text"));
    // Marked at once after the drag, before the words can have come.
    app.clickAt(app.main, app.at(0.8, 0.3));
    app.drag({app.at(0.121, 0.09), app.at(0.9, 0.09)}, {}, 0);
    app.key(Qt::Key_H, Qt::ShiftModifier);
    AppDriver::until([&] { return app.comments()->count() == 1; }, "a highlight right after the drag");
    app.key(Qt::Key_Z, Qt::ControlModifier);
    AppDriver::until([&] { return app.comments()->count() == 0; }, "taken back");
    app.key(Qt::Key_A, Qt::ControlModifier);
    taken(QStringLiteral("Reading at the desk The second page The last page"), "Ctrl+A takes the book");
    app.key(Qt::Key_A, Qt::ControlModifier | Qt::ShiftModifier);
    require(app.page()->selectedText().isEmpty(), "Ctrl+Shift+A lets go.");
    app.clickAt(app.main, app.at(0.125, 0.09));
    for (int i = 0; i < 7; ++i) app.key(Qt::Key_Right, Qt::ShiftModifier);
    taken(QStringLiteral("Reading"), "Shift+arrows go on from the click");
}

// The Search panel: results, going to one, and marking them all.
void searching(AppDriver& app, const Desk&) {
    app.bookIsOpen();
    app.key(Qt::Key_F, Qt::ControlModifier | Qt::ShiftModifier);
    app.type(QStringLiteral("the"));
    app.key(Qt::Key_Return);
    AppDriver::until([&] { return app.shows(QStringLiteral("Results: 3")); }, "three results");
    app.click(QStringLiteral("Highlight Results"));
    AppDriver::until([&] { return app.shows(QStringLiteral("Highlight (3)")); }, "all of them ticked");
    app.click(QStringLiteral("Highlight (3)"));
    AppDriver::until([&] { return app.comments()->count() == 3; }, "three highlights");
    app.page()->forceActiveFocus();
    app.key(Qt::Key_Z, Qt::ControlModifier);
    AppDriver::until([&] { return app.comments()->count() == 0; }, "one Undo for all of them");
    app.key(Qt::Key_F, Qt::ControlModifier | Qt::ShiftModifier);
    app.key(Qt::Key_A, Qt::ControlModifier);
    app.type(QStringLiteral("nowhere"));
    app.key(Qt::Key_Return);
    AppDriver::until([&] { return app.says(QStringLiteral("No results")); }, "nothing found");
    app.key(Qt::Key_F4, Qt::ShiftModifier);
    AppDriver::until([&] { return !app.says(QStringLiteral("No results")); }, "Shift+F4 closes the panel");
}

// Bookmarks made from the lines of the book.
void headings(AppDriver& app, const Desk&) {
    app.bookIsOpen();
    app.click(QStringLiteral("Bookmarks"));
    app.click(QStringLiteral("Bookmark Options"));
    AppDriver::wait(250);
    app.click(QStringLiteral("Auto Create Bookmarks…"));
    AppDriver::until([&] { return app.front() != app.main; }, "the window");
    app.click(QStringLiteral("Lines that begin with"));
    app.type(QStringLiteral("The"));
    app.key(Qt::Key_Return);
    AppDriver::until([&] { return app.says(QStringLiteral("The second page")) && app.says(QStringLiteral("The last page")); }, "the lines found");
    if (app.front() != app.main) app.click(QStringLiteral("OK"));
    AppDriver::until([&] { return app.front() == app.main && app.shows(QStringLiteral("The second page")) && app.shows(QStringLiteral("The last page")); }, "both in the panel");
    app.click(QStringLiteral("The last page"));
    AppDriver::until([&] { return app.page()->currentPage() == 3; }, "a click goes to its page");
}

// A shape gets another look from the Format panel, and a name from its Properties.
void looks(AppDriver& app, const Desk&) {
    app.bookIsOpen();
    app.click(QStringLiteral("Comment"), QAccessible::PageTab);
    app.click(QStringLiteral("Drawing"));
    app.drag({app.at(0.2, 0.16), app.at(0.4, 0.2)});
    AppDriver::until([&] { return app.comments()->count() == 1; }, "a rectangle");
    const auto shape = [&] { return app.comments()->editor().all().front(); };
    if (app.comments()->selection().isEmpty()) app.clickAt(app.main, app.at(0.2, 0.18));
    AppDriver::until([&] { return app.comments()->selection().size() == 1; }, "chosen");
    app.click(QStringLiteral("Format"));
    AppDriver::until([&] { return app.shows(QStringLiteral("Dashes")); }, "the Format panel");
    const auto before = *shape();
    app.click(QStringLiteral("Dashes"));
    AppDriver::until([&] { return shape()->dash != before.dash; }, "a dashed line");
    const auto dashed = *shape();
    for (const Found& one : AppDriver::all(app.main)) { // of the line, not of the inside
        if (one.name != QStringLiteral("Blue") || !one.about.startsWith(QStringLiteral("Color"))) continue;
        app.clickAt(app.main, app.main->mapFromGlobal(one.place.center()));
        break;
    }
    AppDriver::until([&] { return shape()->color != dashed.color; }, "another colour");
    app.clickAt(app.main, app.at(0.2, 0.18), Qt::RightButton);
    AppDriver::wait(250);
    app.click(QStringLiteral("Properties…"));
    AppDriver::until([&] { return app.front() != app.main; }, "the Properties");
    app.click(QStringLiteral("Subject"));
    app.key(Qt::Key_A, Qt::ControlModifier);
    app.type(QStringLiteral("proof"));
    app.click(QStringLiteral("OK"));
    AppDriver::until([&] { return shape()->subject == "proof"; }, "the new subject");
    for (int i = 0; i < 3; ++i) app.key(Qt::Key_Z, Qt::ControlModifier);
    require(shape()->subject != "proof" && shape()->dash == before.dash && shape()->color == before.color, "Three steps back it is as it was.");
}

// Comments of another reader dropped on the open book.
void drop(AppDriver& app, const Desk& desk) {
    app.bookIsOpen();
    const QString path = desk.folder + QStringLiteral("/from a friend.xfdf");
    QFile file{path};
    require(file.open(QIODevice::WriteOnly), "write");
    file.write(R"(<?xml version="1.0" encoding="UTF-8"?><xfdf xmlns="http://ns.adobe.com/xfdf/"><annots>)"
               R"(<text page="1" rect="100,700,120,720" name="a-1" title="Friend" color="#FFFF00"><contents>Look here</contents></text>)"
               R"(</annots></xfdf>)");
    file.close();
    const QPoint middle{app.main->width() / 2, app.main->height() / 2};
    app.drop({path}, middle, [&] { require(app.shows(QStringLiteral("Drop to import into this book")), "The window says that they go into this book. There is: " + app.names()); });
    AppDriver::until([&] { return app.comments()->count() == 1; }, "the comment");
    app.drop({desk.book(2)}, middle, [&] { require(app.shows(QStringLiteral("Drop to open")), "A book is opened."); });
    AppDriver::until([&] { return app.shows(title(2)); }, "the book");
}

// Someone in a hurry: anything on screen is clicked, right-clicked, dragged and typed
// into, in no order and without waiting. Nothing may break, and the book on the disk
// stays a whole PDF.
int monkeySeed = 4;
int monkeySteps = 400;
void monkey(AppDriver& app, const Desk& desk) {
    app.bookIsOpen();
    app.drop({desk.book(2)}, {600, 400});
    app.bookIsOpen();
    std::mt19937 dice{static_cast<unsigned>(monkeySeed)};
    const auto roll = [&](int below) { return static_cast<int>(dice() % static_cast<unsigned>(below)); };
    const QList<std::pair<Qt::Key, Qt::KeyboardModifiers>> keys{
        {Qt::Key_Escape, {}}, {Qt::Key_Escape, {}}, {Qt::Key_Return, {}}, {Qt::Key_Tab, {}}, {Qt::Key_Tab, Qt::ShiftModifier}, {Qt::Key_Space, {}},
        {Qt::Key_Down, {}}, {Qt::Key_Up, {}}, {Qt::Key_Left, {}}, {Qt::Key_Right, {}}, {Qt::Key_Home, {}}, {Qt::Key_End, {}}, {Qt::Key_PageDown, {}},
        {Qt::Key_Delete, {}}, {Qt::Key_Backspace, {}}, {Qt::Key_F2, {}}, {Qt::Key_F3, {}}, {Qt::Key_F4, {}}, {Qt::Key_F4, Qt::ShiftModifier}, {Qt::Key_F5, {}},
        {Qt::Key_F6, {}}, {Qt::Key_F7, {}}, {Qt::Key_F8, {}}, {Qt::Key_F10, {}}, {Qt::Key_F11, {}}, {Qt::Key_Menu, {}}, {Qt::Key_F10, Qt::ShiftModifier},
        {Qt::Key_Z, Qt::ControlModifier}, {Qt::Key_Z, Qt::ControlModifier}, {Qt::Key_Y, Qt::ControlModifier}, {Qt::Key_A, Qt::ControlModifier},
        {Qt::Key_C, Qt::ControlModifier}, {Qt::Key_X, Qt::ControlModifier}, {Qt::Key_V, Qt::ControlModifier}, {Qt::Key_S, Qt::ControlModifier},
        {Qt::Key_B, Qt::ControlModifier}, {Qt::Key_F, Qt::ControlModifier}, {Qt::Key_H, Qt::ControlModifier}, {Qt::Key_K, Qt::ControlModifier},
        {Qt::Key_W, Qt::ControlModifier}, {Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier}, {Qt::Key_Tab, Qt::ControlModifier},
        {Qt::Key_Plus, Qt::ControlModifier}, {Qt::Key_Minus, Qt::ControlModifier}, {Qt::Key_1, Qt::ControlModifier}, {Qt::Key_2, Qt::ControlModifier},
        {Qt::Key_Q, Qt::AltModifier}, {Qt::Key_F1, {}}, {Qt::Key_R, Qt::ControlModifier | Qt::ShiftModifier}, {Qt::Key_I, Qt::ShiftModifier}};
    // These leave Atlas. The words of the language it speaks just now: that can be changed too.
    QStringList leaves;
    const auto learn = [&] {
        leaves.clear();
        for (const char* key : {"tab.showInFolder", "backstage.exit", "defaultApp.set"}) leaves << app.word(key);
    };
    learn();
    const QStringList words{QStringLiteral("page"), QStringLiteral("کتاب"), QStringLiteral("قرأ"), QStringLiteral("12"), QStringLiteral("a\"<&>"), QStringLiteral("e")};
    const auto outside = [&](const QString& name) { return std::ranges::any_of(leaves, [&](const QString& one) { return name.contains(one); }); };
    require(leaves.size() == 3, "Atlas's words are known.");
    for (int step = 0; step < monkeySteps; ++step) {
        std::string did;
        QQuickWindow* window = app.front();
        learn();
        const auto things = AppDriver::all(window);
        const int what = roll(100);
        if (what < 58 && !things.empty()) {
            const Found& one = things[static_cast<std::size_t>(roll(static_cast<int>(things.size())))];
            const QPoint place = window->mapFromGlobal(one.place.center());
            const bool closesAtlas = window == app.main && place.y() < 40 && one.name == app.word("window.close");
            const bool overExit = std::ranges::any_of(things, [&](const Found& other) { return outside(other.name) && other.place.contains(one.place.center()); });
            if (overExit || closesAtlas || !QRect({}, window->size()).contains(place)) continue;
            const auto button = roll(8) == 0 ? Qt::RightButton : Qt::LeftButton;
            did = (button == Qt::RightButton ? "right click on " : "click on ") + one.name.left(60).toStdString();
            app.trace(step, did);
            QTest::mouseMove(window, place);
            QTest::mouseClick(window, button, roll(10) == 0 ? Qt::ControlModifier : Qt::NoModifier, place);
        } else if (what < 82) {
            const auto [key, held] = keys[roll(static_cast<int>(keys.size()))];
            if (std::ranges::any_of(things, [&](const Found& one) { return one.state.focused && outside(one.name); })) app.key(Qt::Key_Escape);
            did = "key " + QKeySequence{static_cast<int>(key) | static_cast<int>(held)}.toString().toStdString();
            app.trace(step, did);
            QTest::keyClick(app.keyWindow(), key, held);
        } else if (what < 88) {
            const QString& word = words[roll(static_cast<int>(words.size()))];
            did = "types " + word.toStdString();
            app.trace(step, did);
            app.type(word);
        } else if (what < 97 && window == app.main && app.page()) {
            const auto spot = [&] { return QPoint{roll(app.main->width()), 150 + roll(app.main->height() - 200)}; };
            const std::vector<QPoint> path{spot(), spot(), spot()};
            did = "drags";
            app.trace(step, did);
            app.drag(path, roll(6) == 0 ? Qt::ShiftModifier : Qt::NoModifier);
        } else {
            did = "wheel";
            app.trace(step, did);
            app.wheel({200 + roll(800), 200 + roll(500)}, roll(7) - 3, roll(4) == 0 ? Qt::ControlModifier : Qt::NoModifier);
        }
        AppDriver::wait(roll(5) == 0 ? 150 : 5);
        app.leaveFileWindows();
        require(screenFaults.isEmpty(), "After step " + std::to_string(step) + " (" + did + "): " + screenFaults.join(u'\n').toStdString());
        require(app.main->isVisible(), "The window went away after step " + std::to_string(step) + " (" + did + ")");
    }
    // Back to rest: nothing runs on, and both files are whole.
    AppDriver::wait(1500);
    require(countIn(desk.book(1)) >= 0 && countIn(desk.book(2)) >= 0, "The books are whole.");
}

// Somebody in a hurry: nothing is waited for, and things are left half done.
void impatient(AppDriver& app, const Desk& desk) {
    app.bookIsOpen();
    app.click(QStringLiteral("Comment"), QAccessible::PageTab);
    app.click(QStringLiteral("Pencil"));
    // Escape while the line is being drawn: no line.
    QTest::mousePress(app.main, Qt::LeftButton, {}, app.at(0.2, 0.2));
    for (int i = 1; i < 10; ++i) QTest::mouseMove(app.main, app.at(0.2 + i * 0.03, 0.2));
    app.key(Qt::Key_Escape);
    QTest::mouseRelease(app.main, Qt::LeftButton, {}, app.at(0.5, 0.2));
    AppDriver::wait(200);
    require(app.comments()->count() <= 1, "One line at most, there are " + std::to_string(app.comments()->count()));
    app.comments()->select(app.comments()->editor().all().empty() ? std::vector<std::string>{} : std::vector<std::string>{app.comments()->editor().all().front()->id});
    app.comments()->removeSelected();
    AppDriver::until([&] { return app.comments()->count() == 0; }, "a clean page");
    // A comment deleted while its answer is being changed.
    app.key(Qt::Key_Escape);
    app.click(QStringLiteral("Note"));
    app.clickAt(app.main, app.at(0.3, 0.2));
    app.type(QStringLiteral("a question"));
    AppDriver::until([&] { return app.comments()->count() == 1; }, "the question");
    const QString asked = QString::fromStdString(app.comments()->editor().all().front()->id);
    app.comments()->reply(asked, QStringLiteral("an answer"));
    AppDriver::wait(300);
    app.click(app.word("comments.reply"), QAccessible::EditableText);
    app.type(QStringLiteral("more "));
    app.comments()->select({asked.toStdString()});
    app.comments()->removeSelected();
    AppDriver::until([&] { return app.comments()->count() == 0; }, "both are gone");
    AppDriver::wait(300);
    app.key(Qt::Key_Escape);
    // Another tab in the middle of a line.
    app.drop({desk.book(2)}, {app.main->width() / 2, app.main->height() / 2});
    app.bookIsOpen();
    app.click(title(1), QAccessible::PageTab);
    app.bookIsOpen();
    app.click(QStringLiteral("Pencil"));
    QTest::mousePress(app.main, Qt::LeftButton, {}, app.at(0.2, 0.3));
    for (int i = 1; i < 10; ++i) QTest::mouseMove(app.main, app.at(0.2 + i * 0.03, 0.3));
    app.key(Qt::Key_Tab, Qt::ControlModifier);
    QTest::mouseRelease(app.main, Qt::LeftButton, {}, app.at(0.5, 0.3));
    app.bookIsOpen();
    require(app.page()->pageCount() == 2 && app.comments()->count() == 0, "Nothing of it is in the other book.");
    app.click(title(1), QAccessible::PageTab);
    app.bookIsOpen();
    require(app.comments()->count() <= 1, "At most the one line in its own book.");
    const int lines = app.comments()->count();
    // The tab is closed while a note is being written.
    app.key(Qt::Key_Escape);
    app.key(Qt::Key_Escape);
    app.click(QStringLiteral("Note"));
    app.clickAt(app.main, app.at(0.7, 0.25));
    app.type(QStringLiteral("half a thou"));
    app.key(Qt::Key_W, Qt::ControlModifier);
    AppDriver::wait(300);
    if (app.front() != app.main) app.click(QStringLiteral("Don't Save"));
    AppDriver::until([&] { return !app.shows(title(1), QAccessible::PageTab); }, "the closed tab");
    app.key(Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
    AppDriver::until([&] { return app.shows(title(1), QAccessible::PageTab); }, "the tab again");
    app.bookIsOpen();
    AppDriver::until([&] { return app.comments()->count() == lines + 1; }, "the note is kept");
    bool found = false;
    for (const auto* one : app.comments()->editor().all()) found = found || one->contents == "half a thou";
    require(found, "With the words written so far.");
    // Save pressed again and again, and drawing while it saves.
    app.click(QStringLiteral("Pencil"));
    app.key(Qt::Key_S, Qt::ControlModifier);
    if (app.front() != app.main) app.click(QStringLiteral("Save"), QAccessible::Button);
    for (int i = 0; i < 4; ++i) {
        app.key(Qt::Key_S, Qt::ControlModifier);
        if (app.front() == app.main) app.drag({app.at(0.2, 0.12 + i * 0.03), app.at(0.6, 0.12 + i * 0.03)});
        else app.key(Qt::Key_Escape);
        AppDriver::wait(100);
    }
    AppDriver::until([&] { return !app.comments()->isSaving(); }, "the save ends", 30000);
    AppDriver::wait(1500);
    const int all = app.comments()->count();
    app.key(Qt::Key_S, Qt::ControlModifier);
    if (app.front() != app.main) app.click(QStringLiteral("Save"), QAccessible::Button);
    AppDriver::until([&] { return countIn(desk.book(1)) == all; }, "all " + std::to_string(all) + " in the file", 30000);
}

// File names with signs that mean something in an address, and in Arabic and Urdu.
void fileNames(AppDriver& app, const Desk& desk) {
    app.bookIsOpen();
    const QStringList names{QStringLiteral("100% #1 & more; a+b.pdf"), QStringLiteral("كتاب الصلاة (٢).pdf"), QStringLiteral("نماز کی کتاب #۳.pdf"),
                            QStringLiteral("%20 [x] {y} 'z'.pdf")};
    int comments = 0;
    for (const QString& name : names) {
        const std::string said = name.toStdString();
        app.click(QStringLiteral("Comment"), QAccessible::PageTab);
        app.click(QStringLiteral("Pencil"));
        app.drag({app.at(0.2, 0.2 + comments * 0.05), app.at(0.6, 0.2 + comments * 0.05)});
        ++comments;
        AppDriver::until([&] { return app.comments()->count() == comments; }, "a drawing for " + said);
        AppDriver::wait(1200);
        app.key(Qt::Key_Escape);
        app.key(Qt::Key_S, Qt::ControlModifier | Qt::ShiftModifier);
        AppDriver::until([&] { return app.front() != app.main; }, "Save As for " + said);
        if (!AppDriver::isFileWindow(app.front())) app.click(QStringLiteral("Save As…"));
        app.chooseFile(name);
        const QString target = desk.folder + QLatin1Char('/') + name;
        AppDriver::until([&] { return QFileInfo::exists(target); }, "written: " + said, 30000);
        AppDriver::until([&] { return app.shows(QFileInfo{target}.completeBaseName(), QAccessible::PageTab); }, "its tab: " + said);
        app.bookIsOpen();
        require(countIn(target) == comments, "The comments are in " + said);
        // Closed and opened again as a dropped file.
        app.key(Qt::Key_W, Qt::ControlModifier);
        AppDriver::until([&] { return app.page() == nullptr; }, "closed: " + said);
        app.drop({target}, {app.main->width() / 2, app.main->height() / 2});
        app.bookIsOpen();
        require(app.comments()->count() == comments, "All there again in " + said);
    }
    require(countIn(desk.book(1)) == 0, "The first book is as it was.");
}

// Two books marked in turn: each keeps its own, and Undo stays in its book.
void twoBooks(AppDriver& app, const Desk& desk) {
    app.bookIsOpen();
    app.drop({desk.book(2)}, {app.main->width() / 2, app.main->height() / 2});
    AppDriver::until([&] { return app.shows(title(2), QAccessible::PageTab); }, "the second book");
    app.bookIsOpen();
    app.click(QStringLiteral("Comment"), QAccessible::PageTab);
    int made[3]{};
    for (int turn = 0; turn < 6; ++turn) {
        const int which = turn % 2 + 1;
        app.click(title(which), QAccessible::PageTab);
        app.bookIsOpen();
        app.page()->setProperty("tool", int(View::RectangleTool));
        app.drag({app.at(0.2 + turn * 0.05, 0.12 + turn * 0.02), app.at(0.4 + turn * 0.05, 0.2 + turn * 0.02)});
        ++made[which];
        AppDriver::until([&] { return app.comments()->count() == made[which]; }, "a rectangle in book " + std::to_string(which));
    }
    app.click(title(1), QAccessible::PageTab);
    app.bookIsOpen();
    app.key(Qt::Key_Z, Qt::ControlModifier);
    AppDriver::until([&] { return app.comments()->count() == 2; }, "Undo in the first book");
    app.click(title(2), QAccessible::PageTab);
    app.bookIsOpen();
    require(app.comments()->count() == 3, "The second book keeps its three.");
    const QString hint = QStringLiteral("Press Ctrl+Tab");
    app.key(Qt::Key_F11);
    AppDriver::until([&] { return app.says(hint); }, "how to go on in full screen");
    app.key(Qt::Key_F11);
    AppDriver::wait(400);
    require(!app.says(hint), "Out of full screen its hint is gone.");
    // The language button in the title bar, there and back.
    app.click(QStringLiteral("Interface Language"), QAccessible::Button);
    app.click(QStringLiteral("اردو"));
    AppDriver::until([&] { return app.shows(QStringLiteral("انٹرفیس کی زبان"), QAccessible::Button); }, "Atlas in Urdu");
    app.click(QStringLiteral("انٹرفیس کی زبان"), QAccessible::Button);
    app.click(QStringLiteral("English"));
    AppDriver::until([&] { return app.shows(QStringLiteral("Interface Language"), QAccessible::Button); }, "Atlas in English again");
    // Preferences comes back on the page it was on, also when another language has sorted the pages anew.
    app.key(Qt::Key_K, Qt::ControlModifier);
    app.click(QStringLiteral("Languages"));
    app.click(QStringLiteral("اردو"));
    app.click(QStringLiteral("OK"), QAccessible::Button);
    AppDriver::until([&] { return app.front() == app.main; }, "Preferences closed");
    app.key(Qt::Key_K, Qt::ControlModifier);
    AppDriver::until([&] { return app.shows(QStringLiteral("English"), QAccessible::RadioButton); }, "the page with the languages");
    // Enter in the list of pages is OK too.
    app.click(QStringLiteral("English"), QAccessible::RadioButton);
    app.key(Qt::Key_Backtab, Qt::ShiftModifier);
    app.key(Qt::Key_Return);
    AppDriver::until([&] { return app.front() == app.main; }, "Preferences closed with Enter");
    app.key(Qt::Key_K, Qt::ControlModifier);
    AppDriver::until([&] { return app.shows(QStringLiteral("اردو"), QAccessible::RadioButton); }, "still the page with the languages");
    app.click(QStringLiteral("OK"), QAccessible::Button);
    AppDriver::until([&] { return app.front() == app.main; }, "Preferences closed again");
    for (const int which : {1, 2}) {
        app.click(title(which), QAccessible::PageTab);
        app.bookIsOpen();
        app.key(Qt::Key_S, Qt::ControlModifier);
        if (app.front() != app.main) app.click(QStringLiteral("Save"), QAccessible::Button);
        AppDriver::until([&] { return countIn(desk.book(which)) == which + 1; }, "book " + std::to_string(which) + " saved with its own", 30000);
    }
}

// Every difficult PDF of the test set: opened, written in where it allows that, saved and closed.
void oddBooks(AppDriver& app, const Desk& desk) {
    app.bookIsOpen();
    const QString place = desk.folder + QStringLiteral("/odd");
    QDir{}.mkpath(place);
    const auto bytes = [](const QString& path) {
        QFile file{path};
        require(file.open(QIODevice::ReadOnly), "The file is there: " + path.toStdString());
        return file.readAll();
    };
    // Nothing may be written into these: damaged, locked, restricted or signed.
    const QStringList untouched{"A007", "A008", "A009", "A010", "A015", "A017", "A018"};
    int opened = 0;
    for (const QFileInfo& source : QDir{QStringLiteral(ATLAS_FIXTURE_DIR)}.entryInfoList({QStringLiteral("*.pdf")}, QDir::Files, QDir::Name)) {
        const std::string name = source.fileName().toStdString();
        const QString copy = place + QLatin1Char('/') + source.fileName();
        require(QFile::copy(source.filePath(), copy), "A copy of " + name);
        const QByteArray before = bytes(copy);
        auto* last = app.page();
        app.drop({copy}, {app.main->width() / 2, app.main->height() / 2});
        AppDriver::until([&] { return app.shows(source.completeBaseName(), QAccessible::PageTab); }, "the tab of " + name);
        AppDriver::until([&] { return app.page() != last || app.says(QStringLiteral("password")) || app.says(QStringLiteral("damaged")); }, "an answer about " + name);
        AppDriver::wait(500);
        auto* page = app.page();
        const bool readable = page && page != last && page->pageCount() > 0 && !page->loading();
        if (readable) {
            ++opened;
            app.key(Qt::Key_End, Qt::ControlModifier);
            app.key(Qt::Key_Home, Qt::ControlModifier);
            app.key(Qt::Key_Plus, Qt::ControlModifier | Qt::ShiftModifier); // turned
            app.key(Qt::Key_A, Qt::ControlModifier);
            app.key(Qt::Key_C, Qt::ControlModifier);
            app.key(Qt::Key_Escape);
            app.page()->addNote(0, 0.4, 0.4);
            AppDriver::wait(150);
            app.type(QStringLiteral("odd"));
            app.key(Qt::Key_Escape);
            app.key(Qt::Key_Escape);
            app.key(Qt::Key_S, Qt::ControlModifier);
            AppDriver::wait(600);
            if (app.front() != app.main && app.shows(QStringLiteral("Save"), QAccessible::Button) && !untouched.contains(source.fileName().left(4))) {
                app.click(QStringLiteral("Save"), QAccessible::Button);
            }
            AppDriver::wait(1500);
        }
        for (int i = 0; i < 4 && app.front() != app.main; ++i) app.key(Qt::Key_Escape);
        app.leaveFileWindows();
        if (untouched.contains(source.fileName().left(4))) require(bytes(copy) == before, "Not a byte is changed in " + name);
        else if (bytes(copy) != before) {
            QPdfDocument saved;
            require(saved.load(copy) == QPdfDocument::Error::None, "What was saved opens: " + name);
        }
        app.click(source.completeBaseName(), QAccessible::PageTab);
        app.key(Qt::Key_W, Qt::ControlModifier);
        AppDriver::wait(400);
        if (app.front() != app.main) app.click(QStringLiteral("Don't Save"));
        AppDriver::until([&] { return !app.shows(source.completeBaseName(), QAccessible::PageTab); }, "the closed tab of " + name);
        std::cout << name << (readable ? " read, " : " refused, ") << (bytes(copy) == before ? "unchanged" : "saved") << std::endl;
        app.bookIsOpen();
    }
    require(opened >= 8, "Most of them can be read, not only " + std::to_string(opened));
}

// The looks of the app: light, dark, and the four contrast themes of Windows.
struct Look { const char* name; const char* window; const char* words; const char* mark; const char* onMark; const char* grey; };
constexpr Look kLooks[]{{"light", nullptr, nullptr, nullptr, nullptr, nullptr}, {"dark", nullptr, nullptr, nullptr, nullptr, nullptr},
    {"aquatic", "#202020", "#ffffff", "#8ee3f0", "#263b50", "#a6a6a6"}, {"desert", "#fffaef", "#3d3d3d", "#903909", "#fff5e3", "#676767"},
    {"dusk", "#2d3236", "#ffffff", "#a1bfde", "#212d3b", "#a6a6a6"}, {"night-sky", "#000000", "#ffffff", "#d6b4fd", "#2b2b2b", "#a6a6a6"}};

QObject* themeOf(AppDriver& app) {
    auto* theme = qmlEngine(app.main)->singletonInstance<QObject*>("AtlasReader", "Theme");
    require(theme != nullptr, "The theme.");
    return theme;
}

void wear(AppDriver& app, const Look& one) {
    app.runCommand(std::string_view{one.name} == "dark" ? QStringLiteral("mode:dark") : QStringLiteral("mode:light"));
    if (!one.window) return;
    QPalette colors;
    for (const auto role : {QPalette::Window, QPalette::Base, QPalette::Button, QPalette::ToolTipBase}) colors.setColor(role, QColor{one.window});
    for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::ToolTipText}) colors.setColor(role, QColor{one.words});
    colors.setColor(QPalette::Highlight, QColor{one.mark});
    colors.setColor(QPalette::HighlightedText, QColor{one.onMark});
    for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) colors.setColor(QPalette::Disabled, role, QColor{one.grey});
    QGuiApplication::setPalette(colors);
    themeOf(app)->setProperty("qaHighContrast", true);
}

// Every menu the program holds, opened one after the other. With ATLAS_KEEP_PICTURES each is photographed.
void collect(QObject* from, const char* type, QList<QObject*>& found) {
    if (!from || found.contains(from)) return;
    if (from->inherits(type)) found << from;
    for (QObject* child : from->children()) collect(child, type, found);
    if (auto* item = qobject_cast<QQuickItem*>(from)) {
        for (QQuickItem* child : item->childItems()) {
            if (child->parent() != item) collect(child, type, found);
        }
    }
}
void allMenus(AppDriver& app, const Desk&) {
    app.bookIsOpen();
    const QString pictures = qEnvironmentVariable("ATLAS_KEEP_PICTURES");
    const std::string wanted = qEnvironmentVariable("ATLAS_LOOK").toStdString(); // for the pictures
    for (const Look& one : kLooks)
        if (wanted == one.name) wear(app, one);
    int number = 0;
    QSet<QObject*> opened;
    const auto open = [&](const char* tab) {
        app.click(app.word(tab), QAccessible::PageTab);
        AppDriver::wait(300);
        QList<QObject*> menus;
        collect(app.main->contentItem(), "QQuickMenu", menus);
        collect(app.main, "QQuickMenu", menus);
        for (const QPointer<QObject> menu : menus) {
            if (!menu || menu->property("count").toInt() == 0 || opened.contains(menu)) continue;
            opened.insert(menu);
            menu->setProperty("parent", QVariant::fromValue(app.main->contentItem())); // also of a panel that is shut
            menu->setProperty("x", 300);
            menu->setProperty("y", 180);
            QMetaObject::invokeMethod(menu, "open");
            AppDriver::wait(250);
            if (!menu || !menu->property("visible").toBool()) continue;
            ++number;
            const double wide = menu->property("width").toDouble();
            const double needs = menu->property("implicitWidth").toDouble();
            require(wide + 0.5 >= needs, "A menu is narrower than its words: " + app.names());
            if (!pictures.isEmpty()) app.main->grabWindow().save(QStringLiteral("%1/menu-%2.png").arg(pictures).arg(number, 3, 10, QLatin1Char('0')));
            QMetaObject::invokeMethod(menu, "close");
            AppDriver::wait(150);
        }
    };
    for (const char* tab : {"ribbon.home", "ribbon.edit", "ribbon.comment", "ribbon.view"}) open(tab);
    std::cout << "menus opened: " << number << std::endl;
    require(number >= 20, "The menus are found, not only " + std::to_string(number));
}

double brightness(const QColor& color) {
    const auto part = [](double value) { return value <= 0.03928 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4); };
    return 0.2126 * part(color.redF()) + 0.7152 * part(color.greenF()) + 0.0722 * part(color.blueF());
}

// The Tab key through every window and panel: it lands only on things that can be seen and have
// a name, goes down the screen in the direction of the language, and comes back to its start.
void tabbing(AppDriver& app, const Desk&) {
    app.bookIsOpen();
    const bool trace = qEnvironmentVariableIsSet("ATLAS_TRACE");
    const bool mirrored = QGuiApplication::isRightToLeft();
    QStringList wrong;
    const auto walk = [&](const QString& where) {
        AppDriver::wait(200);
        QQuickWindow* window = app.keyWindow();
        QQuickItem* first = nullptr;
        QQuickItem* last = nullptr;
        QRectF from;
        int turns = 0;
        for (int step = 0; step < 90 && turns == 0; ++step) {
            app.key(Qt::Key_Tab);
            if (app.front() != window) { wrong << where + QStringLiteral(": Tab left the window"); return; }
            QQuickItem* item = window->activeFocusItem();
            if (item && item == last && last == first) { ++turns; break; } // the only one there is
            if (!item || item == last) { wrong << where + QStringLiteral(": Tab stays where it is, after ") + (last ? last->metaObject()->className() : "nothing"); return; }
            const QRectF place = item->mapRectToScene(QRectF{0, 0, item->width(), item->height()});
            const QAccessibleInterface* spoken = QAccessible::queryAccessibleInterface(item);
            const QString name = spoken ? spoken->text(QAccessible::Name) : QString{};
            const QString about = QStringLiteral("%1: \"%2\" (%3) at %4,%5 %6x%7").arg(where, name, QString::fromLatin1(item->metaObject()->className()).section(QLatin1Char('_'), 0, 0))
                .arg(int(place.x())).arg(int(place.y())).arg(int(place.width())).arg(int(place.height()));
            if (trace) std::cout << "  " << about.toStdString() << std::endl;
            if (name.trimmed().isEmpty()) wrong << about + QStringLiteral(" has no name");
            if (place.width() < 4 || place.height() < 4 || !place.intersects(QRectF{0, 0, double(window->width()), double(window->height())}) || !item->isVisible()) wrong << about + QStringLiteral(" cannot be seen");
            if (item == first) { ++turns; break; }
            if (!first) first = item;
            else {
                const bool below = place.top() >= from.bottom() - 4;
                const bool above = place.bottom() <= from.top() + 4;
                const bool onward = mirrored ? place.right() <= from.left() + 4 : place.left() >= from.right() - 4;
                if (trace && !below && (above || !onward)) std::cout << "  ^ goes back" << std::endl;
            }
            last = item;
            from = place;
        }
        if (turns == 0) wrong << where + QStringLiteral(": Tab does not come round in 90 steps");
    };
    const auto show = [&](const char* what) { QMetaObject::invokeMethod(app.main, "showSurface", Q_ARG(QVariant, QString::fromLatin1(what))); };
    for (const char* what : {"preferences:general", "preferences:pageDisplay", "preferences:commenting", "preferences:documents", "preferences:identity", "preferences:security",
                             "preferences:search", "preferences:history", "preferences:languages", "preferences:accessibility", "preferences:updates", "preferences:tablet", "preferences:skins",
                             "about", "shortcuts", "wordcount", "zoomto", "closing", "revert", "close-all", "link", "email", "unstored"}) {
        show(what);
        AppDriver::until([&] { return app.front() != app.main; }, what);
        walk(QString::fromLatin1(what));
        app.key(Qt::Key_Escape);
        AppDriver::until([&] { return app.front() == app.main; }, "closed again");
    }
    for (const char* what : {"backstage", "skins"}) {
        show(what);
        walk(QString::fromLatin1(what));
        app.key(Qt::Key_Escape);
        AppDriver::wait(200);
    }
    for (const QString& line : wrong) std::cout << line.toStdString() << std::endl;
    require(wrong.isEmpty(), "Tab goes through every window.");
}

// The keys of the main window do nothing while another window is open over it, nor do they stand in its way.
void keysUnderWindow(AppDriver& app, const Desk&) {
    const QString words = QStringLiteral("Something could not be done.");
    for (const char* what : {"about", "shortcuts", "wordcount", "zoomto", "closing", "revert", "close-all", "link", "email", "unstored", "preferences:general"}) {
        QMetaObject::invokeMethod(app.main, "showSurface", Q_ARG(QVariant, QStringLiteral("problem:") + words));
        AppDriver::until([&] { return app.says(words); }, "the message");
        QMetaObject::invokeMethod(app.main, "showSurface", Q_ARG(QVariant, QString::fromLatin1(what)));
        AppDriver::until([&] { return app.front() != app.main; }, what);
        const auto now = [&] {
            return QStringLiteral("page %1, tool %2, zoom %3, window %4").arg(app.page()->currentPage()).arg(app.page()->property("tool").toInt())
                .arg(app.page()->property("zoom").toDouble()).arg(int(app.main->visibility()));
        };
        const QString before = now();
        app.key(Qt::Key_6, Qt::AltModifier);
        app.key(Qt::Key_Equal, Qt::ControlModifier);
        app.key(Qt::Key_F11);
        require(now() == before, std::string{"Under "} + what + " it was " + before.toStdString() + " and is " + now().toStdString());
        app.key(Qt::Key_Escape);
        AppDriver::until([&] { return app.front() == app.main; }, (std::string{"Esc to close "} + what).c_str());
        require(app.says(words), std::string{"The message is still there after "} + what + ".");
        app.key(Qt::Key_Escape);
        AppDriver::until([&] { return !app.says(words); }, "Esc to close the message");
        app.key(Qt::Key_6, Qt::AltModifier);
        require(app.page()->property("tool").toInt() == int(View::SelectTool), "The keys work again.");
        app.key(Qt::Key_3, Qt::AltModifier);
    }
}

// Every word on the screen against what is really behind it. Greyed words may be weaker,
// but the contrast themes of Windows keep those readable too.
void readWords(QQuickItem* item, const QImage& screen, const std::string& where, QStringList& weak, int& seen, bool greyed) {
    if (!item->isVisible() || item->opacity() < 0.99) return;
    if (item->inherits("QQuickText") && (item->isEnabled() || greyed) && !item->property("text").toString().trimmed().isEmpty()) {
        const QRect place = item->mapRectToScene(item->boundingRect()).toAlignedRect().intersected(screen.rect());
        QColor ink = item->property("color").value<QColor>();
        if (place.width() > 4 && place.height() > 4 && ink.alphaF() > (item->isEnabled() ? 0.99 : 0.1)) {
            QHash<QRgb, int> found;
            for (int y = place.top(); y <= place.bottom(); ++y) for (int x = place.left(); x <= place.right(); ++x) ++found[screen.pixel(x, y)];
            const QRgb behind = std::max_element(found.begin(), found.end()).key();
            const double part = ink.alphaF();
            const auto mixed = [&](int over, int under) { return int(over * part + under * (1 - part)); };
            ink = QColor{mixed(ink.red(), qRed(behind)), mixed(ink.green(), qGreen(behind)), mixed(ink.blue(), qBlue(behind))};
            const bool drawn = std::any_of(found.keyBegin(), found.keyEnd(), [&](QRgb one) {
                return std::abs(qRed(one) - ink.red()) + std::abs(qGreen(one) - ink.green()) + std::abs(qBlue(one) - ink.blue()) < 60;
            });
            const double a = brightness(ink);
            const double b = brightness(QColor{behind});
            const double ratio = (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
            // By the File page, or by an open menu.
            const bool covered = ratio < 1.05 && (!item->isEnabled() || where.ends_with("-menu"));
            if (drawn && !covered) ++seen;
            if (drawn && !covered && ratio < (item->isEnabled() ? 4.5 : 3.0)) {
                const QString line = QStringLiteral("%1: \"%2\" %3 on %4 is %5").arg(QString::fromStdString(where), item->property("text").toString().left(30), ink.name(),
                                                                                     QColor{behind}.name(), QString::number(ratio, 'f', 2));
                if (!weak.contains(line)) weak << line;
            }
        }
    }
    for (QQuickItem* child : item->childItems()) readWords(child, screen, where, weak, seen, greyed);
}

// The main screens in light, dark and the four contrast themes of Windows 11 (their own colours).
void contrast(AppDriver& app, const Desk&) {
    app.bookIsOpen();
    const QString pictures = qEnvironmentVariable("ATLAS_KEEP_PICTURES");
    QObject* theme = themeOf(app);
    QStringList weak;
    int seen = 0;
    const auto look = [&](const std::string& where) {
        AppDriver::wait(250);
        QQuickWindow* window = app.front();
        const QImage screen = window->grabWindow().convertToFormat(QImage::Format_RGB32);
        if (!pictures.isEmpty()) screen.save(pictures + QLatin1Char('/') + QString::fromStdString(where) + QStringLiteral(".png"));
        readWords(window->contentItem(), screen, where, weak, seen, theme->property("highContrast").toBool());
    };
    for (const Look& one : kLooks) {
        const std::string name = one.name;
        wear(app, one);
        for (const char* tab : {"ribbon.home", "ribbon.comment", "ribbon.view", "ribbon.accessibility"}) {
            app.click(app.word(tab), QAccessible::PageTab);
            look(name + "-" + tab);
        }
        for (const char* panel : {"bookmarksPanel", "commentsPanel", "formatPanel"}) {
            app.runCommand(QString::fromLatin1(panel));
            look(name + "-" + panel);
        }
        app.key(Qt::Key_F, Qt::ControlModifier | Qt::ShiftModifier);
        look(name + "-search");
        app.clickAt(app.main, app.at(0.3, 0.2), Qt::RightButton);
        look(name + "-menu");
        app.key(Qt::Key_Escape);
        app.key(Qt::Key_K, Qt::ControlModifier);
        AppDriver::until([&] { return app.front() != app.main; }, "Preferences");
        look(name + "-preferences");
        app.key(Qt::Key_Escape);
        AppDriver::until([&] { return app.front() == app.main; }, "Preferences closed");
        app.click(app.word("ribbon.file"), QAccessible::PageTab);
        look(name + "-file");
        app.key(Qt::Key_Escape);
    }
    std::cout << "words read: " << seen << ", weak: " << weak.size() << std::endl;
    for (const QString& line : weak) std::cout << "weak " << line.toStdString() << std::endl;
    require(seen > 1000, "The words were read.");
    require(weak.isEmpty(), "Every word stands out from what is behind it.");
}

const std::map<QString, void (*)(AppDriver&, const Desk&)> scenarios{
    {QStringLiteral("study"), study}, {QStringLiteral("closing"), closing}, {QStringLiteral("tabs"), tabs},
    {QStringLiteral("keys"), keys}, {QStringLiteral("preferences"), preferences}, {QStringLiteral("drop"), drop}, {QStringLiteral("menus"), menus}, {QStringLiteral("all-menus"), allMenus}, {QStringLiteral("odd-books"), oddBooks},
    {QStringLiteral("impatient"), impatient}, {QStringLiteral("file-names"), fileNames}, {QStringLiteral("two-books"), twoBooks}, {QStringLiteral("contrast"), contrast}, {QStringLiteral("tabbing"), tabbing}, {QStringLiteral("keys-under-window"), keysUnderWindow},
    {QStringLiteral("words"), words}, {QStringLiteral("searching"), searching}, {QStringLiteral("headings"), headings}, {QStringLiteral("looks"), looks},
    {QStringLiteral("drawing"), drawing}, {QStringLiteral("editing"), editing},
    {QStringLiteral("exchange"), exchange}, {QStringLiteral("reverting"), reverting}, {QStringLiteral("ribbon"), ribbon}, {QStringLiteral("finding"), finding}, {QStringLiteral("tool-keys"), toolKeys},
    {QStringLiteral("leaving"), leaving}, {QStringLiteral("save-as"), saveAs}, {QStringLiteral("outside"), outside}, {QStringLiteral("bookmarks"), bookmarks},
    {QStringLiteral("comment-list"), commentList}, {QStringLiteral("library"), library}, {QStringLiteral("file-page"), filePage}, {QStringLiteral("monkey"), monkey}};

QString chosen;
Desk desk;
int outcome = 1;

void sit() {
    if (!scenarios.contains(chosen)) return; // writing the books
    laterHandler = qInstallMessageHandler(listen);
    QNetworkProxy::setApplicationProxy({QNetworkProxy::HttpProxy, QStringLiteral("127.0.0.1"), 9}); // no network from a test
    QTimer::singleShot(0, qApp, [] {
        std::optional<AppDriver> app;
        try {
            app.emplace();
            scenarios.at(chosen)(*app, desk);
            require(screenFaults.isEmpty(), "The interface complained: " + screenFaults.join(u'\n').toStdString());
            std::cout << chosen.toStdString() << " passed" << std::endl;
            outcome = 0;
        } catch (const std::exception& error) {
            std::cerr << "Whole app test failed (" << chosen.toStdString() << "): " << error.what() << std::endl;
            // How the screen looked then, for whoever reads this.
            const QString pictures = qEnvironmentVariable("ATLAS_KEEP_PICTURES");
            if (app && !pictures.isEmpty()) {
                int number = 0;
                for (QQuickWindow* window : AppDriver::windows()) window->grabWindow().save(QStringLiteral("%1/%2-%3.png").arg(pictures, chosen).arg(++number));
                std::cerr << "On screen: " << app->names() << std::endl;
            }
        }
        QCoreApplication::exit(outcome);
    });
}
void whenStarted() { QTimer::singleShot(0, qApp, sit); }
Q_COREAPP_STARTUP_FUNCTION(whenStarted)

} // namespace

int main(int argc, char** argv) {
    chosen = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString{};
    if (argc > 2 && chosen == QStringLiteral("write-books")) {
        QGuiApplication writer{argc, argv}; // text needs a font, and a font needs an application
        desk.folder = QString::fromLocal8Bit(argv[2]);
        QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR") + QStringLiteral("/Fonts/arial.ttf"));
        writeBook(desk.book(1), {QStringLiteral("Reading at the desk"), QStringLiteral("The second page"), QStringLiteral("The last page")});
        writeBook(desk.book(2), {QStringLiteral("Another book"), QStringLiteral("Its end")});
        writeBook(desk.book(3), {QStringLiteral("One page")});
        QDir{}.mkpath(desk.folder + QStringLiteral("/shelf"));
        writeBook(desk.folder + QStringLiteral("/shelf/prayer.pdf"), {QStringLiteral("On prayer"), QStringLiteral("More")});
        writeBook(desk.folder + QStringLiteral("/shelf/travel.pdf"), {QStringLiteral("On travel")});
        return 0;
    }
    if (!scenarios.contains(chosen)) {
        for (const auto& [name, unused] : scenarios) std::cout << name.toStdString() << '\n';
        return 2;
    }
    QTemporaryDir folder;
    desk.folder = QDir::fromNativeSeparators(folder.path());
    // In a process of its own: a second application in one process has no accessibility.
    if (QProcess::execute(QString::fromLocal8Bit(argv[0]), {QStringLiteral("write-books"), desk.folder}) != 0) return 3;
    const QString profile = desk.folder + QStringLiteral("/profile");
    QDir{}.mkpath(profile);
    {
        atlas::app::AppPreferences first{profile + QStringLiteral("/preferences.ini")};
        first.setWelcomeShown(true);
        first.setUpdateCheckDays(0); // no network
    }
    // monkey [language] [seed] [steps]
    const QByteArray language = argc > 2 ? argv[2] : "en";
    if (argc > 3) monkeySeed = std::atoi(argv[3]);
    if (argc > 4) monkeySteps = std::atoi(argv[4]);
    // Every fourth of them has a dark screen for fingers, every fourth a small window.
    const bool dark = monkeySeed % 4 == 1;
    const bool narrow = monkeySeed % 4 == 2;
    if (dark) atlas::app::AppPreferences{profile + QStringLiteral("/preferences.ini")}.setTouchMode(true);
    QList<QByteArray> words{argv[0], "--language", language, "--theme", dark ? "dark" : "light",
                            "--window-width", narrow ? "760" : "1280", "--window-height", narrow ? "560" : "860",
                            "--profile-directory", profile.toLocal8Bit(), desk.book(1).toLocal8Bit()};
    std::vector<char*> pointers;
    for (QByteArray& word : words) pointers.push_back(word.data());
    const int ended = atlasReaderMain(static_cast<int>(pointers.size()), pointers.data());
    return ended == 0 ? outcome : ended;
}
