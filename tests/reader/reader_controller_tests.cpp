#include "app/reader/ReaderController.h"

#include "app/platform/FreeMemory.h"

#include <QKeyEvent>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

namespace {

void require(bool condition, std::string_view message) {
    if (!condition) throw std::runtime_error(std::string{message});
}

std::filesystem::path toPath(const QString& path) {
#ifdef _WIN32
    return std::filesystem::path{path.toStdWString()};
#else
    const auto bytes = path.toUtf8();
    return std::filesystem::path{std::string{bytes.constData(), static_cast<std::size_t>(bytes.size())}};
#endif
}

QString statusAt(const atlas::app::ReaderController& controller, int row) {
    return controller.data(controller.index(row), atlas::app::ReaderController::StatusRole).toString();
}

QString detailAt(const atlas::app::ReaderController& controller, int row) {
    return controller.data(controller.index(row), atlas::app::ReaderController::DetailRole).toString();
}

int pageCountAt(const atlas::app::ReaderController& controller, int row) {
    return controller.data(controller.index(row), atlas::app::ReaderController::PageCountRole).toInt();
}

bool waitForStatus(
    const atlas::app::ReaderController& controller,
    int row,
    const QString& expected,
    int timeoutMs = 5000) {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 25);
        if (row >= 0 && row < controller.rowCount() && statusAt(controller, row) == expected) return true;
        QThread::msleep(5);
    }
    QCoreApplication::processEvents(QEventLoop::AllEvents, 25);
    return row >= 0 && row < controller.rowCount() && statusAt(controller, row) == expected;
}

QString copyFixture(const QString& source, const QTemporaryDir& temp, const QString& name) {
    const QString destination = temp.filePath(name);
    require(QFileInfo::exists(source), "Required reader fixture is missing.");
    require(QFile::copy(source, destination), "Could not copy reader fixture into the disposable test directory.");
    return destination;
}

QByteArray readSettings(const QString& profileDirectory) {
    QFile file{profileDirectory + QStringLiteral("/reader-session.ini")};
    require(file.open(QIODevice::ReadOnly), "Reader restoration settings were not written.");
    return file.readAll();
}

QByteArray sourceHash(const QString& source) {
    QFile file{source};
    require(file.open(QIODevice::ReadOnly), "Could not read the disposable preservation fixture.");
    QCryptographicHash hash{QCryptographicHash::Sha256};
    require(hash.addData(&file), "Could not hash the disposable preservation fixture.");
    return hash.result();
}

void requirePasswordsAbsent(const QByteArray& settings) {
    require(!settings.contains("atlas-user"), "The correct fixture password must never be persisted.");
    require(!settings.contains("atlas-wrong"), "A rejected fixture password must never be persisted.");
}

} // namespace

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    if (argc != 3) {
        std::cerr << "Usage: atlas_reader_controller_tests <simple-pdf> <password-pdf>\n";
        return 2;
    }

    try {
        QTemporaryDir temp;
        require(temp.isValid(), "Could not create the disposable reader test directory.");
        const QString profileDirectory = temp.filePath(QStringLiteral("profile"));
        const QString simplePdf = copyFixture(
            QString::fromLocal8Bit(argv[1]), temp, QStringLiteral("simple.pdf"));
        const QString passwordPdf = copyFixture(
            QString::fromLocal8Bit(argv[2]), temp, QStringLiteral("password.pdf"));
        const auto initialSimpleHash = sourceHash(simplePdf);
        const auto initialPasswordHash = sourceHash(passwordPdf);

        {
            atlas::app::ReaderController controller{toPath(profileDirectory)};
            require(controller.restoreEnabled(),
                "Reopening last session's PDFs is on by default (owner, 2026-12-10; Foxit's Restore last session).");
            require(controller.rowCount() == 0, "A new reader profile must begin without sessions.");

            controller.openLocalFile(QUrl::fromLocalFile(simplePdf));
            require(waitForStatus(controller, 0, QStringLiteral("ready")),
                "A normal PDF must reach the ready state asynchronously.");
            require(pageCountAt(controller, 0) == 1, "The simple fixture must report one page.");
            require(controller.data(controller.index(0), atlas::app::ReaderController::TitleRole).toString()
                    == QStringLiteral("simple"),
                "Reader tabs must use the actual filename stem rather than embedded title metadata.");
            require(!controller.data(controller.index(0), atlas::app::ReaderController::DocumentTitleRole)
                         .toString().isEmpty(),
                "Embedded document title must remain available separately from the filename.");

            const QString movedSimplePdf = temp.filePath(QStringLiteral("simple-renamed.pdf"));
            require(QFile::rename(simplePdf, movedSimplePdf),
                "A ready N4.1 session must not retain a file handle that blocks rename/share on Windows.");
            require(QFile::rename(movedSimplePdf, simplePdf),
                "The disposable sharing fixture could not be restored to its original path.");

            controller.openLocalFile(QUrl::fromLocalFile(passwordPdf));
            require(waitForStatus(controller, 1, QStringLiteral("passwordRequired")),
                "An encrypted PDF must expose the password-required state.");
            require(detailAt(controller, 1) == QStringLiteral("password-required"),
                "The first encrypted open must be distinguishable from a rejected password.");

            controller.submitPassword(1, QStringLiteral("atlas-wrong"));
            require(waitForStatus(controller, 1, QStringLiteral("passwordRequired")),
                "A rejected password must return to password-required rather than a generic failure.");
            require(detailAt(controller, 1) == QStringLiteral("incorrect-password"),
                "A rejected password must provide a specific retry state without logging the secret.");

            controller.submitPassword(1, QStringLiteral("atlas-user"));
            require(waitForStatus(controller, 1, QStringLiteral("ready")),
                "The deterministic test password must unlock the encrypted fixture.");
            require(pageCountAt(controller, 1) == 1, "The unlocked fixture must report one page.");
            controller.setActiveIndex(0);

            const QByteArray settings = readSettings(profileDirectory);
            requirePasswordsAbsent(settings);
            require(settings.contains("simple.pdf") && settings.contains("password.pdf"),
                "Opt-in restoration must persist paths for open reader tabs.");
        }

        {
            atlas::app::ReaderController restored{toPath(profileDirectory)};
            require(restored.restoreEnabled(), "The restoration choice must survive restart.");
            require(restored.rowCount() == 2, "Restart must recreate both path-only reader sessions.");
            require(restored.wasRestored(restored.data(restored.index(0), atlas::app::ReaderController::SessionIdRole).toULongLong())
                        && !restored.wasRestored(99999), "Atlas knows which books came back by themselves.");
            require(restored.activeIndex() == 0, "The tab that was in front comes back in front.");
            require(waitForStatus(restored, 0, QStringLiteral("ready")),
                "The unencrypted restored session must reopen successfully.");
            require(statusAt(restored, 1) == QStringLiteral("asleep"), "A tab that is not shown is not read yet.");
            restored.setActiveIndex(1);
            require(waitForStatus(restored, 1, QStringLiteral("passwordRequired")),
                "A protected restored session must ask for its password again after restart.");
            require(detailAt(restored, 1) == QStringLiteral("password-required"),
                "Restart must not silently reuse a previously supplied password.");
            requirePasswordsAbsent(readSettings(profileDirectory));
            restored.showLibrary();
            {
                atlas::app::ReaderController library{toPath(profileDirectory)};
                require(library.rowCount() == 2 && library.activeIndex() == -1,
                    "When the Library was in front, it comes back in front.");
                require(statusAt(library, 0) == QStringLiteral("asleep") && statusAt(library, 1) == QStringLiteral("asleep"),
                    "Then no book is read at the start.");
                library.openLocalFile(QUrl::fromLocalFile(simplePdf));
                require(library.rowCount() == 2 && waitForStatus(library, 0, QStringLiteral("ready")),
                    "Opening a book again wakes its tab.");
            }
            restored.setActiveIndex(0);
            {
                // The PC or Atlas stopped: nobody took the mark away.
                const auto stoppedAt = [&](const char* stage) {
                    QSettings ini{QDir{profileDirectory}.filePath(QStringLiteral("reader-session.ini")), QSettings::IniFormat};
                    ini.setValue(QStringLiteral("running"), QString::fromLatin1(stage));
                };
                {
                    atlas::app::ReaderController calm{toPath(profileDirectory)};
                    require(calm.lastEnd().isEmpty() && calm.activeIndex() == 0, "After a good end nothing is said.");
                    require(readSettings(profileDirectory).contains("running=starting"), "A start is marked until the books are open.");
                }
                require(!readSettings(profileDirectory).contains("running="), "A good end takes the mark away.");
                stoppedAt("reading");
                {
                    atlas::app::ReaderController early{toPath(profileDirectory)};
                    require(early.lastEnd() == QStringLiteral("early") && early.activeIndex() == 0
                                && statusAt(early, 0) != QStringLiteral("asleep"), "After an early end the books come back.");
                }
                stoppedAt("starting");
                {
                    atlas::app::ReaderController guarded{toPath(profileDirectory)};
                    require(guarded.lastEnd() == QStringLiteral("atStart") && guarded.activeIndex() == -1 && guarded.rowCount() == 2,
                            "When Atlas ended while its books opened, the tabs come back behind the Library.");
                    require(statusAt(guarded, 0) == QStringLiteral("asleep") && statusAt(guarded, 1) == QStringLiteral("asleep"),
                            "and no book is opened, so it can't end Atlas again.");
                    guarded.setActiveIndex(0);
                    require(waitForStatus(guarded, 0, QStringLiteral("ready")), "A tab the reader chooses opens its book.");
                }
            }
            restored.setRestoreEnabled(false);
            require(!readSettings(profileDirectory).contains("simple.pdf"),
                "Disabling restoration must remove the stored source paths.");
        }

        {
            atlas::app::ReaderController disabled{toPath(profileDirectory)};
            require(!disabled.restoreEnabled() && disabled.rowCount() == 0,
                "Restart after disabling restoration must not reopen previous tabs.");
            disabled.openLocalFile(QUrl::fromLocalFile(temp.filePath(QStringLiteral("missing.pdf"))));
            require(waitForStatus(disabled, 0, QStringLiteral("missing")),
                "A missing direct-open path must produce a recoverable missing state.");
            QString missing;
            QObject::connect(&disabled, &atlas::app::ReaderController::linkedPdfMissing, [&missing](const QString& name) { missing = name; });
            disabled.openLinkedPdf(temp.filePath(QStringLiteral("gone.pdf")), 3);
            QDeadlineTimer linkWait{5000};
            while (missing.isEmpty() && !linkWait.hasExpired()) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            require(missing == QStringLiteral("gone.pdf") && disabled.rowCount() == 1, "A link to a PDF that is gone says so and opens no tab.");
            {
                const auto openedAs = [&](const QString& name, const QByteArray& bytes) {
                    QFile file{temp.filePath(name)};
                    require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), "A test file is written.");
                    file.close();
                    atlas::app::ReaderController one{toPath(temp.filePath(name + QStringLiteral("-profile")))};
                    one.openLocalFile(QUrl::fromLocalFile(file.fileName()));
                    require(waitForStatus(one, 0, QStringLiteral("malformed")), "A file that is no PDF is refused.");
                    return detailAt(one, 0);
                };
                require(openedAs(QStringLiteral("empty.pdf"), {}) == QStringLiteral("empty-file"), "An empty file is named so.");
                require(openedAs(QStringLiteral("letter.pdf"), "Dear reader, this is a letter.") == QStringLiteral("not-pdf"), "So is a file of another kind,");
                require(openedAs(QStringLiteral("cut.pdf"), "%PDF-1.7\n1 0 obj\n<<") == QStringLiteral("damaged-pdf"), "and a PDF that was cut off.");
                {
                    atlas::app::setFreeMemoryForTesting(0);
                    atlas::app::ReaderController full{toPath(temp.filePath(QStringLiteral("full-profile")))};
                    full.openLocalFile(QUrl::fromLocalFile(simplePdf));
                    require(waitForStatus(full, 0, QStringLiteral("failed")) && detailAt(full, 0) == QStringLiteral("no-memory"), "Too little memory is said, not tried.");
                    atlas::app::setFreeMemoryForTesting({});
                    full.retryAt(0);
                    require(waitForStatus(full, 0, QStringLiteral("ready")), "Later the book opens.");
                }
#ifdef _WIN32
                const QString held = temp.filePath(QStringLiteral("held.pdf"));
                require(QFile::copy(simplePdf, held), "A book is copied.");
                const HANDLE lock = CreateFileW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(held).utf16()), GENERIC_READ, 0, nullptr,
                                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
                require(lock != INVALID_HANDLE_VALUE, "Another program holds the book.");
                atlas::app::ReaderController waiting{toPath(temp.filePath(QStringLiteral("held-profile")))};
                waiting.openLocalFile(QUrl::fromLocalFile(held));
                const bool told = waitForStatus(waiting, 0, QStringLiteral("noAccess"));
                CloseHandle(lock);
                require(told, "A book another program holds is not called missing.");
                waiting.retryAt(0);
                require(waitForStatus(waiting, 0, QStringLiteral("ready")), "Try Again opens it once it is free.");
#endif
            }
            disabled.openLocalFile(QUrl{QStringLiteral("https://example.com/untrusted.pdf")});
            require(disabled.rowCount() == 1, "Reader open must not accept network URLs.");
        }

        {
            // Opening or closing one book leaves the other tabs alone: a reset would
            // rebuild them all, and a save running in one would never be answered.
            atlas::app::ReaderController tabs{toPath(temp.filePath(QStringLiteral("tabs")))};
            int resets = 0, inserted = 0;
            QList<int> removed;
            QObject::connect(&tabs, &QAbstractItemModel::modelReset, [&] { ++resets; });
            QObject::connect(&tabs, &QAbstractItemModel::rowsInserted, [&] { ++inserted; });
            QObject::connect(&tabs, &QAbstractItemModel::rowsRemoved, [&](const QModelIndex&, int first, int) { removed << first; });
            tabs.openLocalFile(QUrl::fromLocalFile(simplePdf));
            tabs.openLocalFile(QUrl::fromLocalFile(passwordPdf));
            tabs.openLocalFile(QUrl::fromLocalFile(simplePdf)); // already open: only comes to the front
            require(tabs.rowCount() == 2 && tabs.activeIndex() == 0 && inserted == 2, "Two books, two new tabs.");
            const auto id = tabs.data(tabs.index(1), atlas::app::ReaderController::SessionIdRole).toULongLong();
            QList<qulonglong> waiting;
            QObject::connect(&tabs, &atlas::app::ReaderController::closeWaiting, [&](quint64 which) { waiting << which; });
            tabs.holdOpen(id);
            tabs.closeAt(1);
            tabs.announceHeld();
            require(tabs.rowCount() == 2 && waiting == QList<qulonglong>{id, id}, "A held book says it is waiting.");
            tabs.cancelClose();
            tabs.letClose(id, true);
            require(tabs.rowCount() == 2, "Changing one's mind keeps it open.");
            quint64 asked = 0;
            QObject::connect(&tabs, &atlas::app::ReaderController::startPageAsked, [&](quint64 which) { asked = which; });
            require(!tabs.isOpen(QUrl::fromLocalFile(passwordPdf + QStringLiteral(".pdf"))), "Not a file of any tab.");
            tabs.openLocalPathAt(passwordPdf, 4);
            require(tabs.isOpen(QUrl::fromLocalFile(passwordPdf.toUpper())), "Open in a tab, however its name is written.");
            require(tabs.rowCount() == 2 && asked == id && tabs.takeStart(id).value(QStringLiteral("page")) == 4 && tabs.takeStart(id).isEmpty(),
                "A bookmark into another book names its page once.");
            tabs.closeAt(0);
            require(tabs.rowCount() == 1 && removed == QList<int>{0} && resets == 0, "Only the closed tab goes.");

            tabs.setUnsaved(id, true);
            require(tabs.data(tabs.index(0), atlas::app::ReaderController::UnsavedRole).toBool(), "A tab says its work is not saved.");
            const auto pathAt = [&](int row) { return tabs.data(tabs.index(row), atlas::app::ReaderController::SourceRole).toString(); };
            tabs.closeAt(0);
            tabs.reopenClosed();
            require(tabs.rowCount() == 1 && pathAt(0) == passwordPdf && tabs.canReopen(), "The tab closed last comes back first.");
            require(!tabs.data(tabs.index(0), atlas::app::ReaderController::UnsavedRole).toBool(), "A tab opened again starts anew.");
            tabs.reopenClosed();
            require(tabs.rowCount() == 2 && pathAt(1) == simplePdf && !tabs.canReopen(), "Then the one before it.");
            tabs.closeAll();
            tabs.openLocalFile(QUrl::fromLocalFile(simplePdf));
            tabs.reopenClosed();
            require(tabs.rowCount() == 2 && !tabs.canReopen(), "A book opened by hand is no longer among the closed ones.");
            // Ctrl+Tab: the order of last use, the Library among the tabs, until Ctrl is let go.
            tabs.setActiveIndex(0);
            tabs.setActiveIndex(1);
            const auto letGo = [] {
                QKeyEvent up{QEvent::KeyRelease, Qt::Key_Control, Qt::NoModifier};
                QCoreApplication::sendEvent(qApp, &up);
            };
            tabs.recentTab(1);
            require(tabs.activeIndex() == 0, "The tab before this one comes first.");
            letGo();
            tabs.recentTab(1);
            require(tabs.activeIndex() == 1, "Pressed again, it goes back.");
            tabs.recentTab(1);
            require(tabs.activeIndex() == -1, "Held down, it goes on to the ones used longer ago.");
            tabs.recentTab(1);
            require(tabs.activeIndex() == 0, "And round again.");
            tabs.recentTab(-1);
            letGo();
            require(tabs.activeIndex() == -1, "With Shift it goes the other way.");
            tabs.setActiveIndex(1);
            tabs.closeAll();
            tabs.forgetClosed();
            tabs.reopenClosed();
            require(!tabs.canReopen() && tabs.rowCount() == 0, "Clear History forgets the closed tabs too.");
        }

        {
            const auto write = [&](const QString& name, const QByteArray& bytes) {
                QFile file{temp.filePath(name)};
                require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), "Could not write a file to drop.");
                return QDir::cleanPath(file.fileName());
            };
            const QString nameless = write(QStringLiteral("book without ending"), "%PDF-1.7\n");
            const QString comments = write(QStringLiteral("a # b.XFDF"), "<xfdf/>");
            const QString bookmarks = write(QStringLiteral("c.atlas-bookmarks.json"), "{}");
            const QString picture = write(QStringLiteral("d.png"), "PNG");
            atlas::app::ReaderController controller{toPath(temp.filePath(QStringLiteral("drop")))};
            QStringList books, folders, notes, marks;
            int others = -1;
            QObject::connect(&controller, &atlas::app::ReaderController::droppedSorted,
                [&](const QStringList& b, const QStringList& f, const QStringList& n, const QStringList& m, int o) {
                    books = b; folders = f; notes = n; marks = m; others = o;
                });
            QList<QUrl> dropped{QUrl{QStringLiteral("https://example.org/a.pdf")}};
            for (const QString& path : {simplePdf, nameless, comments, bookmarks, picture, temp.path(), temp.filePath(QStringLiteral("gone.pdf"))})
                dropped << QUrl::fromLocalFile(path);
            controller.sortDropped(dropped);
            QElapsedTimer timer;
            for (timer.start(); others < 0 && timer.elapsed() < 5000;) QCoreApplication::processEvents(QEventLoop::AllEvents, 25);
            require(books == (QStringList{QDir::cleanPath(simplePdf), nameless}), "PDFs are known by name or by what they hold.");
            require(folders == QStringList{QDir::cleanPath(temp.path())} && notes == QStringList{comments} && marks == QStringList{bookmarks},
                "Folders, comments and bookmarks are told apart.");
            require(others == 3 && controller.rowCount() == 0, "A picture, a web address and a file that is gone are not opened.");
        }

        {
            // A list of comments opens with the book it names, when that lies beside it.
            using atlas::app::ReaderController;
            const auto write = [&](const QString& name, const QByteArray& book) {
                QFile file{temp.filePath(name)};
                require(file.open(QIODevice::WriteOnly) && file.write("<xfdf><f href=\"" + book + "\"/><annots/></xfdf>") > 0, "Could not write a list of comments.");
                return QUrl::fromLocalFile(file.fileName());
            };
            copyFixture(simplePdf, temp, QStringLiteral("my book.pdf"));
            ReaderController controller{toPath(temp.filePath(QStringLiteral("lists")))};
            QStringList lost;
            QObject::connect(&controller, &ReaderController::commentsWithoutBook, [&](const QString& name) { lost << name; });
            const auto settled = [&](const auto& done) {
                QElapsedTimer timer;
                for (timer.start(); !done() && timer.elapsed() < 5000;) QCoreApplication::processEvents(QEventLoop::AllEvents, 25);
                return done();
            };
            const QUrl first = write(QStringLiteral("one.xfdf"), "C:/elsewhere/my%20book.pdf");
            const QUrl second = write(QStringLiteral("two.XFDF"), "my book.pdf");
            controller.openFiles({first, second, write(QStringLiteral("three.xfdf"), "../../gone.pdf")});
            require(settled([&] { return controller.rowCount() > 0 && !lost.isEmpty(); }) && lost == QStringList{QStringLiteral("gone.pdf")}, "The one without its book is told.");
            const QVariantMap start = controller.takeStart(controller.data(controller.index(0), ReaderController::SessionIdRole).toULongLong());
            require(controller.rowCount() == 1 && start.value(QStringLiteral("comments")).toStringList() == (QStringList{first.toLocalFile(), second.toLocalFile()}),
                "Its book opens once, with both lists: " + start.value(QStringLiteral("comments")).toStringList().join(u' ').toStdString());
        }

        {
            using atlas::app::ReaderController;
            ReaderController controller{toPath(temp.filePath(QStringLiteral("places")))};
            const auto asked = [&](const QString& request) {
                controller.openRequest(request);
                return controller.takeStart(controller.data(controller.index(0), ReaderController::SessionIdRole).toULongLong());
            };
            require(ReaderController::requestFor(simplePdf) == QFileInfo{simplePdf}.absoluteFilePath(), "A file alone stays a path.");
            require(asked(simplePdf).isEmpty() && controller.rowCount() == 1, "and names no place.");
            require(asked(ReaderController::requestFor(simplePdf, QStringLiteral("iv")))
                    == QVariantMap{{QStringLiteral("label"), QStringLiteral("iv")}}, "A page by its label.");
            require(asked(ReaderController::requestFor(simplePdf + QStringLiteral("#page=12&search=%22two+words%22")))
                    == (QVariantMap{{QStringLiteral("label"), QStringLiteral("12")}, {QStringLiteral("words"), QStringLiteral("two words")}}),
                "The place as links write it.");
            require(asked(ReaderController::requestFor(simplePdf, {}, QStringLiteral("كتاب & قلم")))
                    == QVariantMap{{QStringLiteral("words"), QStringLiteral("كتاب & قلم")}}, "Words in any script.");
            require(asked(QString::fromLatin1(QUrl::fromLocalFile(simplePdf).toEncoded()) + QStringLiteral("#page=3")).size() == 1
                        && controller.rowCount() == 1, "A file address too.");
            const QString odd = copyFixture(simplePdf, temp, QStringLiteral("a.pdf#page=2 100%.pdf"));
            controller.openRequest(ReaderController::requestFor(odd, QStringLiteral("1")));
            require(controller.data(controller.index(1), ReaderController::SourceRole).toString() == QDir::cleanPath(odd),
                "A # or % in the name of a file is part of the name.");
            // A file another program changed is noticed when the reader comes back, and read again on request.
            const QString live = copyFixture(simplePdf, temp, QStringLiteral("live.pdf"));
            controller.openRequest(live);
            const auto state = [&] { return controller.data(controller.index(2), ReaderController::CapabilityRole).toMap().value(QStringLiteral("state")).toString(); };
            const auto comes = [&](auto&& ready) {
                QElapsedTimer waiting;
                for (waiting.start(); !ready() && waiting.elapsed() < 15000;) QCoreApplication::processEvents(QEventLoop::AllEvents, 25);
                return ready();
            };
            require(waitForStatus(controller, 2, QStringLiteral("ready")) && comes([&] { return !state().isEmpty(); }), "The book is open and checked.");
            const QString before = state();
            require(before != QStringLiteral("changed"), "Nothing has changed yet.");
            {
                QFile file{live};
                require(file.open(QIODevice::Append) && file.write("\n% more\n") > 0, "Another program writes.");
            }
            controller.lookAgain(2);
            require(comes([&] { return state() == QStringLiteral("changed"); }), "The change is noticed.");
            controller.retryAt(2);
            require(waitForStatus(controller, 2, QStringLiteral("ready")) && comes([&] { return state() == before; }), "Read again, it is the open file.");

            // The file goes while the book is open, and comes back.
            const auto isGone = [&] { return controller.data(controller.index(2), ReaderController::CapabilityRole).toMap().value(QStringLiteral("gone")).toBool(); };
            require(!isGone() && QFile::rename(live, live + QStringLiteral(".away")), "The open file can be moved away.");
            controller.lookAgain(2);
            require(comes(isGone), "A file that is gone is noticed.");
            require(QFile::rename(live + QStringLiteral(".away"), live), "It comes back.");
            require(comes([&] { controller.lookAgain(2); return !isGone(); }), "And that is noticed too.");

            int ends = 0;
            QObject::connect(&controller, &ReaderController::sessionEndingChanged, [&] { ++ends; });
            controller.sessionEnds();
            controller.sessionEnds();
            require(controller.sessionEnding() && ends == 1, "While Windows closes nothing is asked.");

            QStringList gone;
            bool told = false;
            QObject::connect(&controller, &ReaderController::filesMissing, [&](const QStringList& paths) { gone = paths; told = true; });
            controller.lookForFiles({simplePdf, temp.filePath(QStringLiteral("gone.pdf"))});
            QElapsedTimer timer;
            for (timer.start(); !told && timer.elapsed() < 5000;) QCoreApplication::processEvents(QEventLoop::AllEvents, 25);
            require(gone == QStringList{temp.filePath(QStringLiteral("gone.pdf"))}, "Files that are gone are named.");
        }

        for (int iteration = 0; iteration < 12; ++iteration) {
            const QString cancellationProfile = temp.filePath(QStringLiteral("cancel-%1").arg(iteration));
            {
                atlas::app::ReaderController controller{toPath(cancellationProfile)};
                controller.openLocalFile(QUrl::fromLocalFile(simplePdf));
                require(controller.rowCount() == 1, "Cancellation stress must create one pending session.");
                controller.closeAt(0);
                require(controller.rowCount() == 0, "Closing a pending session must remove it immediately.");
            }

            const QString movedAfterCancel = temp.filePath(QStringLiteral("cancel-release-%1.pdf").arg(iteration));
            require(QFile::rename(simplePdf, movedAfterCancel),
                "Destroying a controller after cancelling an open must wait for the worker and release the PDF handle.");
            require(QFile::rename(movedAfterCancel, simplePdf),
                "The cancellation release fixture could not be restored to its original path.");
        }

        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        require(sourceHash(simplePdf) == initialSimpleHash && sourceHash(passwordPdf) == initialPasswordHash,
            "Open, password retry, restoration, cancellation and shutdown must leave both PDF bytes unchanged.");
    } catch (const std::exception& error) {
        std::cerr << "Reader controller test failed: " << error.what() << '\n';
        return 1;
    }

    std::cout << "N4.1 password, restoration, sharing and cancellation lifecycle checks passed.\n";
    return 0;
}
