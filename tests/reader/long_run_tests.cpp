// Books opened, read, searched, drawn on, saved and closed again and again. After the first
// rounds the memory, the handles and the threads of the program must stay where they are.
// The suite runs a short one; `--rounds 1000` is about an hour of work.

#include "../annotations/ReaderWindow.h"

#include "app/bookmarks/BookmarkModel.h"

#include <iomanip>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#endif

namespace {

using namespace atlas::testing;

struct Held final {
    double megabytes{};
    unsigned long handles{};
    int threads{};
};

Held held() {
    Held now;
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS_EX memory{};
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof memory))
        now.megabytes = static_cast<double>(memory.PrivateUsage) / (1024 * 1024);
    GetProcessHandleCount(GetCurrentProcess(), &now.handles);
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 entry{};
    entry.dwSize = sizeof entry;
    for (BOOL more = Thread32First(all, &entry); more; more = Thread32Next(all, &entry))
        if (entry.th32OwnerProcessID == GetCurrentProcessId()) ++now.threads;
    CloseHandle(all);
#endif
    return now;
}

void round(int n) {
    static const char* const books[]{"A003_outlines_links.pdf", "A001_simple_text.pdf", ""};
    const QString from = QString::fromLatin1(books[n % 3]);
    Reader r{[&](const QString& path) {
        if (from.isEmpty()) writeBook(path);
        else require(QFile::copy(QStringLiteral(ATLAS_FIXTURE_DIR "/") + from, path), "A book.");
    }};
    const QString pdf = r.folder.filePath(QStringLiteral("book.pdf"));
    BookmarkService service{fsPath(r.folder.filePath(QStringLiteral("library.sqlite3")))};
    BookmarkModel bookmarks;
    bookmarks.setService(&service);
    waitFor([&] { return r.view->property("textReady").toBool(); }, "the text");
    bookmarks.attach(pdf, r.view->outline(), r.view->pageCount());
    waitFor([&] { return bookmarks.status() == QStringLiteral("editable"); }, "the bookmarks");

    r.pen(View::PencilTool, QColor{Qt::blue}, 2);
    for (int line = 0; line < 6; ++line) r.drag({r.at(0.1, 0.3 + 0.05 * line), r.at(0.5, 0.32 + 0.05 * line), r.at(0.8, 0.3 + 0.05 * line)});
    require(r.notes->undo() && r.notes->redo(), "Undo and redo.");
    r.view->setTool(View::HandTool);
    for (int page = 1; page <= r.view->pageCount(); ++page) {
        r.view->goToPage(page);
        settle(20);
    }
    for (const double zoom : {2.0, 0.5, 1.0}) {
        r.view->setProperty("zoom", zoom);
        settle(20);
    }
    r.view->find(QStringLiteral("e"), 0);
    waitFor([&] { return !r.view->searching(); }, "searching");
    waitFor([&] { return !r.notes->storing(); }, "storing");
    if (n % 2 == 0) {
        bool finished = false, good = false;
        QObject::connect(&bookmarks, &BookmarkModel::saveFinished, [&](bool ok, const QString&, bool changed, int, int, int) {
            if (changed) r.controller->acceptSavedFile(pdf);
            finished = true;
            good = ok;
        });
        bookmarks.save(false, r.notes.get());
        waitFor([&] { return finished && !r.notes->isSaving(); }, "saving");
        require(good, "Saved.");
    }
}

void check(int rounds) {
    const int warm = std::max(12, rounds / 10);
    Held first;
    for (int n = 0; n < rounds; ++n) {
        round(n);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        settle(50);
        if (n + 1 == warm) first = held();
        if (rounds > 100 ? (n + 1) % (rounds / 20) == 0 : n + 1 == warm || n + 1 == rounds) {
            const Held now = held();
            std::cout << "  " << std::setw(5) << n + 1 << " books: " << static_cast<int>(now.megabytes) << " MB, " << now.handles << " handles, "
                      << now.threads << " threads\n" << std::flush;
        }
    }
    const Held last = held();
    require(last.megabytes < first.megabytes + 60, "The memory grows.");
    require(last.handles < first.handles + 60, "Handles are kept.");
    require(last.threads < first.threads + 8, "Threads are kept.");
}

} // namespace

int main(int argc, char** argv) {
    QGuiApplication app{argc, argv};
    QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR") + QStringLiteral("/Fonts/arial.ttf"));
    try {
        const QStringList given = app.arguments();
        const qsizetype at = given.indexOf(QStringLiteral("--rounds"));
        check(at > 0 && at + 1 < given.size() ? std::max(20, given.at(at + 1).toInt()) : 24);
    } catch (const std::exception& error) {
        std::cerr << "Long run test failed: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
