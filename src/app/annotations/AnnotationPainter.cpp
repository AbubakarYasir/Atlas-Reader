#include "app/annotations/AnnotationPainter.h"

#include <QFontMetricsF>
#include <QGlyphRun>
#include <QLineF>
#include <QPainterPathStroker>
#include <QPen>
#include <QRawFont>
#include <QTextLayout>
#include <QTextOption>

#include <algorithm>
#include <cmath>
#include <numbers>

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

QColor frameOfBox(const Annotation& a) {
    if (a.frame == 0) return colorOf(a);
    QColor color{static_cast<int>(a.frame >> 24 & 0xFFu), static_cast<int>(a.frame >> 16 & 0xFFu),
                 static_cast<int>(a.frame >> 8 & 0xFFu)};
    color.setAlphaF(a.opacity);
    return color;
}

QPainterPath through(const std::vector<QPointF>& points, bool closed) {
    QPainterPath path;
    if (points.empty()) return path;
    path.moveTo(points.front());
    for (std::size_t i = 1; i < points.size(); ++i) path.lineTo(points[i]);
    if (closed) path.closeSubpath();
    return path;
}

// What stands at a line's end `at`, coming from `before`. Adds to `lines` what is drawn
// with the line and to `areas` what can be filled. Returns where the line itself stops.
QPointF addEnd(QPainterPath& lines, QPainterPath& areas, LineEnd end, QPointF at, QPointF before, double width) {
    const QPointF away = before - at;
    const double length = std::hypot(away.x(), away.y());
    if (end == LineEnd::none || length < 1e-6) return at;
    const QPointF back = away / length; // from the end into the line
    const QPointF side{-back.y(), back.x()};
    const double size = lineEndSize(width);
    const auto from = [&](double inward, double aside) { return at + back * inward + side * aside; };
    const auto inside = [&](double inward) { return at + back * std::min(inward, length); };
    const double deep = size * 0.8660; // wings at 30 degrees
    const double half = size * 0.5;
    const auto closed = [&](const std::vector<QPointF>& points) {
        const QPainterPath path = through(points, true);
        lines.addPath(path);
        areas.addPath(path);
    };
    switch (end) {
    case LineEnd::openArrow: lines.addPath(through({from(deep, half), at, from(deep, -half)}, false)); return at;
    case LineEnd::reverseOpenArrow: lines.addPath(through({from(-deep, half), at, from(-deep, -half)}, false)); return at;
    case LineEnd::closedArrow: closed({from(deep, half), at, from(deep, -half)}); return inside(deep);
    case LineEnd::reverseClosedArrow: closed({from(-deep, half), at, from(-deep, -half)}); return at;
    case LineEnd::butt: lines.addPath(through({from(0, half), from(0, -half)}, false)); return at;
    case LineEnd::slash: lines.addPath(through({from(-deep / 2, half / 2 + size * 0.183), from(deep / 2, -half / 2 - size * 0.183)}, false)); return at;
    case LineEnd::square: closed({from(half, half), from(half, -half), from(-half, -half), from(-half, half)}); return inside(half);
    case LineEnd::diamond: closed({from(half, 0), from(0, -half), from(-half, 0), from(0, half)}); return inside(half);
    case LineEnd::circle: {
        QPainterPath path;
        path.addEllipse(at, half, half);
        lines.addPath(path);
        areas.addPath(path);
        return inside(half);
    }
    case LineEnd::none: break;
    }
    return at;
}

// A line through the points with its two ends.
void addLine(std::vector<PaintedShape>& shapes, const Annotation& a, std::vector<QPointF> points, const QColor& color, LineEnd fromEnd,
             LineEnd toEnd) {
    if (points.size() < 2) return;
    QPainterPath ends;
    QPainterPath areas;
    const QPointF first = addEnd(ends, areas, fromEnd, points.front(), points[1], a.width);
    const QPointF last = addEnd(ends, areas, toEnd, points.back(), points[points.size() - 2], a.width);
    points.front() = first;
    points.back() = last;
    if (a.fill != 0 && !areas.isEmpty()) shapes.push_back({areas, fillOf(a)});
    QPainterPath path = through(points, false);
    if (a.dash.empty()) path.addPath(ends); // one shape: where they meet, a see-through line is not darker
    else if (!ends.isEmpty()) shapes.push_back({ends, color, a.width, Qt::RoundCap, Qt::RoundJoin}); // never broken
    // Round caps would close the gaps of a thick line.
    shapes.push_back({path, color, a.width, a.dash.empty() ? Qt::RoundCap : Qt::FlatCap, Qt::RoundJoin, a.dash});
}

// Bumps along a closed outline, outwards.
QPainterPath cloudAlong(std::vector<QPointF> corners, double step) {
    double area = 0;
    for (std::size_t i = 0; i < corners.size(); ++i) {
        const QPointF p = corners[i];
        const QPointF q = corners[(i + 1) % corners.size()];
        area += p.x() * q.y() - q.x() * p.y();
    }
    if (area < 0) std::ranges::reverse(corners); // now clockwise as shown, so left of the way is out
    QPainterPath path;
    path.moveTo(corners.front());
    for (std::size_t i = 0; i < corners.size(); ++i) {
        const QPointF from = corners[i];
        const QPointF way = corners[(i + 1) % corners.size()] - from;
        const double length = std::hypot(way.x(), way.y());
        if (length < 1e-6) continue;
        const int bumps = std::max(1, static_cast<int>(std::lround(length / step)));
        const QPointF one = way / bumps;
        const QPointF out = QPointF{one.y(), -one.x()} * 0.6; // reaches 0.45 of its length
        for (int n = 0; n < bumps; ++n) {
            const QPointF start = from + one * n;
            path.cubicTo(start - one * 0.1 + out, start + one * 1.1 + out, start + one);
        }
    }
    path.closeSubpath();
    return path;
}

std::vector<QPointF> ellipseCorners(const QRectF& r, double step) {
    // Close points first, then every so far along them, so the bumps are equally long.
    constexpr int fine = 720;
    std::vector<QPointF> close;
    std::vector<double> along{0};
    for (int i = 0; i <= fine; ++i) {
        const double angle = 2 * std::numbers::pi * i / fine;
        close.push_back(r.center() + QPointF{std::cos(angle) * r.width() / 2, std::sin(angle) * r.height() / 2});
        if (i > 0) along.push_back(along.back() + QLineF{close[static_cast<std::size_t>(i) - 1], close.back()}.length());
    }
    const int bumps = std::max(4, static_cast<int>(std::lround(along.back() / step)));
    std::vector<QPointF> corners;
    std::size_t at = 0;
    for (int n = 0; n < bumps; ++n) {
        const double wanted = along.back() * n / bumps;
        while (at + 1 < along.size() && along[at] < wanted) ++at;
        corners.push_back(close[at]);
    }
    return corners;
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
        // As thick as Foxit draws them, and where: through the middle, or along the lower edge.
        const double thickness = std::max(0.5, height / 8.0);
        const double level = a.kind == Kind::strikeout || a.kind == Kind::caret ? 0.5 : 0;
        const QLineF base{bl + up * level, br + (tr - br) * level};
        path.moveTo(base.p1());
        if (a.kind == Kind::squiggly) {
            const double step = std::max(1.0, height / 4.0);
            const int steps = std::max(1, static_cast<int>(base.length() / step));
            for (int i = 1; i <= steps; ++i) path.lineTo(base.pointAt(double(i) / steps) - (i % 2 ? up / 4 : QPointF{}));
        } else {
            path.lineTo(base.p2());
        }
        shapes.push_back({path, color, thickness, Qt::FlatCap, Qt::RoundJoin});
    }
}

// The pictures the PDF standard names, each drawn on a field of 20; any other name is a sheet.
void addNote(std::vector<PaintedShape>& shapes, const Annotation& a, const QColor& color, PageSize page) {
    const QRectF r = rectOf(a.rect, page);
    const double u = std::min(r.width(), r.height()) / 20.0;
    QColor edge = color.darker(220);
    edge.setAlphaF(color.alphaF());
    const auto at = [&](double x, double y) { return r.topLeft() + QPointF{x, y} * u; };
    const auto box = [&](double left, double top, double right, double bottom) { return QRectF{at(left, top), at(right, bottom)}; };
    QPainterPath body;
    QPainterPath line;
    body.setFillRule(Qt::WindingFill);
    if (a.text.icon == "Comment") {
        body.addRoundedRect(box(1.5, 2.5, 18.5, 13.5), 2 * u, 2 * u);
        QPainterPath tail{at(5, 13)};
        for (const QPointF& p : {at(5, 18), at(10, 13)}) tail.lineTo(p);
        body = body.united(tail);
        line = body;
        for (const double y : {6.0, 9.5}) {
            line.moveTo(at(5, y));
            line.lineTo(at(y < 7 ? 15 : 12, y));
        }
    } else if (a.text.icon == "Help") {
        body.addEllipse(box(1.5, 1.5, 18.5, 18.5));
        line = body;
        line.moveTo(at(7, 8));
        line.cubicTo(at(7, 3.5), at(13, 3.5), at(13, 7.5));
        line.cubicTo(at(13, 10), at(10, 9.5), at(10, 12.5));
        line.moveTo(at(10, 14.2));
        line.lineTo(at(10, 15.8));
    } else if (a.text.icon == "Key") {
        body.addEllipse(box(1.5, 5, 11.5, 15));
        body.addEllipse(box(4, 8.5, 7, 11.5));
        body.setFillRule(Qt::OddEvenFill);
        QPainterPath shaft;
        shaft.addPolygon(QPolygonF{{at(11, 8.8), at(18.5, 8.8), at(18.5, 14), at(16.3, 14), at(16.3, 11.2), at(14.6, 11.2), at(14.6, 13), at(12.6, 13), at(12.6, 11.2), at(11, 11.2), at(11, 8.8)}});
        body = body.united(shaft);
        line = body;
    } else if (a.text.icon == "Insert") {
        body.addPolygon(QPolygonF{{at(10, 3), at(18, 17), at(2, 17), at(10, 3)}});
        line = body;
    } else if (a.text.icon == "Paragraph") {
        body.addRoundedRect(box(1.5, 1.5, 18.5, 18.5), 2 * u, 2 * u);
        line = body;
        line.moveTo(at(14, 5));
        line.lineTo(at(9, 5));
        line.cubicTo(at(5, 5), at(5, 10.5), at(9, 10.5));
        line.lineTo(at(10, 10.5));
        for (const double x : {10.0, 12.5}) {
            line.moveTo(at(x, 5));
            line.lineTo(at(x, 15.5));
        }
    }
    if (!body.isEmpty()) {
        shapes.push_back({body, color});
        shapes.push_back({line, edge, u, Qt::RoundCap, Qt::RoundJoin});
        return;
    }
    // A sheet with a turned corner and three lines of writing.
    const QRectF s = r.adjusted(2 * u, 1.5 * u, -2 * u, -1.5 * u);
    const double fold = 5 * u;
    QPainterPath sheet{s.topLeft()};
    sheet.lineTo(s.right() - fold, s.top());
    sheet.lineTo(s.right(), s.top() + fold);
    sheet.lineTo(s.bottomRight());
    sheet.lineTo(s.bottomLeft());
    sheet.closeSubpath();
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
    if (a.fill != 0) {
        QPainterPath paper;
        paper.addRect(frame);
        shapes.push_back({paper, fillOf(a)});
    }
    if (isCallout(a)) {
        std::vector<QPointF> pointer;
        for (const Point& p : a.strokes.front().points) pointer.push_back(pt(p, page));
        Annotation plain = a; // the box's fill is not the arrow head's
        plain.fill = 0;
        plain.dash.clear();
        addLine(shapes, plain, std::move(pointer), frameOfBox(a), a.fromEnd, LineEnd::none);
    }
    if (isTextBox(a)) {
        const double half = std::min<double>(a.width, std::min(frame.width(), frame.height())) / 2; // the line stays inside
        QPainterPath box;
        box.addRect(frame.adjusted(half, half, -half, -half));
        shapes.push_back({box, frameOfBox(a), a.width, a.dash.empty() ? Qt::SquareCap : Qt::FlatCap, Qt::MiterJoin, a.dash});
    }
    const double inset = std::min(textInset(a), frame.width() / 4);
    const QRectF r = frame.adjusted(inset, inset, -inset, -inset);
    QPainterPath letters;
    letters.setFillRule(Qt::WindingFill);
    QPainterPath rules; // under and through the words
    QFont font = fontOf(a.text);
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(a.fontSize * textUnit))));
    font.setHintingPreference(QFont::PreferNoHinting);
    double y = 0;
    const QStringList paragraphs = QString::fromStdString(a.contents).split(u'\n');
    for (const QString& paragraph : paragraphs) {
        QTextLayout layout{paragraph, font};
        const bool rightToLeft = readsRightToLeft(a.text, paragraph);
        QTextOption option{alignmentOf(a.text.align, rightToLeft)};
        option.setTextDirection(rightToLeft ? Qt::RightToLeft : Qt::LeftToRight);
        option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        layout.setTextOption(option);
        layout.beginLayout();
        for (QTextLine line = layout.createLine(); line.isValid(); line = layout.createLine()) {
            line.setLineWidth(r.width() * textUnit);
            line.setPosition({0, y});
            QRectF words = line.naturalTextRect();
            // A line drawn out to both edges, which the last of a paragraph is not.
            if (a.text.align == TextAlign::justify && line.textStart() + line.textLength() < paragraph.size()) {
                words = line.rect();
                // Read from the right, Qt gives the space it was broken at a place at the edge.
                int spaces = 0;
                while (spaces < line.textLength() && paragraph.at(line.textStart() + line.textLength() - 1 - spaces).isSpace()) ++spaces;
                if (rightToLeft) line.setPosition({spaces * QFontMetricsF{font}.horizontalAdvance(u' '), y});
            }
            const double base = y + line.ascent();
            const double thick = a.fontSize * textUnit / 16;
            if (a.text.underline && words.width() > 0) rules.addRect(words.left(), base + 1.5 * thick, words.width(), thick);
            if (a.text.strikeout && words.width() > 0) rules.addRect(words.left(), base - a.fontSize * textUnit * 0.27, words.width(), thick);
            y += line.height() * a.text.spacing;
        }
        layout.endLayout();
        for (const QGlyphRun& run : layout.glyphRuns()) {
            const QRawFont face = run.rawFont();
            const auto glyphs = run.glyphIndexes();
            const auto places = run.positions();
            for (qsizetype i = 0; i < glyphs.size(); ++i) letters.addPath(face.pathForGlyph(glyphs[i]).translated(places[i]));
        }
    }
    const QTransform place = QTransform::fromScale(1 / textUnit, 1 / textUnit) * QTransform::fromTranslate(r.left(), r.top());
    for (const QPainterPath& part : {letters, rules}) {
        if (part.isEmpty()) continue;
        PaintedShape shape{place.map(part), color};
        shape.words = true;
        shapes.push_back(std::move(shape));
    }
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

QFont fontOf(const TextLook& look) {
    QFont font{look.family.empty() ? QStringLiteral("Segoe UI") : QString::fromStdString(look.family)};
    font.setPixelSize(100);
    font.setBold(look.bold);
    font.setItalic(look.italic);
    return font;
}

Qt::Alignment alignmentOf(TextAlign align, bool rightToLeft) {
    switch (align) {
    case TextAlign::left: return Qt::AlignLeft;
    case TextAlign::center: return Qt::AlignHCenter;
    case TextAlign::right: return Qt::AlignRight;
    case TextAlign::justify: return Qt::AlignJustify;
    case TextAlign::natural: break;
    }
    return rightToLeft ? Qt::AlignRight : Qt::AlignLeft;
}

bool readsRightToLeft(const TextLook& look, const QString& words) {
    return look.flow == TextFlow::natural ? words.isRightToLeft() : look.flow == TextFlow::rightToLeft;
}

double textInset(const Annotation& a) { return isTextBox(a) ? a.width + 2.0 : 0.0; }

bool darkensPaper(const Annotation& a) {
    return a.kind == Kind::highlight || (a.kind == Kind::ink && a.opacity < 1.0f);
}

QTransform turnOf(const Annotation& a, PageSize page) {
    if (a.turn == 0.0f) return {};
    const QPointF middle = pt(middleOf(a.rect), page);
    return QTransform::fromTranslate(-middle.x(), -middle.y()) * QTransform{}.rotate(a.turn) * QTransform::fromTranslate(middle.x(), middle.y());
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
    case Kind::caret: {
        addMarkup(shapes, a, color, page); // the words it replaces
        const QRectF r = rectOf(a.rect, page);
        const double line = std::min(r.width() / 5, r.height() / 7.5);
        const QRectF in = r.adjusted(line, line, -line, -line);
        QPainterPath mark{in.bottomLeft()};
        mark.lineTo(in.center().x(), in.top());
        mark.lineTo(in.bottomRight());
        shapes.push_back({mark, color, line, Qt::FlatCap, Qt::MiterJoin});
        break;
    }
    case Kind::note: addNote(shapes, a, color, page); break;
    case Kind::freeText: addText(shapes, a, color, page); break;
    case Kind::line:
    case Kind::arrow: addLine(shapes, a, {pt(a.from, page), pt(a.to, page)}, color, a.fromEnd, a.toEnd); break;
    case Kind::polyline:
    case Kind::polygon: {
        std::vector<QPointF> points;
        if (!a.strokes.empty()) for (const Point& p : a.strokes.front().points) points.push_back(pt(p, page));
        if (a.kind == Kind::polyline) {
            addLine(shapes, a, std::move(points), color, a.fromEnd, a.toEnd);
            break;
        }
        if (points.size() < 3) break;
        const QPainterPath path = a.cloud > 0 ? cloudAlong(std::move(points), cloudStep(a)) : through(points, true);
        if (a.fill != 0) {
            QPainterPath area = path;
            if (a.opacity < 1.0f && a.dash.empty() && a.cloud <= 0) {
                QPainterPathStroker line; // see-through, the fill ends where the line begins
                line.setWidth(a.width);
                line.setJoinStyle(Qt::RoundJoin);
                if (a.width > 0) area = area.subtracted(line.createStroke(path));
            }
            shapes.push_back({area, fillOf(a)});
        }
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
            if (a.cloud > 0 && box.width() > 0 && box.height() > 0) {
                return cloudAlong(a.kind == Kind::ellipse ? ellipseCorners(box, cloudStep(a))
                                                          : std::vector{box.topLeft(), box.topRight(), box.bottomRight(), box.bottomLeft()},
                                  cloudStep(a));
            }
            if (a.kind == Kind::rectangle) path.addRect(box);
            else path.addEllipse(box);
            return path;
        };
        if (a.fill != 0) {
            // See-through, the fill ends where the line begins: over each other they would show darker.
            const bool apart = a.opacity < 1.0f && a.dash.empty() && a.cloud <= 0;
            const double dx = apart ? std::min(inset, r.width() / 2) : 0;
            const double dy = apart ? std::min(inset, r.height() / 2) : 0;
            shapes.push_back({outline(r.adjusted(dx, dy, -dx, -dy)), fillOf(a)});
        }
        shapes.push_back({outline(r), color, a.width, a.dash.empty() ? Qt::SquareCap : Qt::FlatCap, a.cloud > 0 ? Qt::RoundJoin : Qt::MiterJoin,
                          a.dash});
        break;
    }
    case Kind::other: break; // only the PDF engine knows its look
    }
    if (a.turn != 0.0f) {
        const QTransform turn = turnOf(a, page);
        for (PaintedShape& shape : shapes) shape.path = turn.map(shape.path);
    }
    return shapes;
}

void paintAnnotation(QPainter& painter, const Annotation& a, PageSize page) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    if (darkensPaper(a)) painter.setCompositionMode(QPainter::CompositionMode_Multiply);
    for (const PaintedShape& shape : shapesOf(a, page)) {
        if (shape.words && a.turn == 0.0f) painter.setClipRect(rectOf(a.rect, page), Qt::IntersectClip);
        else if (shape.words) {
            QPainterPath box;
            box.addRect(rectOf(a.rect, page));
            painter.setClipPath(turnOf(a, page).map(box), Qt::IntersectClip);
        }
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
