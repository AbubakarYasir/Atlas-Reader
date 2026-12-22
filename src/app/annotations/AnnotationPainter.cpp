#include "app/annotations/AnnotationPainter.h"

#include <QFont>
#include <QGlyphRun>
#include <QLineF>
#include <QPen>
#include <QRawFont>
#include <QTextLayout>
#include <QTextOption>

#include <algorithm>
#include <cmath>

namespace atlas::app {

using namespace annotations;

namespace {

QPointF pt(Point p, PageSize page) { return {p.x * page.width, p.y * page.height}; }

QRectF rectOf(const Rect& r, PageSize page) {
    return QRectF{pt({r.left, r.top}, page), pt({r.right, r.bottom}, page)}.normalized();
}

QColor colorOf(const Annotation& a) {
    QColor color{static_cast<int>(a.color >> 24 & 0xFFu), static_cast<int>(a.color >> 16 & 0xFFu),
                 static_cast<int>(a.color >> 8 & 0xFFu)};
    color.setAlphaF(static_cast<float>(a.color & 0xFFu) / 255.0f * a.opacity);
    return color;
}

QColor fillOf(const Annotation& a) {
    QColor color{static_cast<int>(a.fill >> 24 & 0xFFu), static_cast<int>(a.fill >> 16 & 0xFFu),
                 static_cast<int>(a.fill >> 8 & 0xFFu)};
    color.setAlphaF(a.opacity);
    return color;
}

float widthAt(float pressure) { return 0.35f + 0.9f * pressure; } // a light touch still leaves a line

void addMarkup(std::vector<PaintedShape>& shapes, const Annotation& a, const QColor& color, PageSize page) {
    for (const Quad& q : a.quads) {
        const QPointF tl = pt(q.topLeft, page);
        const QPointF tr = pt(q.topRight, page);
        const QPointF br = pt(q.bottomRight, page);
        const QPointF bl = pt(q.bottomLeft, page);
        QPainterPath path;
        if (a.kind == Kind::highlight) {
            path.moveTo(tl);
            path.lineTo(tr);
            path.lineTo(br);
            path.lineTo(bl);
            path.closeSubpath();
            shapes.push_back({path, color});
            continue;
        }
        const QPointF up = tl - bl; // towards the top of the letters
        const double height = std::hypot(up.x(), up.y());
        const double thickness = std::max(0.5, height / 16.0);
        const double level = a.kind == Kind::strikeout ? 0.42 : 0.06;
        const QLineF base{bl + up * level, br + (tr - br) * level};
        path.moveTo(base.p1());
        if (a.kind == Kind::squiggly) {
            const double step = std::max(1.0, height / 8.0);
            const int steps = std::max(1, static_cast<int>(base.length() / step));
            for (int i = 1; i <= steps; ++i) path.lineTo(base.pointAt(double(i) / steps) + (i % 2 ? up * 0.08 : QPointF{}));
        } else {
            path.lineTo(base.p2());
        }
        shapes.push_back({path, color, thickness, Qt::FlatCap, Qt::RoundJoin});
    }
}

void addNote(std::vector<PaintedShape>& shapes, const Annotation& a, const QColor& color, PageSize page) {
    // A sheet with a turned corner and three lines of writing.
    const QRectF r = rectOf(a.rect, page);
    const double u = std::min(r.width(), r.height()) / 20.0;
    const QRectF s = r.adjusted(2 * u, 1.5 * u, -2 * u, -1.5 * u);
    const double fold = 5 * u;
    QPainterPath sheet{s.topLeft()};
    sheet.lineTo(s.right() - fold, s.top());
    sheet.lineTo(s.right(), s.top() + fold);
    sheet.lineTo(s.bottomRight());
    sheet.lineTo(s.bottomLeft());
    sheet.closeSubpath();
    QColor edge = color.darker(220);
    edge.setAlphaF(color.alphaF());
    shapes.push_back({sheet, color});
    QPainterPath lines = sheet;
    lines.moveTo(s.right() - fold, s.top());
    lines.lineTo(s.right() - fold, s.top() + fold);
    lines.lineTo(s.right(), s.top() + fold);
    for (int i = 0; i < 3; ++i) {
        const double y = s.top() + (7.5 + 3 * i) * u;
        lines.moveTo(s.left() + 3 * u, y);
        lines.lineTo(s.right() - (i == 2 ? 6 : 3) * u, y);
    }
    shapes.push_back({lines, edge, u, Qt::FlatCap, Qt::RoundJoin});
}

// Laid out large and used small, so lines break the same at every zoom.
constexpr double textUnit = 20.0;

// In its box, however long it is, letters as shapes: the saved PDF needs no font.
void addText(std::vector<PaintedShape>& shapes, const Annotation& a, const QColor& color, PageSize page) {
    const QRectF frame = rectOf(a.rect, page);
    if (isTextBox(a)) {
        const double half = std::min<double>(a.width, std::min(frame.width(), frame.height())) / 2; // the line stays inside
        QPainterPath box;
        box.addRect(frame.adjusted(half, half, -half, -half));
        shapes.push_back({box, color, a.width, Qt::SquareCap, Qt::MiterJoin});
    }
    const double inset = std::min(textInset(a), frame.width() / 4);
    const QRectF r = frame.adjusted(inset, inset, -inset, -inset);
    QPainterPath letters;
    letters.setFillRule(Qt::WindingFill);
    QFont font{QStringLiteral("Segoe UI")};
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(a.fontSize * textUnit))));
    font.setHintingPreference(QFont::PreferNoHinting);
    double y = 0;
    const QStringList paragraphs = QString::fromStdString(a.contents).split(u'\n');
    for (const QString& paragraph : paragraphs) {
        QTextLayout layout{paragraph, font};
        const bool rightToLeft = paragraph.isRightToLeft();
        QTextOption option{rightToLeft ? Qt::AlignRight : Qt::AlignLeft};
        option.setTextDirection(rightToLeft ? Qt::RightToLeft : Qt::LeftToRight);
        option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        layout.setTextOption(option);
        layout.beginLayout();
        for (QTextLine line = layout.createLine(); line.isValid(); line = layout.createLine()) {
            line.setLineWidth(r.width() * textUnit);
            line.setPosition({0, y});
            y += line.height();
        }
        layout.endLayout();
        for (const QGlyphRun& run : layout.glyphRuns()) {
            const QRawFont face = run.rawFont();
            const auto glyphs = run.glyphIndexes();
            const auto places = run.positions();
            for (qsizetype i = 0; i < glyphs.size(); ++i) letters.addPath(face.pathForGlyph(glyphs[i]).translated(places[i]));
        }
    }
    shapes.push_back({(QTransform::fromScale(1 / textUnit, 1 / textUnit) * QTransform::fromTranslate(r.left(), r.top())).map(letters), color});
}

} // namespace

double PageRaster::scale() const {
    const double width = quarterTurns % 2 == 0 ? points.width : points.height;
    return width > 0 ? pixels.width() / width : 1.0;
}

QTransform PageRaster::fromPoints() const {
    const bool turned = quarterTurns % 2 != 0;
    const double sx = pixels.width() / (turned ? points.height : points.width);
    const double sy = pixels.height() / (turned ? points.width : points.height);
    QTransform t = QTransform::fromScale(sx, sy);
    switch (((quarterTurns % 4) + 4) % 4) {
    case 1: t.translate(points.height, 0); t.rotate(90); break;
    case 2: t.translate(points.width, points.height); t.rotate(180); break;
    case 3: t.translate(0, points.width); t.rotate(270); break;
    default: break;
    }
    return t;
}

QRect PageRaster::toPixels(const Rect& area) const {
    const QRectF mapped = fromPoints().mapRect(rectOf(area, points));
    return mapped.toAlignedRect().intersected(QRect{{0, 0}, pixels});
}

QPainterPath strokePath(const Stroke& stroke, PageSize page) {
    QPainterPath path;
    if (stroke.points.empty()) return path;
    path.moveTo(pt(stroke.points.front(), page));
    if (stroke.points.size() == 2) path.lineTo(pt(stroke.points.back(), page));
    // Through the middle of each step, bent by the point between: smooth, and never
    // further from the drawn points than they are from each other.
    for (std::size_t i = 1; i + 1 < stroke.points.size(); ++i) {
        const QPointF here = pt(stroke.points[i], page);
        const QPointF next = pt(stroke.points[i + 1], page);
        path.quadTo(here, i + 2 == stroke.points.size() ? next : (here + next) / 2);
    }
    return path;
}

QPainterPath pressureOutline(const Stroke& stroke, double width, PageSize page) {
    QPainterPath outline;
    outline.setFillRule(Qt::WindingFill); // overlapping pieces are one area
    QPointF last;
    double lastRadius = 0;
    for (std::size_t i = 0; i < stroke.points.size(); ++i) {
        const QPointF at = pt(stroke.points[i], page);
        const double radius = width / 2 * widthAt(i < stroke.pressure.size() ? stroke.pressure[i] : 0.5f);
        outline.addEllipse(at, radius, radius);
        if (i > 0) {
            const QPointF along = at - last;
            const double length = std::hypot(along.x(), along.y());
            if (length > 1e-6) {
                const QPointF side{-along.y() / length, along.x() / length};
                // Same turning direction as the circles, so the areas add up.
                const QPointF corners[] = {last - side * lastRadius, at - side * radius, at + side * radius, last + side * lastRadius};
                QPainterPath piece{corners[0]};
                for (int c = 1; c < 4; ++c) piece.lineTo(corners[c]);
                piece.closeSubpath();
                outline.addPath(piece);
            }
        }
        last = at;
        lastRadius = radius;
    }
    return outline;
}

double textInset(const Annotation& a) { return isTextBox(a) ? a.width + 2.0 : 0.0; }

bool darkensPaper(const Annotation& a) {
    return a.kind == Kind::highlight || (a.kind == Kind::ink && a.opacity < 1.0f);
}

std::vector<PaintedShape> shapesOf(const Annotation& a, PageSize page) {
    std::vector<PaintedShape> shapes;
    const QColor color = colorOf(a);
    switch (a.kind) {
    case Kind::ink: {
        // All strokes as one shape: where they cross, a marker is not darker.
        QPainterPath lines;
        QPainterPath areas;
        areas.setFillRule(Qt::WindingFill);
        for (const Stroke& stroke : a.strokes) {
            if (stroke.points.size() == 1 || !stroke.pressure.empty()) areas.addPath(pressureOutline(stroke, a.width, page));
            else lines.addPath(strokePath(stroke, page));
        }
        if (!areas.isEmpty()) shapes.push_back({areas, color});
        if (!lines.isEmpty()) shapes.push_back({lines, color, a.width, Qt::RoundCap, Qt::RoundJoin});
        break;
    }
    case Kind::highlight:
    case Kind::underline:
    case Kind::strikeout:
    case Kind::squiggly: addMarkup(shapes, a, color, page); break;
    case Kind::note: addNote(shapes, a, color, page); break;
    case Kind::freeText: addText(shapes, a, color, page); break;
    case Kind::line:
    case Kind::arrow: {
        const QPointF from = pt(a.from, page);
        const QPointF to = pt(a.to, page);
        QPainterPath path{from};
        path.lineTo(to);
        if (a.kind == Kind::arrow) {
            const double head = 5.0 + a.width * 3.0;
            const double angle = std::atan2(from.y() - to.y(), from.x() - to.x());
            const auto side = [&](double turn) { return to + QPointF{std::cos(angle + turn), std::sin(angle + turn)} * head; };
            QPainterPath point;
            QPainterPath& ends = a.dash.empty() ? path : point; // the head itself is never broken
            ends.moveTo(side(0.5236)); // 30 degrees
            ends.lineTo(to);
            ends.lineTo(side(-0.5236));
            if (!point.isEmpty()) shapes.push_back({point, color, a.width, Qt::RoundCap, Qt::RoundJoin});
        }
        // Round ends would close the gaps of a thick line.
        shapes.push_back({path, color, a.width, a.dash.empty() ? Qt::RoundCap : Qt::FlatCap, Qt::RoundJoin, a.dash});
        break;
    }
    case Kind::rectangle:
    case Kind::ellipse: {
        const double inset = a.width / 2; // the line stays inside its frame
        QRectF r = rectOf(a.rect, page);
        r.adjust(std::min(inset, r.width() / 2), std::min(inset, r.height() / 2), -std::min(inset, r.width() / 2),
                 -std::min(inset, r.height() / 2));
        const auto outline = [&a](const QRectF& box) {
            QPainterPath path;
            if (a.kind == Kind::rectangle) path.addRect(box);
            else path.addEllipse(box);
            return path;
        };
        if (a.fill != 0) {
            // See-through, the fill ends where the line begins: over each other they would show darker.
            const bool apart = a.opacity < 1.0f && a.dash.empty();
            const double dx = apart ? std::min(inset, r.width() / 2) : 0;
            const double dy = apart ? std::min(inset, r.height() / 2) : 0;
            shapes.push_back({outline(r.adjusted(dx, dy, -dx, -dy)), fillOf(a)});
        }
        shapes.push_back({outline(r), color, a.width, a.dash.empty() ? Qt::SquareCap : Qt::FlatCap, Qt::MiterJoin, a.dash});
        break;
    }
    case Kind::other: break; // only the PDF engine knows its look
    }
    return shapes;
}

void paintAnnotation(QPainter& painter, const Annotation& a, PageSize page) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    if (darkensPaper(a)) painter.setCompositionMode(QPainter::CompositionMode_Multiply);
    if (a.kind == Kind::freeText) painter.setClipRect(rectOf(a.rect, page), Qt::IntersectClip);
    for (const PaintedShape& shape : shapesOf(a, page)) {
        if (shape.width > 0) {
            QPen pen{shape.color, shape.width, Qt::SolidLine, shape.cap, shape.join};
            if (!shape.dash.empty()) {
                QList<qreal> pattern; // Qt counts in line widths, and wants pairs
                for (int round = 0; round < (shape.dash.size() % 2 == 0 ? 1 : 2); ++round) {
                    for (const float length : shape.dash) pattern.append(length / shape.width);
                }
                pen.setDashPattern(pattern);
            }
            painter.strokePath(shape.path, pen);
        } else if (shape.width < 0) painter.fillPath(shape.path, shape.color);
    }
    painter.restore();
}

void paintAnnotations(QImage& image, QPoint origin, const std::vector<Annotation>& list, const PageRaster& raster) {
    if (list.empty() || image.isNull()) return;
    const QRect area{origin, image.size()};
    QPainter painter{&image};
    const QTransform view = raster.fromPoints() * QTransform::fromTranslate(-origin.x(), -origin.y());
    for (const Annotation& a : list) {
        if (!raster.toPixels(paintedArea(a, raster.points)).intersects(area)) continue;
        painter.setTransform(view);
        paintAnnotation(painter, a, raster.points);
    }
}

} // namespace atlas::app
