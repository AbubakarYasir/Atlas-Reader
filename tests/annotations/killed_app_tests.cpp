// The program is ended without warning, again and again, while comments and bookmarks are
// made, changed, deleted and saved into the PDF. What was stored must be there afterwards,
// once and as it was, and the PDF must be whole. `--rounds <n> <seed>` goes on for longer.

#include "ReaderWindow.h"

#include "app/bookmarks/BookmarkModel.h"
#include "app/document/QpdfAnnotationReader.h"

#include <QDir>
#include <QProcess>

#include <algorithm>
#include <map>
#include <random>
#include <set>

namespace {

using namespace atlas::testing;

// One book with its comments and bookmarks, opened as the app opens it.
struct Opened final {
    QString folder, pdf;
    std::filesystem::path profile;
    ReaderController controller;
    AnnotationService notesService;
    BookmarkService bookmarkService;
    AnnotationDocument notes;
    BookmarkModel bookmarks;
    QQuickWindow window;
    View* view{new View};

    explicit Opened(const QString& where)
        : folder{where}, pdf{QDir{where}.filePath(QStringLiteral("book.pdf"))}, profile{fsPath(QDir{where}.filePath(QStringLiteral("library.sqlite3")))},
          controller{fsPath(QDir{where}.filePath(QStringLiteral("profile")))}, notesService{profile}, bookmarkService{profile} {
        atlas::index::SqliteLibraryIndex{profile}.registerOpenedFile("book", fsPath(pdf));
        notes.setService(&notesService);
        bookmarks.setService(&bookmarkService);
        window.resize(600, 700);
        view->setParentItem(window.contentItem());
        view->setSize({600, 700});
        view->setController(&controller);
        view->setAnnotations(&notes);
        view->setActive(true);
        window.show();
        QObject::connect(&bookmarks, &BookmarkModel::saveFinished, [this](bool, const QString&, bool changed, int, int, int) {
            if (changed) controller.acceptSavedFile(pdf);
        });
        open();
        // An unfinished save was put right: the book is opened once more, as the message asks.
        if (bookmarks.property("statusReason").toString() == QStringLiteral("recoveredReopen")) {
            bookmarks.detach();
            notes.detach();
            controller.closeAt(0);
            waitFor([&] { return controller.rowCount() == 0; }, "closing");
            open();
        }
        require(bookmarks.editable(), "The bookmarks can be changed: " + bookmarks.status().toStdString() + " " + bookmarks.property("statusReason").toString().toStdString());
        require(notes.editable(), "The comments can be changed: " + notes.status().toStdString());
    }
    ~Opened() { delete view; }

    void open() {
        controller.openLocalFile(QUrl::fromLocalFile(pdf));
        waitFor([&] { return controller.data(controller.index(0), ReaderController::StatusRole).toString() == QStringLiteral("ready"); }, "opening the book");
        view->setSessionId(controller.data(controller.index(0), ReaderController::SessionIdRole).toULongLong());
        waitFor([&] { return view->pageCount() > 0 && view->property("textReady").toBool(); }, "the pages");
        bookmarks.attach(pdf, view->outline(), view->pageCount());
        waitFor([&] { return bookmarks.status() != QStringLiteral("loading"); }, "the bookmarks");
        if (!bookmarks.editable()) return; // as in the app: the comments wait until an unfinished save is put right
        notes.attach(pdf, QStringLiteral("book"));
        waitFor([&] { return notes.status() != QStringLiteral("loading"); }, "the comments");
    }
    void stored() {
        waitFor([&] { return !notes.storing() && !bookmarks.storing(); }, "storing");
        require(!notes.property("notStored").toBool() && !bookmarks.notStored(), "It is stored.");
    }
    [[nodiscard]] std::multiset<std::string> words() const {
        std::multiset<std::string> found;
        for (const Annotation* a : notes.editor().all()) if (a->contents.starts_with("c-")) found.insert(a->contents);
        return found;
    }
    [[nodiscard]] std::map<std::string, int> titles() {
        std::map<std::string, int> found; // the last row that has it
        bookmarks.expandAll();
        for (int row = 0; row < bookmarks.rowCount(); ++row) {
            const auto title = bookmarks.get(row).value(QStringLiteral("title")).toString().toStdString();
            if (title.starts_with("b-")) require(found.emplace(title, row).second, "The bookmark " + title + " is there twice.");
        }
        return found;
    }
};

// "try + c-7" before a step and "done" once it is stored.
struct Journal final {
    QFile file;
    explicit Journal(const QString& folder) : file{QDir{folder}.filePath(QStringLiteral("journal.txt"))} {
        require(file.open(QIODevice::WriteOnly | QIODevice::Append), "The journal opens.");
    }
    void line(const std::string& text) {
        file.write((text + "\n").c_str());
        file.flush();
    }
};

struct Known final {
    std::set<std::string> there;
    std::string open; // the step that may or may not have happened
    int next{};
};

Known readJournal(const QString& folder) {
    Known known;
    QFile file{QDir{folder}.filePath(QStringLiteral("journal.txt"))};
    if (!file.open(QIODevice::ReadOnly)) return known;
    for (const QByteArray& raw : file.readAll().split('\n')) {
        const std::string line = raw.toStdString();
        if (line == "done") {
            if (known.open.starts_with("+ ")) known.there.insert(known.open.substr(2));
            else known.there.erase(known.open.substr(2));
            known.open.clear();
        } else if (line.starts_with("is ")) { // what a check found out about the open step
            known.there.insert(line.substr(3));
            known.open.clear();
        } else if (line == "none") {
            known.open.clear();
        } else if (line.starts_with("try ")) {
            known.open = line.substr(4);
            known.next = std::max(known.next, std::stoi(known.open.substr(4)) + 1);
        }
    }
    return known;
}

int work(const QString& folder, std::uint32_t seed) {
    Opened book{folder};
    Known known = readJournal(folder);
    Journal journal{folder};
    std::mt19937 random{seed};
    const auto pick = [&random](std::size_t n) { return std::uniform_int_distribution<std::size_t>{0, n - 1}(random); };
    std::cout << "ready" << std::endl;
    for (;;) {
        const auto one = [&](char kind) {
            std::vector<std::string> all;
            for (const auto& name : known.there) if (name[0] == kind) all.push_back(name);
            return all.empty() ? std::string{} : all[pick(all.size())];
        };
        const auto step = [&](const std::string& text, const std::function<bool()>& act) {
            journal.line("try " + text);
            require(act(), text + " is done.");
            book.stored();
            journal.line("done");
            if (text[0] == '+') known.there.insert(text.substr(2));
            else known.there.erase(text.substr(2));
        };
        switch (pick(8)) {
        case 0: case 1: case 2: {
            const std::string name = "c-" + std::to_string(known.next++);
            step("+ " + name, [&] {
                Annotation a;
                a.kind = pick(2) ? Kind::rectangle : Kind::note;
                const double left = 0.1 + 0.05 * static_cast<double>(pick(12)), top = 0.1 + 0.05 * static_cast<double>(pick(12));
                a.rect = {left, top, left + 0.05, top + 0.04};
                a.contents = name;
                return !book.notes.add(a).empty();
            });
            break;
        }
        case 3: case 4: {
            const std::string name = "b-" + std::to_string(known.next++);
            step("+ " + name, [&] {
                return book.bookmarks.addBookmark(-1, false, QString::fromStdString(name), {{QStringLiteral("page"), 0}, {QStringLiteral("fy"), 0.2}}) >= 0;
            });
            break;
        }
        case 5:
            if (const std::string name = one('c'); !name.empty()) {
                step("- " + name, [&] {
                    for (const Annotation* a : book.notes.editor().all()) if (a->contents == name) return book.notes.remove(QString::fromStdString(a->id));
                    return false;
                });
            }
            break;
        case 6:
            if (const std::string name = one('b'); !name.empty()) {
                step("- " + name, [&] {
                    const auto rows = book.titles();
                    book.bookmarks.remove(rows.at(name));
                    return true;
                });
            }
            break;
        default: {
            bool finished = false;
            const auto done = QObject::connect(&book.bookmarks, &BookmarkModel::saveFinished, [&](bool ok, const QString& reason, bool, int, int, int) {
                finished = true;
                if (!ok && reason != QStringLiteral("nothingToSave")) std::cerr << "The save was refused: " << reason.toStdString() << '\n';
            });
            book.bookmarks.save(true, &book.notes);
            waitFor([&] { return finished && !book.bookmarks.saving() && !book.notes.isSaving(); }, "the save");
            QObject::disconnect(done);
        }
        }
    }
}

int check(const QString& folder) {
    Opened book{folder};
    const Known known = readJournal(folder);
    auto found = book.words();
    for (const auto& [title, row] : book.titles()) found.insert(title);
    const std::string open = known.open.empty() ? std::string{} : known.open.substr(2);
    for (const auto& name : known.there) {
        if (name == open) continue;
        require(found.count(name) == 1, name + " was stored and is there " + std::to_string(found.count(name)) + " times.");
    }
    for (const auto& name : found) {
        require(name == open || known.there.contains(name), name + " was deleted and is back.");
    }
    require(open.empty() || found.count(open) < 2, open + " is there twice.");
    if (!open.empty()) Journal{folder}.line(found.contains(open) ? "is " + open : known.open[0] == '-' ? "done" : "none");
    const auto reading = QpdfAnnotationReader::read(QpdfInspector::locate(), book.pdf, {});
    require(reading.ok && static_cast<int>(reading.pageCount) == book.view->pageCount(), "The PDF is whole.");
    book.stored();
    const auto left = QDir{folder}.entryList({QStringLiteral("*.tmp")}, QDir::Files | QDir::Hidden);
    require(left.isEmpty(), "Nothing unfinished is left beside the book: " + left.join(u' ').toStdString());
    std::cout << found.size() << " things, " << reading.annotations.size() << " comments in the PDF" << std::endl;
    return EXIT_SUCCESS;
}

} // namespace

int main(int argc, char** argv) {
    QGuiApplication app{argc, argv};
    const QStringList given = app.arguments();
    try {
        if (given.size() == 4 && given.at(1) == QStringLiteral("--work")) return work(given.at(2), given.at(3).toUInt());
        if (given.size() == 3 && given.at(1) == QStringLiteral("--check")) return check(given.at(2));
        const bool longer = given.size() == 4 && given.at(1) == QStringLiteral("--rounds");
        const int rounds = longer ? given.at(2).toInt() : 6;
        std::mt19937 random{longer ? given.at(3).toUInt() : 1u};
        QTemporaryDir folder;
        require(QFile::copy(QStringLiteral(ATLAS_FIXTURE_DIR "/A003_outlines_links.pdf"), folder.filePath(QStringLiteral("book.pdf"))), "A book.");
        QFile::setPermissions(folder.filePath(QStringLiteral("book.pdf")), QFile::ReadOwner | QFile::WriteOwner);
        for (int round = 0; round < rounds; ++round) {
            const auto say = [&](const QByteArray& more) { return "Round " + std::to_string(round) + ": " + more.toStdString(); };
            QProcess child;
            child.start(app.applicationFilePath(), {QStringLiteral("--work"), folder.path(), QString::number(random())});
            // Now and then while it is still opening the book, mostly while it works.
            if (random() % 6 != 0) {
                QByteArray out;
                while (!out.contains("ready") && child.waitForReadyRead(30000)) out += child.readAllStandardOutput();
                require(out.contains("ready"), say("it did not start. " + child.readAllStandardError()));
            }
            const bool ended = child.waitForFinished(static_cast<int>(std::uniform_int_distribution<int>{20, 2500}(random)));
            require(!ended, say("it ended by itself. " + child.readAllStandardError()));
            child.kill(); // no chance to tidy up
            child.waitForFinished(10000);
            const QByteArray refused = child.readAllStandardError();
            require(!refused.contains("refused"), say(refused));
            QProcess look;
            look.start(app.applicationFilePath(), {QStringLiteral("--check"), folder.path()});
            require(look.waitForFinished(60000), say("the check hangs."));
            if (look.exitCode() != 0 && longer) folder.setAutoRemove(false);
            require(look.exitCode() == 0, say(look.readAllStandardError() + (longer ? " " + folder.path().toUtf8() : QByteArray{})));
            if (longer && round % 20 == 0) std::cout << round << ": " << look.readAllStandardOutput().toStdString() << std::flush;
        }
        std::cout << "Ended " << rounds << " times: nothing stored was lost.\n";
    } catch (const std::exception& error) {
        std::cerr << "Killed app test failed: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
