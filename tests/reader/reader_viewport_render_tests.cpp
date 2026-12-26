// N4.2 integration test: Qt PDF render worker + ReaderViewport in a real
// (offscreen, software-rendered) Qt Quick window. Generates its own PDF, so it
// needs no fixture files. Verifies that pages actually appear, navigation and
// zoom work, the source file is never locked and its bytes never change.

#include "app/platform/FreeMemory.h"
#include "app/reader/PdfRenderWorker.h"
#include "app/reader/ReaderController.h"
#include "app/reader/ReaderViewport.h"

#include <QBuffer>
#include <QColor>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QFontDatabase>
#include <QClipboard>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QPageSize>
#include <QPdfDocument>
#include <QPainter>
#include <QPdfWriter>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QUrl>

#include <cmath>
#include <cstdlib>
#include <algorithm>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <psapi.h>
#endif

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

bool waitFor(const std::function<bool()>& condition, int timeoutMs = 10000) {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        if (condition()) return true;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    return condition();
}

void settle(int ms) {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
}

QByteArray sha256(const QString& path) {
    QFile file{path};
    if (!file.open(QIODevice::ReadOnly)) return {};
    return QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256);
}

const int kPages = qEnvironmentVariableIsSet("ATLAS_LONG_BOOK") ? 2000 : 60;

// The offscreen platform on Windows may see no system fonts, which would
// leave the generated book without text; load Arial explicitly when present.
QFont bookFont() {
    static const QString family = [] {
        const int id = QFontDatabase::addApplicationFont(QStringLiteral("C:/Windows/Fonts/arial.ttf"));
        return id >= 0 ? QFontDatabase::applicationFontFamilies(id).value(0) : QString{};
    }();
    return family.isEmpty() ? QFont{} : QFont{family};
}

void writeBook(const QString& path) {
    QPdfWriter writer{path};
    writer.setPageSize(QPageSize{QPageSize::A4});
    writer.setResolution(72);
    QPainter painter{&writer};
    for (int page = 1; page <= kPages; ++page) {
        if (page > 1) writer.newPage();
        // A solid red block near the top-left of every page is easy to detect.
        painter.fillRect(QRect{40, 40, 160, 160}, QColor{220, 20, 20});
        QFont font = bookFont();
        font.setPixelSize(48);
        painter.setFont(font);
        painter.drawText(QRect{0, 300, 595, 80}, Qt::AlignCenter, QStringLiteral("Page %1").arg(page));
    }
}

// A page of a size that is not whole, as Word makes them, with marks of ink and two yellow notes of the PDF.
QByteArray oddPage(int turn) {
    QByteArray ink;
    for (int y = 20; y < 830; y += 45) for (int x = 15; x < 580; x += 40) ink += QByteArray::number(x + y % 7) + ' ' + QByteArray::number(y) + " 11 13 re f\n";
    const auto note = [](int y) {
        const QByteArray low = QByteArray::number(y), high = QByteArray::number(y + 30);
        return "<</Type/Annot/Subtype/Square/F 4/Rect[100 " + low + " 300 " + high + "]/AP<</N 6 0 R>>>>";
    };
    QByteArray pdf{"%PDF-1.7\n"};
    QByteArrayList objects{"<</Type/Catalog/Pages 2 0 R>>", "<</Type/Pages/Kids[3 0 R]/Count 1>>",
                           "<</Type/Page/Parent 2 0 R/MediaBox[0 0 595.32 841.92]/Rotate " + QByteArray::number(turn) + "/Contents 5 0 R/Annots[" + note(60) + note(760) + "]>>", "null",
                           "<</Length " + QByteArray::number(ink.size()) + ">>stream\n" + ink + "endstream",
                           "<</Type/XObject/Subtype/Form/BBox[0 0 200 30]/Length 25>>stream\n1 1 0 rg 0 0 200 30 re f \nendstream"};
    QByteArray table{"xref\n0 7\n0000000000 65535 f \n"};
    for (int i = 0; i < objects.size(); ++i) {
        table += QByteArray::number(pdf.size()).rightJustified(10, '0') + " 00000 n \n";
        pdf += QByteArray::number(i + 1) + " 0 obj\n" + objects[i] + "\nendobj\n";
    }
    const auto at = QByteArray::number(pdf.size());
    return pdf + table + "trailer<</Size 7/Root 1 0 R>>\nstartxref\n" + at + "\n%%EOF\n";
}

// A part of a page drawn by itself lies where it is in the whole page, with the same notes.
void checkParts() {
    for (const int turn : {0, 90}) {
        QByteArray bytes = oddPage(turn);
        QBuffer buffer{&bytes};
        require(buffer.open(QIODevice::ReadOnly), "The page.");
        QPdfDocument book;
        book.load(&buffer);
        require(book.status() == QPdfDocument::Status::Ready, "The page must open.");
        const QSizeF points = book.pagePointSize(0);
        const QSize whole{qRound(points.width() * 6), qRound(points.height() * 6)};
        const atlas::annotations::Rect top{0, 0, 1, 0.13}, bottom{0, 0.87, 1, 1}, left{0, 0, 0.13, 1}, right{0.87, 0, 1, 1}, off{2, 2, 3, 3};
        std::vector<atlas::annotations::PagePaint> paints(6);
        paints[1].mask = {top};
        paints[2].mask = {bottom, off};
        paints[3].mask = {left};
        paints[4].mask = {top, bottom, left, right};
        paints[4].keep = {bottom, right};
        paints[5].mask = {right};
        for (std::size_t i = 0; i < paints.size(); ++i) {
            const QImage page = atlas::app::renderPage(book, 0, whole, 0, &paints[i]).convertToFormat(QImage::Format_RGB32);
            for (const QPointF at : {QPointF{0.02, 0.02}, QPointF{0.65, 0.02}, QPointF{0.02, 0.75}, QPointF{0.7, 0.75}, QPointF{0.4, 0.4}}) {
                const QRect part{qRound(whole.width() * at.x()), qRound(whole.height() * at.y()), 900, 850};
                const QImage own = atlas::app::renderPage(book, 0, whole, 0, &paints[i], {}, part).convertToFormat(QImage::Format_RGB32);
                require(own.size() == part.size(), "The part's size.");
                int wrong = 0;
                for (int y = 1; y + 1 < part.height(); ++y) {
                    for (int x = 1; x + 1 < part.width(); ++x) {
                        const auto alike = [&](int dx, int dy) { // half a pixel is allowed: an edge may lie one beside
                            const QRgb a = own.pixel(x, y), b = page.pixel(part.x() + x + dx, part.y() + y + dy);
                            return std::abs(qRed(a) - qRed(b)) < 130 && std::abs(qBlue(a) - qBlue(b)) < 130;
                        };
                        wrong += !alike(0, 0) && !alike(1, 0) && !alike(-1, 0) && !alike(0, 1) && !alike(0, -1);
                    }
                }
                require(wrong == 0, "A part of a page must be the same as in the whole page: turned " + std::to_string(turn) + ", paint " + std::to_string(i) + ", at " +
                                        std::to_string(at.x()) + " " + std::to_string(at.y()) + ", wrong " + std::to_string(wrong));
            }
        }
    }
}

int countRed(const QImage& image) {
    int red = 0;
    for (int y = 0; y < image.height(); y += 2) {
        for (int x = 0; x < image.width(); x += 2) {
            const QColor c = image.pixelColor(x, y);
            if (c.red() > 180 && c.green() < 80 && c.blue() < 80) ++red;
        }
    }
    return red;
}

} // namespace

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    QGuiApplication app{argc, argv};

    try {
        checkParts();
        QTemporaryDir dir;
        require(dir.isValid(), "A temporary directory is required.");
        const QString source = dir.filePath(QStringLiteral("long book.pdf"));
        writeBook(source);
        const QByteArray before = sha256(source);
        require(!before.isEmpty(), "The generated PDF must exist.");

        atlas::app::ReaderController controller{
            std::filesystem::path{dir.filePath(QStringLiteral("profile")).toStdWString()}};
        controller.openLocalFile(QUrl::fromLocalFile(source));
        require(waitFor([&] {
                    return controller.data(controller.index(0), atlas::app::ReaderController::StatusRole)
                               .toString() == QStringLiteral("ready");
                }),
                "The session must reach ready state.");
        const auto sessionId =
            controller.data(controller.index(0), atlas::app::ReaderController::SessionIdRole)
                .toULongLong();

        QQuickWindow window;
        window.resize(800, 600);
        window.setColor(QColor{233, 230, 222});
        // Offset the viewport so placement and clipping in item space are tested.
        auto* header = new QQuickItem{window.contentItem()};
        header->setSize({800, 120});
        auto* viewport = new atlas::app::ReaderViewport{window.contentItem()};
        viewport->setPosition({0, 120});
        viewport->setSize({800, 480});
        viewport->setController(&controller);
        viewport->setSessionId(sessionId);
        viewport->setActive(true);
        window.show();

        require(waitFor([&] { return viewport->pageCount() == kPages && !viewport->loading(); }),
                "The viewport must load every page geometry.");
        require(viewport->errorKey().isEmpty(), "Opening for rendering must not fail.");
        require(viewport->fitMode() == atlas::app::ReaderViewport::FitMode::Width &&
                    viewport->zoom() > 0.5 && viewport->zoom() < 2.0,
                "A new document opens fitted to the width.");
        require(viewport->currentPage() == 1 && viewport->contentY() == 0.0,
                "A new document opens at its first page.");
        require(viewport->contentHeight() > kPages * 480.0,
                "Content height must cover every page.");

        settle(800);
        QImage frame = window.grabWindow();
        const int redFirst = countRed(frame.copy(0, 120, 800, 480));
        require(redFirst > 500, "The first page must be rendered inside the viewport.");
        require(countRed(frame.copy(0, 0, 800, 120)) == 0,
                "Rendering must stay clipped to the viewport (nothing drawn over the header).");

        // At any zoom the page on the screen is the page as it is drawn at that size, pixel
        // for pixel. Drawn larger and pressed together, every letter is soft.
        {
            QPdfDocument book;
            require(book.load(source) == QPdfDocument::Error::None, "The book must open for the comparison.");
            const auto asDrawn = [&](double zoom, int aside) {
                const QImage seen = window.grabWindow().convertToFormat(QImage::Format_RGB32);
                const double scale = zoom * 96.0 / 72.0 * window.effectiveDevicePixelRatio();
                const QSizeF points = book.pagePointSize(0);
                const QSize whole{qRound(points.width() * scale), qRound(points.height() * scale)};
                // Its place on the screen: the only one where all of it agrees.
                const QRect part{whole.width() / 2 - 100 + aside, qRound(330 * scale), 200, std::min(qRound(40 * scale), 300)}; // the words
                QImage wanted{part.size(), QImage::Format_RGB32};
                wanted.fill(Qt::white);
                QPainter{&wanted}.drawImage(QPoint{0, 0}, book.render(0, whole), part);
                int inked = 0; // the row with the most ink, to see at once that a place is wrong
                for (int row = 0, most = 0; row < part.height(); ++row) {
                    int ink = 0;
                    for (int x = 0; x < part.width(); ++x) ink += qGray(wanted.pixel(x, row)) < 128;
                    if (ink > most) most = ink, inked = row;
                }
                const auto at = [&](int x, int y) {
                    for (int i = 0; i < part.height(); ++i) {
                        const int row = (inked + i) % part.height();
                        const auto* one = seen.constScanLine(y + row) + x * 4;
                        const auto* other = wanted.constScanLine(row);
                        for (int b = 0; b < part.width() * 4; ++b)
                            if (b % 4 != 3 && std::abs(one[b] - other[b]) > 3) return false; // the engine rounds a part of a page a little differently
                    }
                    return true;
                };
                bool found = false;
                const QPointF place = (viewport->position() + viewport->pageFrame(0).topLeft()) * window.effectiveDevicePixelRatio() + part.topLeft();
                for (int y = 0; y + part.height() <= seen.height() && !found; ++y)
                    for (int x = 0; x + part.width() <= seen.width() && !found; ++x)
                        found = at(x, y) && std::abs(x - place.x()) <= 1 && std::abs(y - place.y()) <= 1; // where the page is
                if (!found && qEnvironmentVariableIsSet("ATLAS_KEEP_PICTURES")) {
                    seen.save(qEnvironmentVariable("ATLAS_KEEP_PICTURES") + QStringLiteral("/seen.png"));
                    wanted.save(qEnvironmentVariable("ATLAS_KEEP_PICTURES") + QStringLiteral("/wanted.png"));
                }
                return wanted.pixel(0, 0) == 0xffffffff && wanted != wanted.flipped() && found;
            };
            viewport->setY(121); // between two pixels when Windows enlarges
            for (const double zoom : {1.0, 1.23, 0.77, 1.61, 11.0 / window.effectiveDevicePixelRatio()}) { // at the last one a page is too large for one picture
                viewport->setZoom(zoom);
                if (zoom < 3) viewport->showPage(1, 0.3);
                else viewport->centreOn(1, 0.5, 340.0 / 842);
                settle(800);
                require(asDrawn(zoom, 0), "A page must be shown just as it is drawn, at zoom " + std::to_string(zoom));
            }
            // There, the part in view is sharp by itself. It must follow the view sideways,
            // take new colours, and never show another place when it cannot be made.
            const double large = 11.0 / window.effectiveDevicePixelRatio();
            const double aside = 900 / window.effectiveDevicePixelRatio(); // out of the part, still in the words
            viewport->setContentX(viewport->contentX() + aside);
            settle(800);
            require(asDrawn(large, 900), "Moved sideways, the page must be sharp again.");
            viewport->centreOn(1, 0.5, 0.8); // where the page is empty
            const auto paper = [&] {
                const QImage seen = window.grabWindow();
                return seen.pixelColor(seen.width() / 2, seen.height() - 20);
            };
            viewport->setOwnColors({QColor{255, 240, 200}, QColor{20, 20, 20}});
            viewport->setReadingColors(5);
            const auto isPaper = [&](const QColor& color) { return waitFor([&] { return paper() == color; }, 30000); };
            require(isPaper({255, 240, 200}), "The part in view takes the colours of the paper.");
            viewport->setOwnColors({QColor{180, 220, 180}, QColor{20, 20, 20}});
            require(isPaper({180, 220, 180}), "And new ones.");
            // Changed again at any moment while the page is drawn, as when a colour is being chosen.
            viewport->setZoom(5.5 / window.effectiveDevicePixelRatio()); // one picture for the page
            viewport->centreOn(1, 0.5, 0.8);
            settle(1500);
            for (int moment = 40; moment <= 440; moment += 40) {
                const QColor early{200, 200, 100 + moment / 10}, late{100 + moment / 10, 200, 200};
                viewport->setOwnColors({early, QColor{20, 20, 20}});
                settle(moment);
                viewport->setOwnColors({late, QColor{20, 20, 20}});
                require(isPaper(late), "Colours changed after " + std::to_string(moment) + " ms.");
            }
            viewport->setZoom(large);
            viewport->centreOn(1, 0.5, 0.8);
            viewport->setReadingColors(0);
            settle(800);
            atlas::app::setFreeMemoryForTesting(0);
            viewport->centreOn(1, 120.0 / 595, 120.0 / 842); // inside the red block
            settle(800);
            const QImage red = window.grabWindow();
            atlas::app::setFreeMemoryForTesting({});
            require(countRed(red) > (red.width() / 2) * (red.height() / 2) * 6 / 10, "Without memory for the sharp part, the right place is shown, only softer.");
            viewport->setFitMode(atlas::app::ReaderViewport::FitMode::Width);
            viewport->setY(120);
            settle(400);
        }

        viewport->goToPage(45);
        require(viewport->currentPage() == 45, "Jumping must land on the requested page.");
        settle(800);
        frame = window.grabWindow();
        require(countRed(frame.copy(0, 120, 800, 480)) > 500, "The jumped-to page must render.");

        viewport->setZoom(viewport->zoom() * 2.0);
        require(viewport->fitMode() == atlas::app::ReaderViewport::FitMode::None,
                "A manual zoom leaves fit mode.");
        require(viewport->currentPage() == 45, "Zooming must keep the current page in view.");

        viewport->setFitMode(atlas::app::ReaderViewport::FitMode::Page);
        settle(500);
        require(viewport->currentPage() == 45 && viewport->zoom() < 1.0,
                "Fit page must show the whole current page.");

        viewport->goToPage(kPages + 10);
        require(viewport->currentPage() == kPages, "Jumping past the end clamps to the last page.");
        require(viewport->canGoBack(), "Page jumps must be recorded for Previous View.");
        viewport->goBack();
        require(viewport->currentPage() == 45, "Previous View must return to the page before the jump.");
        require(viewport->canGoForward(), "Previous View must enable Next View.");
        viewport->goForward();
        require(viewport->currentPage() == kPages, "Next View must return to the jump target.");
        viewport->nextPage();
        viewport->previousPage();
        viewport->goBack();
        require(viewport->currentPage() == 45, "Next/previous page must not be recorded as jumps.");

        viewport->setPageDisplay(0); // Single Page
        viewport->goToPage(10);
        for (int i = 0; i < 40 && viewport->currentPage() == 10; ++i) viewport->scrollByPages(1.0);
        require(viewport->currentPage() == 11, "Single Page mode must turn to the next page at the end of a page.");
        viewport->setPageDisplay(2); // Facing
        viewport->goToPage(1);
        viewport->nextPage();
        require(viewport->currentPage() == 3, "Facing mode must turn a whole spread.");
        // Two pages too wide for the view: the page asked for is the one that is seen.
        const double fitted = viewport->zoom();
        for (const bool rightToLeft : {false, true}) {
            viewport->setRightToLeft(rightToLeft);
            viewport->setZoom(fitted * 1.9);
            for (const int page : {5, 6, 9}) {
                viewport->goToPage(page);
                const QRectF seen = viewport->partInView(page);
                require(seen.width() > 0.9, "Page " + std::to_string(page) + " of a wide spread must come into view, seen: " + std::to_string(seen.width()));
            }
            viewport->setPageDisplay(1);
            viewport->goToPage(6);
            viewport->setPageDisplay(2);
            require(viewport->partInView(viewport->currentPage()).width() > 0.9, "Changing to two pages keeps the page that was read in view.");
        }
        viewport->setRightToLeft(false);
        viewport->setZoom(fitted);
        viewport->setCoverPage(true);
        viewport->goToPage(1);
        viewport->nextPage();
        require(viewport->currentPage() == 2, "With a cover page the first spread starts at page 2.");
        // The last page is reached and left again in every layout, and Next knows it.
        viewport->goToPage(kPages);
        require(viewport->currentPage() >= kPages - 1 && !viewport->hasNextPage() && viewport->hasPreviousPage(),
                "The last spread has nothing after it.");
        viewport->setCoverPage(false);
        viewport->setPageDisplay(0);
        viewport->setFitMode(atlas::app::ReaderViewport::FitMode::Page);
        viewport->goToPage(kPages);
        require(viewport->currentPage() == kPages && !viewport->hasNextPage(), "Single Page reaches the last page.");
        viewport->goToPage(1);
        require(viewport->currentPage() == 1 && viewport->hasNextPage() && !viewport->hasPreviousPage(),
                "The first page has nothing before it.");
        viewport->setPageDisplay(1);

        // Previous View brings back the zoom, the part of the page and the layout.
        viewport->goToPage(30);
        viewport->setZoom(3.0);
        viewport->setContentX(200);
        viewport->setContentY(viewport->contentY() + 300);
        const qreal down = viewport->contentY();
        viewport->goToPage(60);
        viewport->setPageDisplay(0);
        viewport->setFitMode(atlas::app::ReaderViewport::FitMode::Page);
        viewport->goBack();
        require(viewport->currentPage() == 30 && std::abs(viewport->zoom() - 3.0) < 0.001 && viewport->pageDisplay() == 1,
                "Previous View returns to the page at its zoom and layout.");
        require(std::abs(viewport->contentY() - down) < 40 && std::abs(viewport->contentX() - 200) < 2, "And to the same part of it.");
        viewport->goForward();
        require(viewport->currentPage() == 60 && viewport->pageDisplay() == 0, "Next View undoes it.");
        // Where a book opens is not a jump.
        viewport->setPageDisplay(1);
        viewport->setFitMode(atlas::app::ReaderViewport::FitMode::Width);
        viewport->showPage(12, 0.5);
        const QVariantMap place = viewport->placeInPage();
        require(viewport->currentPage() == 12 && std::abs(place.value(QStringLiteral("down")).toDouble() - 0.5) < 0.01,
                "A place inside a page is shown and read back.");
        // Another layout keeps the part of the page being read.
        viewport->setPageDisplay(0);
        require(viewport->currentPage() == 12 && std::abs(viewport->placeInPage().value(QStringLiteral("down")).toDouble() - 0.5) < 0.05,
                "Changing the layout keeps the place in the page.");
        viewport->setPageDisplay(1);
        // Several pages in view: the last ones can still be the current page.
        viewport->setZoom(0.25);
        viewport->goToPage(kPages);
        require(viewport->currentPage() == kPages && !viewport->hasNextPage(), "The last page is current though it is not at the top.");
        viewport->previousPage();
        require(viewport->currentPage() == kPages - 1, "One page back from there.");
        viewport->setContentY(0);
        require(viewport->currentPage() == 1, "At the start, the first page.");
        viewport->setContentY(viewport->contentHeight());
        require(viewport->currentPage() == kPages, "Scrolled to the end, the last page.");
        // The second page of a spread can be the current one.
        viewport->setPageDisplay(2);
        viewport->goToPage(8);
        require(viewport->currentPage() == 8, "Page 8 beside page 7.");
        // A whole page in view: small touchpad steps and AutoScroll do not race through the book.
        viewport->setPageDisplay(0);
        viewport->setFitMode(atlas::app::ReaderViewport::FitMode::Page);
        viewport->goToPage(20);
        const auto wheel = [&](int angle) {
            const QPointF at{400, 300};
            QWheelEvent event{at, window.mapToGlobal(at), {}, {0, angle}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false};
            QGuiApplication::sendEvent(&window, &event);
        };
        for (int i = 0; i < 40; ++i) wheel(-15);
        require(viewport->currentPage() == 21, "One stroke on a touchpad turns one page.");
        settle(260);
        wheel(-120);
        wheel(-120);
        require(viewport->currentPage() == 23, "Each notch of a wheel turns its own page.");
        viewport->toggleAutoScroll();
        settle(600);
        require(viewport->autoScrolling() && viewport->currentPage() == 23, "AutoScroll leaves time to read the page.");
        viewport->setActive(false);
        require(!viewport->autoScrolling(), "It stops when the book is left.");
        viewport->setActive(true);
        // The Hand turns a page by a clear pull, once for each drag.
        const auto drag = [&](qreal dy) {
            const auto send = [&](QEvent::Type type, qreal y, Qt::MouseButtons buttons) {
                const QPointF at{400, y};
                QMouseEvent event{type, at, at, window.mapToGlobal(at), Qt::LeftButton, buttons, Qt::NoModifier};
                QGuiApplication::sendEvent(&window, &event);
            };
            send(QEvent::MouseButtonPress, 340, Qt::LeftButton);
            for (int i = 1; i <= 10; ++i) send(QEvent::MouseMove, 340 + dy * i / 10, Qt::LeftButton);
            send(QEvent::MouseButtonRelease, 340 + dy, Qt::NoButton);
        };
        drag(30);
        require(viewport->currentPage() == 23, "A small pull does not turn the page.");
        drag(-150);
        require(viewport->currentPage() == 24, "Up: the next page.");
        drag(180);
        require(viewport->currentPage() == 23, "Down: the page before, once.");
        viewport->setPageDisplay(1);
        viewport->setFitMode(atlas::app::ReaderViewport::FitMode::Width);
        // Without gaps the pages touch, and the place in the book stays.
        viewport->goToPage(12);
        const qreal apart = viewport->contentY();
        viewport->setProperty("pageGap", 0.0);
        require(viewport->currentPage() == 12 && viewport->contentY() < apart - 100, "Eleven gaps less.");
        viewport->setProperty("pageGap", 12.0);
        require(viewport->currentPage() == 12 && std::abs(viewport->contentY() - apart) < 1.0, "And back.");
        // The reader's own colours: paper and ink as chosen, and whether the paper is dark.
        atlas::app::setOwnReadingColors(qRgb(10, 20, 30), qRgb(200, 210, 220));
        require(atlas::app::readingColor(Qt::white, atlas::app::kOwnColors) == QColor(10, 20, 30) && atlas::app::readingColor(Qt::black, atlas::app::kOwnColors) == QColor(200, 210, 220)
                    && atlas::app::isDarkPaper(atlas::app::kOwnColors) && !atlas::app::isDarkPaper(4) && atlas::app::isDarkPaper(2), "Own colours.");
        // Inverted turns every colour to its opposite. Black on white drops greys and keeps the yellow of a highlight.
        require(atlas::app::readingColor(QColor(255, 200, 0), atlas::app::kInverted) == QColor(0, 55, 255) && atlas::app::isDarkPaper(atlas::app::kInverted), "Inverted.");
        require(atlas::app::readingColor(QColor(90, 90, 90), 7) == QColor(Qt::black) && atlas::app::readingColor(QColor(240, 235, 225), 7) == QColor(Qt::white)
                    && atlas::app::readingColor(QColor(255, 237, 0), 7) == QColor(255, 237, 0) && !atlas::app::isDarkPaper(7), "Black on white.");
        // A quick pull goes on after the button is up; a click, or a page held still first, stops it.
        const auto pull = [&](int rest) {
            const auto send = [&](QEvent::Type type, qreal y, Qt::MouseButtons buttons) {
                const QPointF at{400, y};
                QMouseEvent event{type, at, at, window.mapToGlobal(at), Qt::LeftButton, buttons, Qt::NoModifier};
                QGuiApplication::sendEvent(&window, &event);
            };
            viewport->goToPage(20);
            settle(60);
            send(QEvent::MouseButtonPress, 400, Qt::LeftButton);
            for (int i = 1; i <= 8; ++i) { settle(8); send(QEvent::MouseMove, 400 - 20 * i, Qt::LeftButton); }
            settle(rest);
            send(QEvent::MouseButtonRelease, 240, Qt::NoButton);
            const qreal let = viewport->contentY();
            settle(200);
            return viewport->contentY() - let;
        };
        require(pull(0) > 40, "The page glides on.");
        const qreal gliding = viewport->contentY();
        wheel(-120);
        const qreal stopped = viewport->contentY();
        settle(150);
        require(stopped > gliding && viewport->contentY() == stopped, "The wheel ends the glide.");
        settle(260);
        require(pull(150) == 0, "Held still before it is let go, it stays.");
        viewport->setProperty("glides", false);
        settle(260);
        require(pull(0) == 0, "Without animations nothing glides.");
        viewport->setProperty("glides", true);
        settle(260);

        // N4.5 text: info, search (incl. whole words), selection, word count.
        require(waitFor([&] { return viewport->textReady(); }), "Document text information must arrive.");
        require(viewport->hasText(), "Document text must be detected.");
        require(viewport->pageLabels().size() == kPages,
                "Page labels must be read (got " + std::to_string(viewport->pageLabels().size()) + ").");
        if (kPages >= 1000) {
#ifdef Q_OS_WIN
            // Actual Windows private committed bytes during repeated navigation,
            // including render/text workers; a cache bookkeeping counter would miss them.
            const auto privateBytes = [] {
                PROCESS_MEMORY_COUNTERS_EX counters{};
                require(GetProcessMemoryInfo(GetCurrentProcess(),
                            reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters)) != 0,
                        "Windows memory measurement succeeds.");
                return static_cast<std::size_t>(counters.PrivateUsage);
            };
            std::vector<std::size_t> memory;
            for (int batch = 0; batch < 8; ++batch) {
                for (int jump = 0; jump < 50; ++jump) {
                    viewport->goToPage(1 + ((batch * 50 + jump) * 17) % kPages);
                    settle(35);
                }
                settle(150);
                memory.push_back(privateBytes());
            }
            std::cout << "2000-page navigation private MiB (50 jumps per sample):";
            for (const auto bytes : memory) std::cout << ' ' << bytes / (1024 * 1024);
            std::cout << '\n';
            const auto latePeak = *std::max_element(memory.begin() + 4, memory.end());
            require(latePeak <= memory[3] + 96ULL * 1024ULL * 1024ULL,
                    "After 200 warm-up jumps, 200 more jumps stay within 96 MiB growth.");
#endif
            std::vector<double> samples;
            for (int i = 0; i < 100; ++i) {
                QElapsedTimer measurement;
                measurement.start();
                viewport->find(QStringLiteral("Page %1").arg(1 + (i * 97) % kPages), 2);
                require(waitFor([&] { return !viewport->searching(); }, 30000), "Long-book search completes.");
                require(viewport->searchHits().size() == 1, "Long-book unique hit.");
                samples.push_back(static_cast<double>(measurement.nsecsElapsed()) / 1000000.0);
            }
            std::sort(samples.begin(), samples.end());
            std::cout << "Search 2000 pages, 100 warm sequential queries: p50_ms=" << samples[49]
                      << " p95_ms=" << samples[94] << " p99_ms=" << samples[98] << '\n';
            viewport->find(QStringLiteral("Page"), 0);
            viewport->clearSearch();
            settle(100);
            require(!viewport->searching() && viewport->searchHits().isEmpty(), "Cancelled long search stays empty.");
        }
        viewport->find(QStringLiteral("page 42"), 2);
        require(waitFor([&] { return !viewport->searching() && !viewport->searchHitPlace().isEmpty(); }), "Search must finish.");
        require(viewport->searchHits().size() == 1 && viewport->currentPage() == 42,
                "Search must find the single match and show its page.");
        viewport->find(QStringLiteral("PAGE"), 0);
        require(waitFor([&] { return !viewport->searching() && !viewport->searchHitPlace().isEmpty(); }), "Search must finish.");
        require(viewport->searchHits().size() == kPages, "Case-insensitive search must find every page.");
        viewport->clearSearch();
        viewport->setPageDisplay(0);
        viewport->goToPage(3);
        viewport->find(QStringLiteral("page 42"), 2);
        require(waitFor([&] { return !viewport->searching() && !viewport->searchHitPlace().isEmpty(); }) && viewport->currentPage() == 42,
                "In Single Page view a search shows the page of its match.");
        viewport->clearSearch();
        viewport->setPageDisplay(1);
        viewport->goToPage(20);
        viewport->find(QStringLiteral("page"), 0);
        require(waitFor([&] { return !viewport->searching() && !viewport->searchHitPlace().isEmpty(); }) && viewport->currentPage() == 20,
                "A search starts at the page being read, not at the start of the book.");
        viewport->find(QStringLiteral("PAGE"), 1);
        require(waitFor([&] { return !viewport->searching(); }) && viewport->searchHits().isEmpty(),
                "Match Case must not match different case.");
        // Typed letter by letter, the search starts at the same page each time and is one step back.
        viewport->goToPage(20);
        for (const auto* typed : {"pa", "pag", "page"}) viewport->findTyped(QString::fromLatin1(typed), 0);
        require(waitFor([&] { return !viewport->searching() && !viewport->searchHitPlace().isEmpty(); }) && viewport->currentPage() == 20, "While typing, from where it began.");
        viewport->findTyped(QStringLiteral("page 33"), 2);
        require(waitFor([&] { return !viewport->searching() && !viewport->searchHitPlace().isEmpty(); }) && viewport->currentPage() == 33, "On to page 33.");
        viewport->goBack();
        require(viewport->currentPage() == 20, "One step back is where the typing began.");
        viewport->findAt(QStringLiteral("page"), 0, 41, 0);
        require(waitFor([&] { return !viewport->searching() && !viewport->searchHitPlace().isEmpty(); }) && viewport->currentPage() == 42 && viewport->searchHits().at(viewport->searchIndex()).toMap().value(QStringLiteral("page")).toInt() == 41,
                "A result chosen elsewhere is the current one.");
        // A result that the Find bar would cover is brought out from under it.
        viewport->clearSearch();
        viewport->find(QStringLiteral("page"), 0);
        require(waitFor([&] { return !viewport->searching(); }), "The search ends.");
        viewport->showSearchHit(20);
        require(waitFor([&] { return !viewport->searchHitPlace().isEmpty(); }), "Its place is looked up.");
        const QRectF shownAt = viewport->searchHitPlace();
        require(!shownAt.isEmpty() && viewport->boundingRect().contains(shownAt), "Where the result is.");
        viewport->setProperty("covered", shownAt.adjusted(-5, -20, 200, 10));
        viewport->showSearchHit(20);
        require(!viewport->property("covered").toRectF().intersects(viewport->searchHitPlace()) && viewport->boundingRect().contains(viewport->searchHitPlace()), "Not under the bar.");
        viewport->setProperty("covered", QRectF{});
        viewport->find(QStringLiteral("page"), atlas::reader::kSearchNoText);
        require(!viewport->searching() && viewport->searchHits().isEmpty() && viewport->searchQuery() == QStringLiteral("page"), "Without the text there are no results in it.");
        viewport->find(QStringLiteral("page"), 0);
        viewport->stopSearch();
        const auto kept = viewport->searchHits().size();
        settle(100);
        require(!viewport->searching() && viewport->searchHits().size() == kept, "Stopped, nothing more comes in.");
        viewport->clearSearch();
        viewport->goToPage(7);
        viewport->selectAllOnPage();
        require(waitFor([&] { return viewport->selectedText().contains(QStringLiteral("Page 7")); }),
                "Selecting a page must return its text.");
        int words = -1;
        QVariantMap parts;
        QObject::connect(viewport, &atlas::app::ReaderViewport::wordCountReady, viewport,
                         [&](int, const QVariantMap& p) { parts = p; words = p.value(QStringLiteral("book")).toMap().value(QStringLiteral("words")).toInt(); });
        viewport->requestWordCount();
        require(waitFor([&] { return words >= 0; }) && words == kPages * 2, "Word Count must count every word.");
        const QVariantMap onPage{{QStringLiteral("words"), 2}, {QStringLiteral("characters"), 5}, {QStringLiteral("withSpaces"), 6}, {QStringLiteral("lines"), 1}};
        require(parts.value(QStringLiteral("page")).toMap() == onPage && parts.value(QStringLiteral("selection")).toMap() == onPage, "It counts the page and the marked words too.");
        require(viewport->goToLabel(QStringLiteral("33")) && viewport->currentPage() == 33,
                "Going to a page by label or number must work.");
        require(waitFor([&] { return viewport->pageText().contains(QStringLiteral("Page 33")); }),
                "Screen readers must get the current page's text.");
        require(viewport->goToLabel(QStringLiteral("\u06F1\u06F2")) && viewport->currentPage() == 12, "Urdu digits.");
        require(viewport->goToLabel(QStringLiteral("\u0661\u0663")) && viewport->currentPage() == 13, "Arabic digits.");
        require(!viewport->goToLabel(QStringLiteral("99999")) && viewport->currentPage() == 13, "There is no such page.");
        require(viewport->pagesIn(QStringLiteral("1, 5-9, 12")) == QList<int>({1, 1, 5, 9, 12, 12}), "A range of pages.");
        require(viewport->pagesIn(QStringLiteral("\u06F3\u060C \u0664 - \u0666,")) == QList<int>({3, 3, 4, 6}), "In Arabic and Urdu digits.");
        require(viewport->pagesIn(QStringLiteral("30-")) == QList<int>({30, viewport->pageCount()}), "To the end of the book.");
        require(viewport->pagesIn({}).isEmpty() && viewport->pagesIn(QStringLiteral("9-5")).isEmpty()
                    && viewport->pagesIn(QStringLiteral("1, x")).isEmpty() && viewport->pagesIn(QStringLiteral("1, 99999")).isEmpty(),
                "What cannot be read gives nothing.");
        require(viewport->selectedTypeSize() > 6 && viewport->selectedTypeSize() < 72, "The size of the selected words, got " + std::to_string(viewport->selectedTypeSize()));
        viewport->clearSelection();
        require(viewport->selectedTypeSize() == 0, "Nothing selected has no size.");
        // Garbage destinations (NaN, off-page) fall back to the top of the target page.
        const auto target = [](int page, double fy, QVariantMap more = {}) {
            more.insert(QStringLiteral("page"), page);
            more.insert(QStringLiteral("fx"), 0.0);
            more.insert(QStringLiteral("fy"), fy);
            return more;
        };
        using View = atlas::app::ReaderViewport;
        viewport->goToPlace(target(4, std::nan("")));
        require(viewport->currentPage() == 5, "An unusable destination must still reach its page.");
        viewport->setZoom(1.0);
        viewport->goToPlace(target(6, 0.2, {{QStringLiteral("zoom"), 1.5}}));
        require(viewport->currentPage() == 7 && std::abs(viewport->zoom() - 1.5) < 1e-6, "A link can ask for a zoom.");
        viewport->goToPlace(target(7, 0, {{QStringLiteral("fit"), QStringLiteral("width")}}));
        require(viewport->fitMode() == View::FitMode::Width, "Or for the width.");
        viewport->goToPlace(target(8, 0, {{QStringLiteral("fit"), QStringLiteral("height")}}));
        require(viewport->fitMode() == View::FitMode::Height && viewport->currentPage() == 9, "Or for the height.");
        viewport->goBack();
        require(viewport->fitMode() == View::FitMode::Width && viewport->currentPage() == 8, "Previous View brings the zoom back too.");
        viewport->goToPlace(target(9, 0.5, {{QStringLiteral("fit"), QStringLiteral("box")}, {QStringLiteral("box"), QRectF{0.25, 0.5, 0.25, 0.1}}}));
        require(viewport->fitMode() == View::FitMode::None && viewport->zoom() > 1.5 && viewport->currentPage() == 10, "Or for one part of a page.");
        viewport->setZoom(1.0);
        viewport->goToPlace(target(10, 0.3, {{QStringLiteral("fit"), QStringLiteral("visible")}}));
        require(waitFor([&] { return std::abs(viewport->zoom() - 1.0) > 0.01; }), "Or for the width of what is printed.");
        require(viewport->currentPage() == 11 && std::abs(viewport->viewLocation().value(QStringLiteral("fy")).toDouble() - 0.3) < 0.05, "At its place on the page.");
        viewport->setProperty("keepZoom", true);
        viewport->setZoom(1.0);
        viewport->goToPlace(target(11, 0.2, {{QStringLiteral("zoom"), 3.0}}));
        require(viewport->currentPage() == 12 && std::abs(viewport->zoom() - 1.0) < 1e-6, "Unless the reader keeps the zoom.");
        viewport->setProperty("keepZoom", false);
        viewport->setFitMode(View::FitMode::Width);

        // SnapShot copies the page as drawn, without the blue selection box
        // (owner report 2026-11-08: every snapshot had the box's tint).
        {
            viewport->setTool(atlas::app::ReaderViewport::SnapshotTool);
            viewport->setProperty("snapshotDpi", qRound(96 * viewport->zoom()));
            settle(300);
            bool copied = false;
            QObject::connect(viewport, &atlas::app::ReaderViewport::snapshotCopied, [&] { copied = true; });
            const QPointF from{200, 220}, to{600, 420}; // window coordinates, inside the viewport
            auto send = [&](QEvent::Type type, QPointF at, Qt::MouseButtons buttons) {
                QMouseEvent event{type, at, at, window.mapToGlobal(at), Qt::LeftButton, buttons, Qt::NoModifier};
                QGuiApplication::sendEvent(&window, &event);
            };
            send(QEvent::MouseButtonPress, from, Qt::LeftButton);
            for (int step = 1; step <= 8; ++step) {
                send(QEvent::MouseMove, from + (to - from) * (step / 8.0), Qt::LeftButton);
                settle(20);
            }
            send(QEvent::MouseButtonRelease, to, Qt::NoButton);
            require(waitFor([&] { return copied; }), "SnapShot must copy an image.");
            const QImage snap = QGuiApplication::clipboard()->image().convertToFormat(QImage::Format_RGB32);
            require(snap.width() >= 395 && snap.height() >= 195, "SnapShot must copy the dragged area.");
            settle(200);
            int tinted = 0;
            for (int y = 0; y < snap.height(); ++y)
                for (int x = 0; x < snap.width(); ++x)
                    if (qBlue(snap.pixel(x, y)) > qRed(snap.pixel(x, y)) + 6) ++tinted;
            require(tinted < snap.width() * snap.height() / 100,
                    "SnapShot must not include the selection box (the copied image is tinted).");
            viewport->setTool(atlas::app::ReaderViewport::HandTool);
        }

        // A book that starts with scanned pages still has text: the answer comes
        // later, when the first page with words is found (page 31 of 40 here).
        {
            const QString scanned = dir.filePath(QStringLiteral("scanned front.pdf"));
            {
                QPdfWriter writer{scanned};
                writer.setResolution(72);
                QPainter painter{&writer};
                for (int page = 1; page <= 40; ++page) {
                    if (page > 1) writer.newPage();
                    painter.fillRect(QRect{40, 40, 160, 160}, QColor{20, 20, 20});
                    if (page != 31) continue;
                    QFont font = bookFont();
                    font.setPixelSize(30);
                    painter.setFont(font);
                    painter.drawText(QRect{0, 300, 500, 80}, Qt::AlignCenter, QStringLiteral("Chapter one"));
                }
            }
            controller.openLocalFile(QUrl::fromLocalFile(scanned));
            require(waitFor([&] {
                        return controller.data(controller.index(1), atlas::app::ReaderController::StatusRole)
                                   .toString() == QStringLiteral("ready");
                    }),
                    "The second book opens.");
            auto* second = new atlas::app::ReaderViewport{window.contentItem()};
            second->setSize({800, 480});
            second->setController(&controller);
            second->setSessionId(controller.data(controller.index(1), atlas::app::ReaderController::SessionIdRole)
                                     .toULongLong());
            second->setActive(true);
            require(waitFor([&] { return second->textReady(); }), "The first pages answer at once.");
            require(waitFor([&] { return second->hasText(); }), "Text after scanned front pages is found.");
            second->setActive(false);
            settle(200);
            delete second;
        }

        // The renderer holds the document in memory, not the file.
        const QString moved = dir.filePath(QStringLiteral("moved book.pdf"));
        require(QFile::rename(source, moved), "Atlas must not block renaming an open PDF.");
        require(sha256(moved) == before, "Reading must never change the PDF's bytes.");

        viewport->setActive(false);
        settle(200);
        delete viewport;
        settle(100);
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << "reader viewport render tests passed\n";
    return 0;
}
