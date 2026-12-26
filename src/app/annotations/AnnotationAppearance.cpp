#include "app/annotations/AnnotationAppearance.h"

#include "app/annotations/AnnotationPainter.h"

#include <algorithm>
#include <cmath>

namespace atlas::app {

using namespace annotations;

namespace {

// Three decimals of a point, without trailing zeros. Never an exponent: PDF has none.
void number(QByteArray& out, double value) {
    QByteArray text = QByteArray::number(value, 'f', 3);
    while (text.endsWith('0')) text.chop(1);
    if (text.endsWith('.')) text.chop(1);
    out += text == "-0" ? QByteArray{"0"} : text;
    out += ' ';
}

int capOf(Qt::PenCapStyle cap) { return cap == Qt::RoundCap ? 1 : cap == Qt::SquareCap ? 2 : 0; }
int joinOf(Qt::PenJoinStyle join) { return join == Qt::RoundJoin ? 1 : join == Qt::BevelJoin ? 2 : 0; }

} // namespace

AnnotationAppearance appearanceOf(const Annotation& a, const PageFrame& frame) {
    AnnotationAppearance look;
    look.box = frame.toPdf(a.rect);
    if (!a.replyTo.empty()) return look;
    look.opacity = a.opacity;
    look.multiply = darkensPaper(a);
    const PageSize page{frame.displayedWidth(), frame.displayedHeight()};
    const auto place = [&](QByteArray& out, double x, double y) {
        const PdfPoint p = frame.toPdf(Point{x / page.width, y / page.height});
        number(out, p.x);
        number(out, p.y);
    };
    const QTransform turn = turnOf(a, page);
    QRectF covered;
    for (const PaintedShape& shape : shapesOf(a, page)) {
        if (shape.path.isEmpty() || shape.width == 0) continue;
        const bool filled = shape.width < 0;
        const double reach = filled ? 0 : shape.width;
        const QRectF own = shape.path.controlPointRect().adjusted(-reach, -reach, reach, reach);
        const QRectF box{QPointF{a.rect.left * page.width, a.rect.top * page.height}, QPointF{a.rect.right * page.width, a.rect.bottom * page.height}};
        covered |= shape.words ? own & turn.mapRect(box) : own;
        if (shape.words) { // letters end where their box does, as on the screen
            look.content += "q\n";
            for (const QPointF corner : {box.topLeft(), box.topRight(), box.bottomRight(), box.bottomLeft()}) {
                const QPointF at = turn.map(corner);
                place(look.content, at.x(), at.y());
                look.content += corner == box.topLeft() ? "m\n" : "l\n";
            }
            look.content += "h W n\n";
        }
        for (const double part : {shape.color.redF(), shape.color.greenF(), shape.color.blueF()}) number(look.content, part);
        look.content += filled ? "rg\n" : "RG\n";
        if (!filled) {
            number(look.content, shape.width);
            look.content += "w " + QByteArray::number(capOf(shape.cap)) + " J " + QByteArray::number(joinOf(shape.join)) + " j\n";
            if (!shape.dash.empty()) {
                look.content += "[ ";
                for (const float length : shape.dash) number(look.content, length);
                look.content += "] 0 d\n";
            }
        }
        // An outline that ends where it began is closed, or its corner would have a notch.
        QPointF start;
        const auto closeIfBack = [&](const QPointF& at, int next) {
            const bool ends = next == shape.path.elementCount() || shape.path.elementAt(next).isMoveTo();
            if (!filled && ends && at == start) look.content += "h\n";
        };
        for (int i = 0; i < shape.path.elementCount(); ++i) {
            const QPainterPath::Element e = shape.path.elementAt(i);
            place(look.content, e.x, e.y);
            if (e.isMoveTo()) {
                look.content += "m\n";
                start = e;
            } else if (e.isLineTo()) {
                look.content += "l\n";
                closeIfBack(e, i + 1);
            } else { // a curve: this point and the two after it
                for (int k = 0; k < 2; ++k) {
                    const QPainterPath::Element next = shape.path.elementAt(++i);
                    place(look.content, next.x, next.y);
                }
                look.content += "c\n";
                closeIfBack(shape.path.elementAt(i), i + 1);
            }
        }
        look.content += !filled ? "S\n" : shape.path.fillRule() == Qt::WindingFill ? "f\n" : "f*\n";
        if (!shape.dash.empty()) look.content += "[] 0 d\n";
        if (shape.words) look.content += "Q\n";
    }
    const bool byRect = a.kind == Kind::note || a.kind == Kind::caret || a.kind == Kind::freeText || a.kind == Kind::rectangle || a.kind == Kind::ellipse;
    if (!byRect || a.cloud > 0 || isCallout(a) || a.turn != 0.0f) { // the others say where they are by /Rect itself
        if (byRect) {
            covered |= turn.mapRect(QRectF{QPointF{a.rect.left * page.width, a.rect.top * page.height},
                                           QPointF{a.rect.right * page.width, a.rect.bottom * page.height}});
        }
        if (a.turn != 0.0f) { // as far on every side, so that the middle stays the middle
            const QPointF middle{(a.rect.left + a.rect.right) / 2 * page.width, (a.rect.top + a.rect.bottom) / 2 * page.height};
            covered |= QRectF{2 * middle - covered.bottomRight(), 2 * middle - covered.topLeft()};
        }
        covered.adjust(-0.5, -0.5, 0.5, 0.5);
        look.box = frame.toPdf(Rect{covered.left() / page.width, covered.top() / page.height, covered.right() / page.width,
                                    covered.bottom() / page.height});
    }
    return look;
}

} // namespace atlas::app
