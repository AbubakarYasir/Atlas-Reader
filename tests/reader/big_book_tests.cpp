// A big book with very many comments: how long the reader waits, and how much memory it
// takes. The suite runs a smaller one with wide limits; `--full` is 5,000 pages, 10,000
// comments and a drawing of 100,000 points (docs/QUALITY.md).

#include "../annotations/ReaderWindow.h"

#include "app/bookmarks/BookmarkModel.h"
#include "app/document/QpdfAnnotationReader.h"

#include <QElapsedTimer>
#include <QFontDatabase>

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <numbers>
#include <thread>
#include <vector>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <psapi.h>
#endif

namespace {

using namespace atlas::testing;

double megabytes(bool most) {
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS_EX memory{};
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof memory))
        return static_cast<double>(most ? memory.PeakPagefileUsage : memory.PrivateUsage) / (1024 * 1024);
#endif
    Q_UNUSED(most)
    return 0;
}

struct Clock final {
    QElapsedTimer timer;
    Clock() { timer.start(); }
    // Says it and holds it against a limit that only something gone wrong reaches.
    void tell(const char* what, qint64 limit) {
        const qint64 took = timer.elapsed();
        std::cout << "  " << what << ": " << took << " ms, " << static_cast<int>(megabytes(false)) << " MB\n" << std::flush;
        require(took <= limit, std::string{what} + " took " + std::to_string(took) + " ms.");
        timer.restart();
    }
};

void check(int pages, int comments, int points, qint64 slack) {
    std::cout << pages << " pages, " << comments << " comments, a drawing of " << points << " points\n";
    Clock clock;
    Reader r{[&](const QString& path) {
        QPdfWriter writer{path};
        writer.setPageSize(QPageSize{QPageSize::A5});
        writer.setResolution(72);
        QPainter painter{&writer};
        painter.setFont(QFont{QStringLiteral("Arial"), 10});
        for (int page = 0; page < pages; ++page) {
            if (page > 0) writer.newPage();
            for (int line = 0; line < 30; ++line)
                painter.drawText(30, 40 + 17 * line, QStringLiteral("Page %1 line %2: the reader finds the word again").arg(page + 1).arg(line + 1));
        }
        painter.end();
        clock.tell("writing the book", 60 * slack);
    }};
    clock.tell("opening it, to the first page", 5 * slack);
    waitFor([&] { return r.view->property("textReady").toBool(); }, "the text");
    clock.tell("its text", 10 * slack);

    BookmarkService service{fsPath(r.folder.filePath(QStringLiteral("library.sqlite3")))};
    BookmarkModel bookmarks;
    bookmarks.setService(&service);
    const QString pdf = r.folder.filePath(QStringLiteral("book.pdf"));
    bookmarks.attach(pdf, r.view->outline(), r.view->pageCount());
    waitFor([&] { return bookmarks.status() == QStringLiteral("editable"); }, "the bookmarks");
    clock.tell("its bookmarks", 10 * slack);

    std::vector<Annotation> many;
    for (int i = 0; i < comments; ++i) {
        Annotation a;
        a.page = static_cast<std::uint32_t>(i % pages);
        const double top = 0.05 + 0.08 * (i / pages % 10);
        switch (i % 4) {
        case 0: a.kind = Kind::highlight; a.quads = {quadFromRect({0.1, top, 0.6, top + 0.025})}; break;
        case 1: a.kind = Kind::note; a.rect = {0.8, top, 0.84, top + 0.03}; break;
        case 2: a.kind = Kind::rectangle; a.rect = {0.1, top, 0.5, top + 0.05}; break;
        default:
            a.kind = Kind::ink;
            a.strokes.emplace_back();
            for (int p = 0; p < 60; ++p) a.strokes.back().points.push_back({0.1 + 0.01 * p, top + 0.02 * std::sin(p * 0.3)});
        }
        a.contents = "Comment " + std::to_string(i);
        many.push_back(std::move(a));
    }
    Annotation drawing;
    drawing.kind = Kind::ink;
    constexpr int perStroke = 5000;
    for (int i = 0; i < points; ++i) {
        if (i % perStroke == 0) drawing.strokes.emplace_back();
        const double turn = 0.02 * i, out = 0.05 + 0.35 * i / points;
        drawing.strokes.back().points.push_back({0.5 + out * std::cos(turn), 0.5 + out * std::sin(turn)});
    }
    clock.timer.restart();
    require(r.notes->addAll(std::move(many)).size() == static_cast<std::size_t>(comments), "All are added.");
    clock.tell("adding the comments, until the window goes on", 2 * slack);
    require(!r.notes->add(drawing).empty(), "The big drawing is taken.");
    clock.tell("adding the drawing", slack);
    waitFor([&] { return !r.notes->storing(); }, "storing");
    clock.tell("storing all", 10 * slack);

    // One more line, as the hand feels it.
    qint64 worst = 0;
    r.pen(View::PencilTool, QColor{Qt::red}, 2);
    for (int i = 0; i < 10; ++i) {
        Annotation line;
        line.kind = Kind::ink;
        line.strokes = {{{{0.1, 0.05 + 0.01 * i}, {0.4, 0.05 + 0.01 * i}}, {}}};
        QElapsedTimer one;
        one.start();
        require(!r.notes->add(line).empty(), "One more.");
        QCoreApplication::processEvents();
        worst = std::max(worst, one.elapsed());
    }
    std::cout << "  one more line, the slowest of ten: " << worst << " ms\n";
    require(worst <= slack / 5, "One line keeps the hand waiting.");

    clock.timer.restart();
    qint64 longest = 0;
    for (int i = 0; i < 40; ++i) {
        QElapsedTimer one;
        one.start();
        r.view->goToPage(1 + (i * 7919) % pages);
        QCoreApplication::processEvents();
        longest = std::max(longest, one.elapsed());
    }
    clock.tell("40 jumps through the book", 4 * slack);
    std::cout << "  the longest the window stood still: " << longest << " ms\n";
    require(longest <= slack / 4, "The window stands still.");

    r.view->find(QStringLiteral("line 30"), 0);
    waitFor([&] { return !r.view->searching(); }, "searching");
    clock.tell("searching the whole book", 20 * slack);
    require(r.view->searchHits().size() == std::min(pages, 20000), "One on every page.");
    r.view->clearSearch();

    bool finished = false, good = false;
    QString why;
    QObject::connect(&bookmarks, &BookmarkModel::saveFinished, [&](bool ok, const QString& reason, bool changed, int, int, int) {
        if (changed) r.controller->acceptSavedFile(pdf);
        finished = true;
        good = ok;
        why = reason;
    });
    waitFor([&] { return !r.notes->storing(); }, "storing");
    clock.timer.restart();
    bookmarks.save(false, r.notes.get());
    QDeadlineTimer limit{600000};
    qint64 still = 0;
    while (!finished || r.notes->isSaving()) {
        require(!limit.hasExpired(), "The save ends.");
        QElapsedTimer one;
        one.start();
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        still = std::max(still, one.elapsed());
    }
    require(good, "It is saved: " + why.toStdString());
    clock.tell("saving", 60 * slack);
    std::cout << "  the longest the window stood still while saving: " << still << " ms\n";
    require(still <= slack, "The window stands still while saving.");
    const auto reading = QpdfAnnotationReader::read(QpdfInspector::locate(), pdf, {});
    require(reading.ok && reading.annotations.size() == static_cast<std::size_t>(comments) + 11, "All of them are in the PDF.");
    std::cout << "  most memory: " << static_cast<int>(megabytes(true)) << " MB\n";
}

// Other programs keep every core busy: pages and search must still get their turn.
void checkBusy() {
    // Windows Server gives every program long turns and none more to the window in front, so times say nothing there.
    if (QSysInfo::prettyProductName().contains(QStringLiteral("Server"))) {
        std::cout << "Not measured on Windows Server.\n";
        return;
    }
    unsigned busy = std::max(2U, std::thread::hardware_concurrency());
#ifdef Q_OS_WIN
    DWORD_PTR ours = 0, all = 0; // the cores this program may use
    if (GetProcessAffinityMask(GetCurrentProcess(), &ours, &all)) busy = static_cast<unsigned>(std::max(2, std::popcount(static_cast<quint64>(ours))));
#endif
    std::atomic<bool> enough{false};
    std::vector<std::thread> others;
    const struct Rest final {
        std::atomic<bool>& enough;
        std::vector<std::thread>& others;
        ~Rest() {
            enough = true;
            for (std::thread& one : others) one.join();
        }
    } rest{enough, others};
    for (unsigned i = 0; i < busy; ++i)
        others.emplace_back([&enough] { while (!enough) {} });
    Clock clock;
    Reader r{[&](const QString& path) {
        QPdfWriter writer{path};
        QPainter painter{&writer};
        painter.setFont(QFont{QStringLiteral("Arial"), 10});
        for (int page = 0; page < 20; ++page) {
            if (page > 0) writer.newPage();
            painter.drawText(300, 500, QStringLiteral("Page %1").arg(page + 1));
        }
        painter.end();
        clock.tell("writing a book beside busy programs", 20000);
    }};
    clock.tell("opening it", 5000); // 0.8 s; behind the others it took more than ten
    r.view->find(QStringLiteral("Page"), 0);
    waitFor([&] { return !r.view->searching(); }, "searching");
    clock.tell("searching it", 5000);
    require(r.view->searchHits().size() == 20, "One on every page.");
}

} // namespace

int main(int argc, char** argv) {
    QGuiApplication app{argc, argv};
    QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR") + QStringLiteral("/Fonts/arial.ttf"));
    try {
        if (app.arguments().contains(QStringLiteral("--busy"))) checkBusy();
        else if (app.arguments().contains(QStringLiteral("--full"))) check(5000, 10000, 100000, 1000000);
#ifdef NDEBUG
        else check(400, 800, 20000, 4000);
#else
        else check(20, 100, 5000, 20000); // many times slower without optimisation
#endif
    } catch (const std::exception& error) {
        std::cerr << "Big book test failed: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
