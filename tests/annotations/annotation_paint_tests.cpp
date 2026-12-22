// N6.3: who draws what on a page, and what it looks like, checked on real pixels.

#include "app/annotations/AnnotationPainter.h"
#include "app/document/DocumentCapabilityCheck.h"
#include "app/document/QpdfAnnotationReader.h"
#include "app/reader/PdfRenderWorker.h"

#include <QFontDatabase>
#include <QGuiApplication>

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

using namespace atlas::annotations;
using namespace atlas::app;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

constexpr PageSize page{600, 800};

std::string hex(QColor c) { return c.name(QColor::HexArgb).toStdString(); }
bool like(QColor a, QColor b, int by = 6) {
    return std::abs(a.red() - b.red()) <= by && std::abs(a.green() - b.green()) <= by && std::abs(a.blue() - b.blue()) <= by;
}

QImage paper(QSize size = {600, 800}) {
    QImage image{size, QImage::Format_ARGB32_Premultiplied};
    image.fill(Qt::white);
    return image;
}

Annotation inkFrom(std::vector<Stroke> strokes, std::uint32_t color, float width, float opacity) {
    Annotation a;
    a.id = "ink";
    a.kind = Kind::ink;
    a.strokes = std::move(strokes);
    a.color = color;
    a.width = width;
    a.opacity = opacity;
    return a;
}

void checkMarker() {
    QImage image = paper();
    QPainter{&image}.fillRect(290, 0, 20, 800, Qt::black); // a letter's stem
    // Crosses itself at the middle of the page.
    const auto marker = inkFrom({{{{0.2, 0.5}, {0.8, 0.5}}, {}}, {{{0.4, 0.4}, {0.4, 0.6}}, {}}}, 0xFFE000FFu, 20, 0.5f);
    paintAnnotations(image, {}, {marker}, {image.size(), 0, page});
    const QColor on = image.pixelColor(150, 400);
    require(like(on, QColor{255, 240, 128}), "Marker colour on paper: " + hex(on));
    require(image.pixelColor(300, 400) == QColor{Qt::black}, "Letters under a marker stay black.");
    require(like(image.pixelColor(240, 400), on, 1), "A marker is not darker where it crosses itself.");
}

void checkTiles() {
    // A part painted by itself is exactly that part of the whole.
    const auto pen = inkFrom({{{{0.1, 0.1}, {0.5, 0.3}, {0.3, 0.7}, {0.9, 0.9}}, {}}}, 0x0040C0FFu, 3, 1);
    const auto brush = inkFrom({{{{0.2, 0.2}, {0.6, 0.6}, {0.8, 0.3}}, {0.2f, 0.9f, 0.5f}}}, 0xC00000FFu, 6, 1);
    const PageRaster raster{{900, 1200}, 0, page};
    QImage whole = paper(raster.pixels);
    paintAnnotations(whole, {}, {pen, brush}, raster);
    for (const QPoint origin : {QPoint{0, 0}, QPoint{256, 256}, QPoint{512, 512}, QPoint{644, 944}}) {
        QImage tile = paper({256, 256});
        paintAnnotations(tile, origin, {pen, brush}, raster);
        const QImage part = whole.copy(QRect{origin, tile.size()});
        for (int y = 0; y < 256; ++y) {
            for (int x = 0; x < 256; ++x) {
                require(like(tile.pixelColor(x, y), part.pixelColor(x, y), 2), "A tile differs from the page.");
            }
        }
    }
    require(whole != paper(raster.pixels), "Something was drawn.");
}

void checkTurnedPages() {
    Annotation box;
    box.id = "box";
    box.kind = Kind::rectangle;
    box.rect = {0.1, 0.1, 0.3, 0.2}; // near the top left of the page
    box.color = 0xFF0000FFu;
    box.width = 6;
    const auto redAt = [&](int turns, QPoint at) {
        const QSize size = turns % 2 == 0 ? QSize{600, 800} : QSize{800, 600};
        QImage image = paper(size);
        paintAnnotations(image, {}, {box}, {size, turns, page});
        return image.pixelColor(at) == QColor{Qt::red};
    };
    require(redAt(0, {120, 83}), "Upright.");
    require(redAt(1, {717, 120}), "Turned right: the top is at the right.");
    require(redAt(2, {480, 717}), "Upside down.");
    require(redAt(3, {83, 480}), "Turned left: the top is at the left.");
}

void checkFillAndDashes() {
    Annotation box;
    box.id = "box";
    box.kind = Kind::rectangle;
    box.rect = {0.1, 0.1, 0.5, 0.4}; // 60 to 300 and 80 to 320 points
    box.color = 0xFF0000FFu;
    box.fill = 0x0000FFFFu;
    box.width = 4;
    const auto drawn = [&](const Annotation& a) {
        QImage image = paper({600, 800});
        paintAnnotations(image, {}, {a}, {image.size(), 0, page});
        return image;
    };
    QImage image = drawn(box);
    require(image.pixelColor(180, 200) == QColor{Qt::blue} && image.pixelColor(180, 82) == QColor{Qt::red}
                && image.pixelColor(320, 200) == QColor{Qt::white},
            "Blue inside a red line, nothing outside.");
    box.opacity = 0.5f;
    image = drawn(box);
    require(like(image.pixelColor(180, 200), QColor(127, 127, 255), 2) && like(image.pixelColor(180, 82), QColor(255, 127, 127), 2)
                && like(image.pixelColor(180, 83), QColor(255, 127, 127), 2),
            "See-through, the fill does not darken the line.");
    box.opacity = 1;
    box.fill = 0;
    box.dash = {10, 6};
    image = drawn(box);
    int changes = 0;
    int red = 0;
    for (int x = 64; x < 296; ++x) {
        const bool here = image.pixelColor(x, 81).green() < 128;
        red += here ? 1 : 0;
        changes += here != (image.pixelColor(x + 1, 81).green() < 128) ? 1 : 0;
    }
    require(changes >= 26 && changes <= 31 && red > 130 && red < 160,
            "Ten points of line, six of gap: " + std::to_string(changes) + ", " + std::to_string(red));
    require(image.pixelColor(180, 200) == QColor{Qt::white}, "No fill.");
}

void checkText() {
    Annotation text;
    text.id = "text";
    text.kind = Kind::freeText;
    text.rect = {0.1, 0.1, 0.9, 0.2};
    text.fontSize = 20;
    text.color = 0x000000FFu;
    text.width = 0;
    const auto inked = [&](const std::string& contents) {
        text.contents = contents;
        QImage image = paper();
        paintAnnotations(image, {}, {text}, {image.size(), 0, page});
        int left = 0;
        int right = 0;
        for (int y = 0; y < 800; ++y) {
            for (int x = 0; x < 600; ++x) {
                if (image.pixelColor(x, y).lightness() < 128) (x < 300 ? left : right)++;
            }
        }
        return std::pair{left, right};
    };
    const auto [englishLeft, englishRight] = inked("Note");
    require(englishLeft > 20 && englishRight == 0, "English starts at the left: " + std::to_string(englishLeft) + "/" + std::to_string(englishRight));
    const auto [urduLeft, urduRight] = inked("نوٹ");
    require(urduRight > 20 && urduLeft == 0, "Urdu starts at the right: " + std::to_string(urduLeft) + "/" + std::to_string(urduRight));
    text.text.flow = TextFlow::rightToLeft;
    require(inked("Note").first == 0, "Told to, English starts at the right too.");
    text.text = {};
    // Where the letters reach, in the first line and down the page.
    const auto reach = [&](const std::string& contents) {
        text.contents = contents;
        QImage image = paper();
        paintAnnotations(image, {}, {text}, {image.size(), 0, page});
        QPoint most;
        for (int y = 0; y < 800; ++y) {
            for (int x = 0; x < 600; ++x) {
                if (image.pixelColor(x, y).lightness() >= 128) continue;
                most.setY(y);
                if (y < 105) most.setX(std::max(most.x(), x));
            }
        }
        return most;
    };
    const std::string twoLines = "words enough to go on over the end of the first line of the box and a bit more";
    const QPoint plain = reach(twoLines);
    text.text.align = TextAlign::justify;
    text.text.spacing = 2;
    const QPoint wide = reach(twoLines);
    require(plain.x() < 536 && wide.x() >= 536, "Drawn out to both edges: " + std::to_string(plain.x()) + " to " + std::to_string(wide.x()));
    require(wide.y() > plain.y() + 15, "And a line further down.");
    text.text.flow = TextFlow::rightToLeft;
    require(reach("یہ ایک لمبی عبارت ہے جو ایک سطر میں پوری نہیں آتی اور اگلی سطر تک جاتی ہے، تاکہ دیکھا جا سکے کہ کنارہ کہاں ہے").x() >= 536, "Read from the right it begins at the edge.");
    text.text = {};
    // A text box draws its line inside its own edges, and the words inside the line.
    text.width = 3;
    text.contents = "Note";
    QImage boxed = paper();
    paintAnnotations(boxed, {}, {text}, {boxed.size(), 0, page});
    require(boxed.pixelColor(300, 81).lightness() < 128 && boxed.pixelColor(300, 78).lightness() > 200, "The line is inside the edge.");
    require(boxed.pixelColor(300, 120).lightness() > 200, "The box is not filled.");
}

void checkPlanAndEngine(const QString& qpdf) {
    const QString file = QStringLiteral(ATLAS_FIXTURE_DIR "/A020_annotations.pdf");
    StoredAnnotations stored{QpdfAnnotationReader::read(qpdf, file, {}).annotations, {}, "rev", 1};
    std::string highlight;
    std::string stamp;
    for (std::size_t i = 0; i < stored.annotations.size(); ++i) {
        stored.annotations[i].id = "a" + std::to_string(i);
        if (stored.annotations[i].pdfName == "hl-1") highlight = stored.annotations[i].id;
        if (stored.annotations[i].contents == "stamp") stamp = stored.annotations[i].id;
    }
    AnnotationEditor editor{"doc"};
    require(editor.load(stored).ok, "The fixture opens.");
    // The PDF engine draws a PDF nobody changed, but for what it cannot draw.
    const auto rest = planPagePaint(editor, 0, page);
    require(rest.mask.empty() && rest.keep.empty(), "Nothing of an unchanged PDF is masked.");

    PdfRenderWorker worker{std::make_shared<RenderCancellation>()};
    QImage image;
    QImage base;
    QObject::connect(&worker, &PdfRenderWorker::rendered, [&](quint64, quint64, int, const QImage& i, const QImage& b) {
        image = i;
        base = b;
    });
    worker.open(file, {}, 1);
    const auto render = [&](std::shared_ptr<const PagePaint> paint, int turns = 0) {
        image = {};
        worker.render(1, 1, 0, turns % 2 ? QSize{800, 600} : QSize{600, 800}, turns, 0, paint);
        require(!image.isNull(), "The page is rendered.");
    };
    const auto planned = [&] { return std::make_shared<const PagePaint>(planPagePaint(editor, 0, page)); };

    // The strikeout lists its corners in the standard's order: no line from the engine, one from Atlas.
    render(nullptr);
    const QPoint strike{200, 170}; // PDF 200, 630 on a page 800 high
    require(like(image.pixelColor(strike), Qt::white), "The engine leaves the strikeout out: " + hex(image.pixelColor(strike)));
    render(planned());
    bool struck = false;
    for (int y = 160; y < 180; ++y) struck = struck || like(image.pixelColor(200, y), Qt::red, 40);
    require(struck, "Atlas draws the strikeout.");
    const auto has = [&](Kind kind) {
        return std::any_of(rest.draw.begin(), rest.draw.end(), [&](const Annotation& a) { return a.kind == kind; });
    };
    require(has(Kind::strikeout) && !has(Kind::highlight) && !has(Kind::ellipse), "Atlas draws only what the engine cannot.");

    // Move the highlight down to an empty place.
    require(editor.translate(std::vector{highlight}, 0.35, 0.55).ok, "Move.");
    render(planned());
    const QColor before = image.pixelColor(200, 90);
    const QColor after = image.pixelColor(400, 530);
    require(like(before, Qt::white), "The PDF's own version is gone: " + hex(before));
    require(like(after, QColor{255, 230, 128}, 12), "Atlas's version shows: " + hex(after));
    require(like(base.pixelColor(400, 530), Qt::white), "The base has no drawing of Atlas's.");
    render(planned(), 1);
    require(like(image.pixelColor(799 - 530, 400), QColor{255, 230, 128}, 12), "Also on a turned page.");

    require(editor.undo().ok && planPagePaint(editor, 0, page).samePage(rest) && planPagePaint(editor, 0, page).draw.size() == rest.draw.size(), "Undo gives the page back to the PDF engine.");

    // An unchanged neighbour the mask cuts into moves to Atlas with it.
    require(editor.remove(std::vector{highlight}).ok, "Delete.");
    const auto plan = planPagePaint(editor, 0, page);
    require(plan.draw.size() == rest.draw.size() && plan.mask.size() == 1, "A deleted one is only masked.");
    require(!planPagePaint(editor, 0, page).samePage(PagePaint{}), "The page under it changed.");
    require(editor.setHidden(std::vector{stamp}, true).ok && planPagePaint(editor, 0, page).mask.size() == 2,
            "A hidden stamp is masked.");
    std::string invisible;
    for (const auto* a : editor.all()) {
        if (a->hiddenInPdf) invisible = a->id;
    }
    const auto masks = planPagePaint(editor, 0, page).mask.size();
    require(editor.setHidden(std::vector{invisible}, false).ok, "Show one the PDF hides.");
    const auto shown = planPagePaint(editor, 0, page);
    require(shown.mask.size() == masks && shown.draw.size() > rest.draw.size(), "Atlas draws it, and there is nothing to mask.");
    require(planPagePaint(editor, 9, page).empty(), "Other pages have nothing.");
}

void checkNeighbours() {
    const auto mark = [](const char* id, int order, double left, bool editable) {
        Annotation a;
        a.id = id;
        a.kind = editable ? Kind::highlight : Kind::other;
        a.editable = editable;
        a.order = order;
        a.state = StorageState::embedded;
        a.pdfRef = std::to_string(order + 1) + " 0 R";
        a.rect = {left, 0.1, left + 0.2, 0.12};
        if (editable) {
            a.quads = {quadFromRect(a.rect)};
            a.rect = {};
        }
        return a;
    };
    AnnotationEditor editor{"doc"};
    require(editor.load({{mark("a", 0, 0.1, true), mark("b", 1, 0.25, true), mark("c", 2, 0.4, true), mark("far", 3, 0.7, true),
                          mark("stamp", 4, 0.15, false)},
                         {}, "rev", 1}).ok, "Load.");
    require(editor.remove(std::vector<std::string>{"a"}).ok, "Delete.");
    const auto plan = planPagePaint(editor, 0, page);
    require(plan.draw.size() == 2 && plan.draw[0].id == "b" && plan.draw[1].id == "c", "A row of touching marks goes together.");
    require(plan.mask.size() == 3 && plan.keep.size() == 1, "The stamp in between stays the engine's.");
}

} // namespace

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app{argc, argv};
    // That platform brings no fonts.
    QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR") + QStringLiteral("/Fonts/segoeui.ttf"));
    try {
        checkMarker();
        checkTiles();
        checkTurnedPages();
        checkFillAndDashes();
        checkText();
        checkNeighbours();
        const QString qpdf = QpdfInspector::locate();
        if (qpdf.isEmpty()) std::cout << "qpdf not found; the PDF part was skipped.\n";
        else checkPlanAndEngine(qpdf);
    } catch (const std::exception& error) {
        std::cerr << "Annotation paint test failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "Annotation paint: markers, tiles, turned pages, text and the page plan passed.\n";
    return 0;
}
