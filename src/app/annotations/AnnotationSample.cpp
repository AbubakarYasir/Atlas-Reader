#include "app/annotations/AnnotationSample.h"

#include "app/annotations/AnnotationPainter.h"
#include "app/annotations/AnnotationStyle.h"

#include <QFontMetricsF>

#include <algorithm>
#include <cmath>

namespace atlas::app {

using namespace annotations;

AnnotationSample::AnnotationSample(QQuickItem* parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
    connect(this, &AnnotationSample::sampleChanged, this, [this] { update(); });
}

void AnnotationSample::paint(QPainter* painter) {
    const double pixels = 96.0 / 72.0 * zoom_; // for one point
    auto sample = firstLookOf(tool_);
    if (!sample || width() < 1 || height() < 1) return;
    applyStyle(*sample, look_);
    if (look_.contains(QStringLiteral("fontSize"))) sample->fontSize = look_.value(QStringLiteral("fontSize")).toFloat();
    const PageSize size{width() / pixels, height() / pixels};
    const double edge = inset_ / pixels;
    // The box a shape gets, and points in it, all in fractions of the item.
    const double wide = std::min(size.width - 2 * edge, 72.0 / zoom_);
    const Rect box{0.5 - wide / 2 / size.width, edge / size.height, 0.5 + wide / 2 / size.width, 1 - edge / size.height};
    const double left = edge / size.width;
    const double right = 1 - left;
    // A little of a thick line is enough to see what it is.
    sample->width = std::min(sample->width, static_cast<float>(size.height * 0.6));
    painter->setRenderHint(QPainter::Antialiasing);
    painter->scale(pixels, pixels);

    switch (sample->kind) {
    case Kind::ink:
        if (tool_ == QStringLiteral("arc")) sample->strokes = {arcBetween({box.left, box.bottom}, {box.right, box.top})};
        else sample->strokes = {Stroke{{{left, 0.5}, {0.35, 0.5}, {0.65, 0.5}, {right, 0.5}}, {}}};
        break;
    case Kind::line:
    case Kind::arrow:
        sample->from = {left, 0.5};
        sample->to = {right, 0.5};
        break;
    case Kind::polyline:
        sample->strokes = {Stroke{{{left, box.bottom}, {0.4, box.top}, {0.6, box.bottom}, {right, box.top}}, {}}};
        break;
    case Kind::polygon:
        if (sample->cloud > 0) sample->strokes = {Stroke{{{box.left, box.top}, {box.right, box.top}, {box.right, box.bottom}, {box.left, box.bottom}}, {}}};
        else sample->strokes = {Stroke{{{0.5, box.top}, {box.right, 0.45}, {0.5 + wide * 0.3 / size.width, box.bottom},
                                        {0.5 - wide * 0.3 / size.width, box.bottom}, {box.left, 0.45}}, {}}};
        break;
    case Kind::rectangle:
    case Kind::ellipse:
        sample->rect = box;
        break;
    case Kind::note:
        sample->rect = {0.5 - 10 / size.width, 0.5 - 10 / size.height, 0.5 + 10 / size.width, 0.5 + 10 / size.height};
        break;
    case Kind::freeText: {
        sample->fontSize = std::min(sample->fontSize, static_cast<float>(size.height * 0.5));
        sample->contents = words_.toStdString();
        const double scale = sample->fontSize / 100.0;
        const QSizeF words = QFontMetricsF{fontOf(sample->text)}.size(Qt::TextSingleLine, words_) * scale;
        const bool pointer = !sample->strokes.empty();
        const double inner = pointer || tool_ == QStringLiteral("textbox") ? sample->width + 2.0 : 0.0;
        const double half = std::min((words.width() + 4) / 2 + inner, size.width / 2 - 1) / size.width;
        const double tall = std::min((words.height() + 1) / 2 + inner, size.height / 2 - 1) / size.height;
        const double middle = pointer ? 0.6 : 0.5;
        sample->rect = {std::max(0.0, middle - half), 0.5 - tall, std::min(1.0, middle + half), 0.5 + tall};
        if (pointer) {
            const Point tip{left, 0.8};
            sample->strokes = {Stroke{{tip, pointerStart(sample->rect, tip)}, {}}};
        }
        break;
    }
    default: { // a mark on words
        QFont font = fontOf({});
        const double tall = std::min(15.0, size.height * 0.5);
        font.setPixelSize(100);
        const QFontMetricsF metrics{font};
        const double scale = tall / 100.0;
        const QSizeF words{std::min(metrics.horizontalAdvance(words_) * scale, size.width - 2), metrics.height() * scale};
        const QRectF at{(size.width - words.width()) / 2, (size.height - words.height()) / 2, words.width(), words.height()};
        painter->save();
        painter->translate(at.left(), at.top() + metrics.ascent() * scale);
        painter->scale(scale, scale);
        painter->setFont(font);
        painter->setPen(QColor{0x13, 0x13, 0x13});
        painter->drawText(QPointF{}, words_);
        painter->restore();
        if (sample->kind == Kind::caret) sample->rect = caretOnLine(at.right(), at.top(), at.bottom(), size.width, size.height);
        if (tool_ != QStringLiteral("insertText"))
            sample->quads = {quadFromRect({at.left() / size.width, at.top() / size.height, at.right() / size.width, at.bottom() / size.height})};
        break;
    }
    }
    paintAnnotation(*painter, *sample, size);
}

} // namespace atlas::app
