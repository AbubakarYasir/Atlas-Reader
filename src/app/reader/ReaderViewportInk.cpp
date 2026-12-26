// ReaderViewport, N6.3 part: annotations on the page and the tools that draw them.
//
// A page texture holds the page with everything Atlas draws on it. When something
// changes, only the 256-pixel tiles it touches are painted again, from the page
// image kept without Atlas's drawing, and laid over the texture. So a stroke shows
// in the next frame, and nothing here waits for the PDF engine or for storage.

#include "app/annotations/AnnotationPainter.h"
#include "app/annotations/AnnotationStyle.h"
#include "app/reader/DocumentTextWorker.h"
#include "app/reader/PageThumbnailProvider.h"
#include "app/reader/PdfRenderWorker.h"
#include "app/reader/ReaderController.h"
#include "app/reader/ReaderViewport.h"
#include "core/annotations/ShapeFit.h"
#include "core/bookmarks/Utf8.h"

#include <QCursor>
#include <QFont>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QLineF>
#include <QMouseEvent>
#include <QPixmap>
#include <QPointingDevice>
#include <QQmlFile>
#include <QQuickWindow>
#include <QStyleHints>
#include <QSvgRenderer>
#include <QTabletEvent>
#include <QTextBlockFormat>
#include <QTextCursor>
#include <QTextDocument>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>

namespace atlas::app {

using namespace annotations;
using atlas::reader::TextureKey;

namespace {

constexpr double leastStep = 0.3;         // points; smaller moves are the hand shaking
constexpr double keptDetail = 0.08;       // points; finer than any screen or printer shows
constexpr double grabSlop = 3.0;          // points around a line that still select it
constexpr qreal heldStill = 3.0;          // logical pixels a hand moves that holds still
constexpr qreal handleReach = 9.0;        // logical pixels around a handle
constexpr qreal fingerReach = 22.0;       // the same for a finger, which covers what it touches
constexpr QSizeF signSize{12, 11};        // logical pixels: the sign of a note
constexpr qreal turnHandleAbove = 22.0;   // from the frame to the round handle (AnnotationOverlay.qml)
constexpr int restingHandMs = 1000;
constexpr std::size_t mostJoinedStrokes = 50;
constexpr std::size_t mostJoinedPoints = 2000;
constexpr double steadyShare = 0.45;      // of the way to the pointer, when steadying
constexpr double noteSide = 20.0;         // points
constexpr double textPadding = 2.0;       // points
constexpr PageSize clickedBox{150, 36};   // points: a text box that was clicked, not drawn

// A text pointer with the tool's picture beside it, dark with a light edge: seen on any page.
// Drawn in whole pixels of the screen, or its thin lines would blur.
QCursor textPointer(const QUrl& tool, double dpr) {
    const int unit = std::max(1, static_cast<int>(std::lround(dpr)));
    const int iconSide = static_cast<int>(std::lround(20 * dpr));
    const QPoint spot{iconSide + 5 * unit, 11 * unit};
    QPixmap picture{spot.x() + 5 * unit, std::max(spot.y() + 11 * unit, spot.y() + iconSide)};
    picture.fill(Qt::transparent);
    const auto tinted = [&](const QColor& color) {
        QPixmap icon{iconSide, iconSide};
        icon.fill(Qt::transparent);
        QPainter painter{&icon};
        if (!tool.isEmpty()) // the picture comes right after the tool
            QSvgRenderer{QQmlFile::urlToLocalFileOrQrc(tool)}.render(&painter, QRectF{0, 0, double(iconSide), double(iconSide)});
        painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        painter.fillRect(icon.rect(), color);
        return icon;
    };
    const QRect bars[] = {{spot.x(), spot.y() - 8 * unit, unit, 17 * unit},
                          {spot.x() - 3 * unit, spot.y() - 9 * unit, 7 * unit, unit},
                          {spot.x() - 3 * unit, spot.y() + 9 * unit, 7 * unit, unit}};
    QPainter painter{&picture};
    for (const QRect& bar : bars) painter.fillRect(bar.adjusted(-unit, -unit, unit, unit), Qt::white);
    for (const QRect& bar : bars) painter.fillRect(bar, Qt::black);
    const QPoint at{unit, spot.y() - unit};
    const QPixmap edge = tinted(Qt::white);
    for (int x = -unit; x <= unit; x += unit)
        for (int y = -unit; y <= unit; y += unit) painter.drawPixmap(at + QPoint{x, y}, edge);
    painter.drawPixmap(at, tinted(Qt::black));
    painter.end();
    picture.setDevicePixelRatio(dpr);
    return QCursor{picture, static_cast<int>(std::lround(spot.x() / dpr)), static_cast<int>(std::lround(spot.y() / dpr))};
}

bool isPlaced(int tool) { return tool >= ReaderViewport::SelectAnnotationTool; }
bool isTextMarkupTool(int tool) {
    return (tool >= ReaderViewport::HighlightTool && tool <= ReaderViewport::SquigglyTool) || tool == ReaderViewport::ReplaceTextTool;
}

// The comment is what this tool makes.
bool madeBy(int tool, const Annotation& a) {
    switch (tool) {
    case ReaderViewport::PencilTool:
    case ReaderViewport::MarkerTool: return a.kind == Kind::ink && !isArc(a);
    case ReaderViewport::ArcTool: return isArc(a);
    case ReaderViewport::HighlightTool:
    case ReaderViewport::AreaHighlightTool: return a.kind == Kind::highlight;
    case ReaderViewport::UnderlineTool: return a.kind == Kind::underline;
    case ReaderViewport::StrikeoutTool: return a.kind == Kind::strikeout;
    case ReaderViewport::SquigglyTool: return a.kind == Kind::squiggly;
    case ReaderViewport::ReplaceTextTool: return a.kind == Kind::caret && !a.quads.empty();
    case ReaderViewport::InsertTextTool: return a.kind == Kind::caret && a.quads.empty();
    case ReaderViewport::LineTool: return a.kind == Kind::line;
    case ReaderViewport::ArrowTool: return a.kind == Kind::arrow;
    case ReaderViewport::RectangleTool: return a.kind == Kind::rectangle;
    case ReaderViewport::EllipseTool: return a.kind == Kind::ellipse;
    case ReaderViewport::NoteTool: return a.kind == Kind::note;
    case ReaderViewport::TypewriterTool: return a.kind == Kind::freeText && !isTextBox(a) && !isCallout(a);
    case ReaderViewport::TextboxTool: return isTextBox(a) && !isCallout(a);
    case ReaderViewport::CalloutTool: return isCallout(a);
    case ReaderViewport::PolygonTool: return a.kind == Kind::polygon && a.cloud <= 0;
    case ReaderViewport::CloudTool: return a.kind == Kind::polygon && a.cloud > 0;
    case ReaderViewport::PolylineTool: return a.kind == Kind::polyline;
    default: return false;
    }
}

Kind markupKind(int tool) {
    switch (tool) {
    case ReaderViewport::UnderlineTool: return Kind::underline;
    case ReaderViewport::StrikeoutTool: return Kind::strikeout;
    case ReaderViewport::SquigglyTool: return Kind::squiggly;
    case ReaderViewport::ReplaceTextTool: return Kind::caret;
    default: return Kind::highlight;
    }
}

Rect rectBetween(Point a, Point b) {
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)};
}
Point onPage(Point p) { return {std::clamp(p.x, 0.0, 1.0), std::clamp(p.y, 0.0, 1.0)}; }

bool byCorners(int tool) {
    return tool == ReaderViewport::PolygonTool || tool == ReaderViewport::PolylineTool || tool == ReaderViewport::CloudTool;
}

// `to` turned to the nearest 15 degrees round `from`.
Point evenly(Point from, Point to, PageSize size) {
    constexpr double step = std::numbers::pi / 12;
    const double dx = (to.x - from.x) * size.width;
    const double dy = (to.y - from.y) * size.height;
    const double angle = std::round(std::atan2(dy, dx) / step) * step;
    const double length = std::hypot(dx, dy);
    return {from.x + std::cos(angle) * length / size.width, from.y + std::sin(angle) * length / size.height};
}

// Where a mark on words begins and ends: the place to take hold of, and a place
// inside the letter there.
struct MarkEnd final {
    Point grip;
    Point letter;
};
// After the last of the words that are replaced.
Rect caretAfter(const std::vector<Quad>& quads, bool rightToLeft, PageSize size) {
    const Quad& q = quads.back();
    const Rect line = unite(rectBetween(q.topLeft, q.bottomRight), rectBetween(q.topRight, q.bottomLeft));
    return caretOnLine((rightToLeft ? line.left : line.right) * size.width, line.top * size.height, line.bottom * size.height, size.width, size.height);
}

std::array<MarkEnd, 2> markEnds(const Annotation& mark) {
    const auto box = [](const Quad& q) { return unite(rectBetween(q.topLeft, q.bottomRight), rectBetween(q.topRight, q.bottomLeft)); };
    const Rect first = box(mark.quads.front());
    const Rect last = box(mark.quads.back());
    const Rect all = bounds(mark);
    // A mark from left to right leaves room before its first line and after its last.
    const bool leftToRight = (first.left - all.left) + (all.right - last.right) >= (all.right - first.right) + (last.left - all.left);
    const auto end = [](const Rect& line, bool atLeft) {
        const double inside = std::min(0.002, line.width() / 4);
        return MarkEnd{{atLeft ? line.left : line.right, line.bottom},
                       {atLeft ? line.left + inside : line.right - inside, (line.top + line.bottom) / 2}};
    };
    return {end(first, leftToRight), end(last, !leftToRight)};
}

// Where `at` stands round `middle`, in degrees clockwise from straight above.
qreal degreesRound(QPointF middle, QPointF at) {
    return std::atan2(at.x() - middle.x(), middle.y() - at.y()) * 180.0 / std::numbers::pi;
}

} // namespace

QRect inkTileRect(int tile, QSize pixels) {
    const int across = inkTileColumns(pixels);
    return QRect{tile % across * inkTileSize, tile / across * inkTileSize, inkTileSize, inkTileSize}.intersected(QRect{{0, 0}, pixels});
}

// ------------------------------------------------------------- the document

void ReaderViewport::setAnnotations(AnnotationDocument* annotations) {
    if (annotations_ == annotations) return;
    if (annotations_) disconnect(annotations_, nullptr, this, nullptr);
    endGesture(false);
    annotations_ = annotations;
    awaitComments_ = false;
    if (annotations_) {
        connect(annotations_, &AnnotationDocument::pagesChanged, this, &ReaderViewport::onAnnotationPages);
        connect(annotations_, &AnnotationDocument::selectionChanged, this, [this] {
            const auto& chosen = annotations_->selected();
            if (chosen.size() != 1 || chosen.front() != focusedAnnotation_.toStdString()) setFocusedAnnotation({});
            emit selectionFrameChanged();
        });
        connect(annotations_, &AnnotationDocument::statusChanged, this, [this] {
            redrawAnnotations();
            if (awaitComments_ && annotations_->status() != QStringLiteral("saving")) {
                awaitComments_ = false;
                scheduleRender();
            }
        });
        connect(annotations_, &AnnotationDocument::aboutToSave, this, [this] { endGesture(true); });
        connect(annotations_, &AnnotationDocument::showAllChanged, this, &ReaderViewport::redrawAnnotations);
    }
    emit annotationsChanged();
    redrawAnnotations();
}

void ReaderViewport::redrawAnnotations() {
    QSet<int> all;
    for (const auto& entry : paints_) all.insert(entry.first);
    onAnnotationPages(all);
}

PageSize ReaderViewport::pageSize(std::size_t page) const {
    const QSizeF size = uprightPageSize(page);
    return {size.width(), size.height()};
}

PageRaster ReaderViewport::rasterFor(const TextureKey& key, QSize pixels) const {
    return {pixels, static_cast<int>(key.rotation), pageSize(key.page)};
}

std::shared_ptr<const PagePaint> ReaderViewport::paintFor(int page) {
    auto& paint = paints_[page];
    if (!paint) {
        paint = std::make_shared<const PagePaint>(
            annotations_ ? planPagePaint(annotations_->editor(), static_cast<std::uint32_t>(page), pageSize(static_cast<std::size_t>(page)),
                                 annotations_->showAll())
                 : PagePaint{});
    }
    return paint;
}

quint64 ReaderViewport::pagePicture(int page) {
    if (page < 0 || static_cast<std::size_t>(page) >= layout_.pageCount()) return 0;
    const auto paint = paintFor(page);
    if (paint->draw.empty() && paint->mask.empty()) {
        pictures_.erase(page);
        return 0;
    }
    auto& picture = pictures_[page];
    if (picture.first != paint) picture = {paint, PageThumbnailProvider::offer(paint)};
    return picture.second;
}

void ReaderViewport::onAnnotationPages(const QSet<int>& pages) {
    bool renderAgain = false;
    for (const int page : pages) {
        if (page < 0 || static_cast<std::size_t>(page) >= layout_.pageCount()) continue;
        const auto known = paints_.find(page);
        if (known == paints_.end()) continue; // never shown yet
        const auto before = std::exchange(known->second, nullptr);
        const auto after = paintFor(page);
        emit pagePictureChanged(page);
        renderAgain = renderAgain || parts_.contains(page) || partsAsked_.contains(page);
        for (auto& [key, raster] : rasters_) {
            if (key.page != static_cast<std::uint32_t>(page) || key.documentRevision != documentRevision_) continue;
            if (!before->samePage(*after) || raster.base.isNull()) {
                raster.stale = true;
                renderAgain = true;
            }
            markDifference(key, raster, *before, *after);
            raster.paint = after;
        }
    }
    if (renderAgain) scheduleRender();
    emit selectionFrameChanged();
    polish();
    if (noteSigns_) update(); // words alone change nothing on the page image
}

// ------------------------------------------------------------------- tiles

void ReaderViewport::markTiles(const TextureKey& key, InkRaster& raster, const Rect& area, bool settledToo) {
    if (raster.base.isNull()) return;
    const QSize pixels = raster.base.size();
    const QRect r = rasterFor(key, pixels).toPixels(area);
    if (r.isEmpty()) return;
    for (int y = r.top() / inkTileSize; y <= r.bottom() / inkTileSize; ++y) {
        for (int x = r.left() / inkTileSize; x <= r.right() / inkTileSize; ++x) {
            const int tile = y * inkTileColumns(pixels) + x;
            raster.dirty.insert(tile);
            if (settledToo) raster.settled.erase(tile);
        }
    }
}

void ReaderViewport::markDifference(const TextureKey& key, InkRaster& raster, const PagePaint& before, const PagePaint& after) {
    const PageSize size = pageSize(key.page);
    std::unordered_map<std::string_view, const Annotation*> old;
    for (const Annotation& a : before.draw) old.emplace(a.id, &a);
    for (const Annotation& a : after.draw) {
        const auto same = old.find(a.id);
        if (same == old.end()) {
            markTiles(key, raster, paintedArea(a, size), true);
            continue;
        }
        if (!(*same->second == a)) {
            markTiles(key, raster, paintedArea(*same->second, size), true);
            markTiles(key, raster, paintedArea(a, size), true);
        }
        old.erase(same);
    }
    for (const auto& [id, a] : old) markTiles(key, raster, paintedArea(*a, size), true);
}

void ReaderViewport::markLive(const Rect& area) {
    for (auto& [key, raster] : rasters_) {
        if (key.page == gesturePage_) markTiles(key, raster, area, false);
    }
    polish();
}

void ReaderViewport::setLive(std::optional<Annotation> live) {
    if (live_) markLive(paintedArea(*live_, pageSize(gesturePage_)));
    live_ = std::move(live);
    if (live_) markLive(paintedArea(*live_, pageSize(gesturePage_)));
    else for (auto& [key, raster] : rasters_) raster.settled.clear();
}

void ReaderViewport::dropRaster(const TextureKey& key) {
    rasters_.erase(key);
    tileUploads_.erase(key);
    tileReleases_.push_back(key);
}

void ReaderViewport::updatePolish() {
    bool painted = false;
    for (auto& [key, raster] : rasters_) {
        if (raster.dirty.empty() || raster.base.isNull() || !raster.paint) continue;
        const QSize pixels = raster.base.size();
        const PageRaster page = rasterFor(key, pixels);
        const bool withLive = live_ && key.page == gesturePage_;
        for (const int tile : raster.dirty) {
            const QRect area = inkTileRect(tile, pixels);
            if (area.isEmpty()) continue;
            auto settled = raster.settled.find(tile);
            QImage image;
            if (settled != raster.settled.end()) {
                image = settled->second;
            } else {
                image = raster.base.copy(area);
                paintAnnotations(image, area.topLeft(), raster.paint->draw, page);
                if (withLive) raster.settled.emplace(tile, image);
            }
            if (withLive) paintAnnotations(image, area.topLeft(), {*live_}, page);
            applyReadingColors(image, key.theme);
            tileUploads_[key][tile] = std::move(image);
        }
        raster.dirty.clear();
        painted = true;
    }
    if (painted) update();
}

// ------------------------------------------------------------ places on a page

Point ReaderViewport::toFraction(std::size_t page, QPointF itemPos) const {
    const QPointF points = contentToPoints(page, toContent(itemPos));
    const PageSize size = pageSize(page);
    return {points.x() / size.width, points.y() / size.height};
}

QRectF ReaderViewport::toItem(std::size_t page, const Rect& area) const {
    const PageSize size = pageSize(page);
    return pointsToContent(page, QRectF{area.left * size.width, area.top * size.height, area.width() * size.width,
                                        area.height() * size.height})
        .translated(horizontalInset() - contentX_, -contentY_);
}

std::optional<Rect> ReaderViewport::selectionBounds(int* page) const {
    if (!annotations_ || annotations_->selected().empty()) return std::nullopt;
    std::optional<Rect> box;
    std::optional<std::uint32_t> on;
    for (const auto& id : annotations_->selected()) {
        const Annotation* a = annotations_->editor().find(id);
        if (a == nullptr) continue;
        if (on && *on != a->page) return std::nullopt; // on several pages: chosen in the list
        on = a->page;
        const Rect r = annotations_->selected().size() == 1 ? annotations::frameOf(*a) : bounds(*a);
        box = box ? unite(*box, r) : r;
    }
    if (page != nullptr && on) *page = static_cast<int>(*on);
    return box;
}

QRectF ReaderViewport::selectionFrame() const {
    int page = -1;
    const auto box = selectionBounds(&page);
    if (!box || page < 0 || static_cast<std::size_t>(page) >= layout_.pageCount()) return {};
    if (singlePageMode() && layout_.rowOf(static_cast<std::size_t>(page)) != singleRow_) return {};
    return toItem(static_cast<std::size_t>(page), *box).adjusted(-4, -4, 4, 4);
}

QRectF ReaderViewport::pageFrame(int page) const {
    if (page < 0 || static_cast<std::size_t>(page) >= layout_.pageCount()) return {};
    const auto on = static_cast<std::size_t>(page);
    return singlePageMode() && layout_.rowOf(on) != singleRow_ ? QRectF{} : toItem(on, Rect{0, 0, 1, 1});
}

QRectF ReaderViewport::frameOf(const QString& id) const {
    const Annotation* a = annotations_ ? annotations_->editor().find(id.toStdString()) : nullptr;
    if (a == nullptr || pageFrame(static_cast<int>(a->page)).isEmpty()) return {};
    return toItem(a->page, bounds(*a));
}

QRectF ReaderViewport::textSelectionFrame() const {
    // Over several pages: the part on the last of them, where the drag ended.
    if (selection_.empty() || pageFrame(selection_.back().page).isEmpty()) return {};
    QRectF points;
    for (const QVariant& rect : selection_.back().rects) points = points.united(rect.toRectF());
    const auto on = static_cast<std::size_t>(selection_.back().page);
    return pointsToContent(on, points).translated(horizontalInset() - contentX_, -contentY_);
}

bool ReaderViewport::selectionResizable() const {
    const Annotation* only = onlySelected();
    return selectionSizable() && (only == nullptr || (only->kind != Kind::line && only->kind != Kind::arrow)); // those by their ends
}

bool ReaderViewport::selectionSizable() const {
    if (!annotations_ || !annotations_->canEdit() || annotations_->selected().empty() || !selectionBounds()) return false;
    return std::all_of(annotations_->selected().begin(), annotations_->selected().end(), [this](const std::string& id) {
        const Annotation* a = annotations_->editor().find(id);
        return a != nullptr && a->editable && !a->locked && a->state != StorageState::conflict && !followsWords(a->kind) && a->kind != Kind::note;
    });
}

QColor ReaderViewport::shownColor(const QColor& color, int colors) const { return readingColor(color, colors); }

bool ReaderViewport::selectionTurnable() const {
    if (!annotations_ || !annotations_->canEdit() || annotations_->selected().empty() || !selectionBounds()) return false;
    return std::ranges::all_of(annotations_->selected(), [this](const std::string& id) {
        const Annotation* a = annotations_->editor().find(id);
        return a != nullptr && a->editable && !a->locked && a->state != StorageState::conflict && canTurn(*a);
    });
}

qreal ReaderViewport::selectionTurn() const {
    const Annotation* a = onlySelected();
    return a != nullptr ? a->turn : 0;
}

bool ReaderViewport::turnSelection(qreal degrees) {
    int page = -1;
    if (!selectionTurnable() || !selectionBounds(&page) || page < 0 || static_cast<std::size_t>(page) >= layout_.pageCount()) return false;
    annotations_->dragTurn(degrees, pageSize(static_cast<std::size_t>(page)));
    annotations_->endDrag(true);
    emit selectionFrameChanged();
    return true;
}

QSizeF ReaderViewport::selectionSize() const {
    int page = -1;
    const auto box = selectionBounds(&page);
    if (!box || page < 0 || static_cast<std::size_t>(page) >= layout_.pageCount()) return {};
    const PageSize size = pageSize(static_cast<std::size_t>(page));
    return {box->width() * size.width, box->height() * size.height};
}

bool ReaderViewport::sizeSelection(qreal width, qreal height) {
    int page = -1;
    const auto from = selectionBounds(&page);
    if (!selectionSizable() || !from || page < 0 || static_cast<std::size_t>(page) >= layout_.pageCount()) return false;
    const PageSize size = pageSize(static_cast<std::size_t>(page));
    const auto fitted = [](double low, double was, double wanted) {
        if (!(was > 0)) return std::pair{low, low}; // a flat line has no height to change
        const double length = std::min(wanted, 1.0);
        const double start = std::clamp(low, 0.0, 1.0 - length);
        return std::pair{start, start + length};
    };
    const auto [left, right] = fitted(from->left, from->width(), width / size.width);
    const auto [top, bottom] = fitted(from->top, from->height(), height / size.height);
    annotations_->dragTo(*from, Rect{left, top, right, bottom});
    annotations_->endDrag(true);
    emit selectionFrameChanged();
    return true;
}

QRectF ReaderViewport::selectionLead() const {
    if (!annotations_ || annotations_->selected().size() < 2) return {};
    const Annotation* a = annotations_->editor().find(annotations_->selected().back());
    if (a == nullptr || pageFrame(static_cast<int>(a->page)).isEmpty()) return {};
    const std::vector<std::string> group = annotations_->editor().groupOf(a->id);
    if (group.size() >= annotations_->selected().size()) return {}; // nothing else to line up
    Rect box{};
    for (const std::string& id : group) box = unite(box, bounds(*annotations_->editor().find(id)));
    return toItem(a->page, box);
}

QPointF ReaderViewport::upright(QPointF at, QPointF middle) const {
    const qreal turn = selectionTurn();
    if (turn == 0) return at;
    return middle + QTransform{}.rotate(-turn).map(at - middle);
}

const Annotation* ReaderViewport::onlySelected() const {
    return annotations_ && annotations_->selected().size() == 1 ? annotations_->editor().find(annotations_->selected().front()) : nullptr;
}

QPointF ReaderViewport::itemPoint(std::size_t page, Point at) const { return toItem(page, {at.x, at.y, at.x, at.y}).topLeft(); }

QVariantList ReaderViewport::selectionOutlines() const {
    QVariantList out;
    if (!annotations_) return out;
    const std::vector<std::string>& chosen = annotations_->selected();
    for (const std::string& id : chosen) {
        const Annotation* a = annotations_->editor().find(id);
        if (a == nullptr || pageFrame(static_cast<int>(a->page)).isEmpty()) continue;
        if (followsWords(a->kind)) {
            if (a->kind == Kind::caret) out << toItem(a->page, a->rect);
            std::vector<Rect> lines; // the pieces of one line get one outline
            for (const Quad& q : a->quads) {
                const Rect piece = unite(rectBetween(q.topLeft, q.bottomRight), rectBetween(q.topRight, q.bottomLeft));
                const double middle = (piece.top + piece.bottom) / 2;
                if (!lines.empty() && middle > lines.back().top && middle < lines.back().bottom) lines.back() = unite(lines.back(), piece);
                else lines.push_back(piece);
            }
            for (const Rect& line : lines) out << toItem(a->page, line);
        } else if (chosen.size() > 1 || (a->kind != Kind::line && a->kind != Kind::arrow)) {
            out << toItem(a->page, chosen.size() > 1 ? bounds(*a) : annotations::frameOf(*a));
        }
    }
    return out;
}

QVariantList ReaderViewport::selectionGrips() const {
    const Annotation* a = onlySelected();
    if (a == nullptr || !annotations_->canEdit() || !a->editable || a->locked || a->state == StorageState::conflict
        || pageFrame(static_cast<int>(a->page)).isEmpty()) {
        return {};
    }
    QVariantList out;
    if (!a->quads.empty()) {
        for (const MarkEnd& end : markEnds(*a)) out << itemPoint(a->page, end.grip);
    } else {
        for (const Point& p : gripsOf(*a)) out << itemPoint(a->page, p);
    }
    return out;
}

int ReaderViewport::gripAt(QPointF at) const {
    const QVariantList grips = selectionGrips();
    const qreal reach = byFinger_ ? fingerReach : handleReach;
    for (int i = static_cast<int>(grips.size()) - 1; i >= 0; --i) {
        const QPointF off = at - grips[i].toPointF();
        if (std::abs(off.x()) <= reach && std::abs(off.y()) <= reach) return i;
    }
    return -1;
}

int ReaderViewport::handleAt(QPointF at) const {
    const QRectF f = selectionFrame();
    if (f.isEmpty()) return -1;
    at = upright(at, f.center());
    const qreal reach = byFinger_ ? fingerReach : handleReach;
    if (const QPointF off = at - QPointF{f.center().x(), f.top() - turnHandleAbove};
        selectionTurnable() && std::abs(off.x()) <= reach && off.y() >= -reach && off.y() <= (byFinger_ ? turnHandleAbove / 2 : reach)) {
        return 8;
    }
    if (!selectionResizable()) return -1;
    const QPointF handles[] = {f.topLeft(), {f.center().x(), f.top()}, f.topRight(), {f.right(), f.center().y()},
                               f.bottomRight(), {f.center().x(), f.bottom()}, f.bottomLeft(), {f.left(), f.center().y()}};
    // A finger reaches further, but the middle of something small still moves it.
    const auto within = [reach](qreal from, qreal low, qreal high) {
        const qreal inside = std::max(handleReach, std::min(reach, (high - low) / 3));
        const bool inwards = from >= low && from <= high;
        return inwards ? inside : reach;
    };
    const QPointF limit{within(at.x(), f.left(), f.right()), within(at.y(), f.top(), f.bottom())};
    // Corners first: on something small the handles lie over each other.
    for (const int i : {4, 2, 6, 0, 3, 5, 1, 7}) {
        const QPointF off = at - handles[i];
        if (std::abs(off.x()) <= limit.x() && std::abs(off.y()) <= limit.y()) return i;
    }
    return -1;
}

QString ReaderViewport::annotationAt(qreal x, qreal y) const {
    if (!annotations_ || !annotations_->showAll()) return {};
    const auto page = pageAtContent(toContent({x, y}));
    if (!page) return {};
    const double slop = std::max(grabSlop, (byFinger_ ? 12.0 : 4.0) / (zoom() * atlas::reader::kPointsToLogicalPixels));
    const Annotation* hit = annotations_->editor().at(static_cast<std::uint32_t>(*page), toFraction(*page, {x, y}), pageSize(*page), slop);
    return hit == nullptr ? QString{} : QString::fromStdString(hit->id);
}

std::string ReaderViewport::ownKindAt(QPointF at) const {
    const int tool = activeTool();
    if ((tool == PencilTool || tool == MarkerTool) && !inkChooses_) return {};
    const QString id = annotationAt(at.x(), at.y());
    const Annotation* a = id.isEmpty() ? nullptr : annotations_->editor().find(id.toStdString());
    return a != nullptr && madeBy(tool, *a) ? a->id : std::string{};
}

// A click with a drawing tool chose the comment. One that was only drawn a moment ago
// does not count: the next shape may begin on its edge.
bool ReaderViewport::holdsWithTool() const {
    return annotations_ && !clicked_.empty() && annotations_->selected().size() == 1 && annotations_->selected().front() == clicked_;
}

bool ReaderViewport::chooseWithTool(QPointF at) {
    std::string id = ownKindAt(at);
    if (id.empty()) return false;
    clicked_ = id;
    annotations_->select({std::move(id)});
    return true;
}

// ---- the sign that a mark or a shape has words

void ReaderViewport::setNoteSigns(bool show) {
    if (show == noteSigns_) return;
    noteSigns_ = show;
    emit inkStyleChanged();
    update();
}

// Where a mark on words ends, at the higher end of a line, else on the shape at the top right.
QRectF ReaderViewport::signPlace(const Annotation& a) const {
    QPointF middle;
    if (!a.quads.empty()) {
        const MarkEnd end = markEnds(a)[1];
        middle = itemPoint(a.page, {end.grip.x, 2 * end.letter.y - end.grip.y});
    } else if (a.kind == Kind::line || a.kind == Kind::arrow) {
        const QPointF from = itemPoint(a.page, a.from);
        const QPointF to = itemPoint(a.page, a.to);
        middle = (from.y() < to.y() ? from : to) + QPointF{signSize.width(), 0};
    } else {
        const QRectF frame = toItem(a.page, bounds(a));
        const QPointF corner = frame.topRight();
        middle = corner;
        if (a.kind == Kind::ellipse) middle = frame.center() + QPointF{frame.width(), -frame.height()} * (std::numbers::sqrt2 / 4);
        double least = std::numeric_limits<double>::max();
        for (const Stroke& stroke : a.strokes) {
            for (const Point& p : stroke.points) {
                const QPointF at = itemPoint(a.page, p);
                if (const double away = QLineF{at, corner}.length(); away < least) {
                    least = away;
                    middle = at;
                }
            }
        }
    }
    const QRectF page = pageFrame(static_cast<int>(a.page));
    return {std::round(std::clamp(middle.x() - signSize.width() / 2, page.left(), std::max(page.left(), page.right() - signSize.width()))),
            std::round(std::clamp(middle.y() - signSize.height() / 2, page.top(), std::max(page.top(), page.bottom() - signSize.height()))),
            signSize.width(), signSize.height()};
}

std::vector<std::pair<std::string, QRectF>> ReaderViewport::signs(std::size_t page) const {
    std::vector<std::pair<std::string, QRectF>> found;
    constexpr double leastZoom = 0.4; // on smaller pages they would hide the text
    if (!noteSigns_ || !annotations_ || !annotations_->showAll() || zoom() < leastZoom || pageFrame(static_cast<int>(page)).isEmpty()) return found;
    const auto here = annotations_->editor().onPage(static_cast<std::uint32_t>(page));
    std::unordered_set<std::string_view> answered;
    for (const Annotation* a : here) if (!a->replyTo.empty() && !a->hidden) answered.insert(a->replyTo);
    for (const Annotation* a : here) {
        if (a->hidden || !a->replyTo.empty() || a->kind == Kind::note || a->kind == Kind::caret) continue; // those are signs themselves
        if (answered.contains(a->id) || (a->kind != Kind::freeText && !a->contents.empty())) found.emplace_back(a->id, signPlace(*a));
    }
    return found;
}

QString ReaderViewport::signAt(QPointF at) const {
    const auto page = pageAtContent(toContent(at));
    if (!page) return {};
    const auto all = signs(*page);
    const auto hit = std::find_if(all.rbegin(), all.rend(), [&](const auto& sign) { return sign.second.adjusted(-2, -2, 2, 2).contains(at); });
    return hit == all.rend() ? QString{} : QString::fromStdString(hit->first);
}

void ReaderViewport::selectAnnotation(const QString& id, bool show) {
    if (!annotations_) return;
    const Annotation* a = annotations_->editor().find(id.toStdString());
    if (a == nullptr) return;
    annotations_->select({a->id});
    if (!show || a->page >= layout_.pageCount()) return;
    const QRectF frame = selectionFrame();
    if (!frame.isEmpty() && QRectF{0, 0, width(), height()}.contains(frame)) return;
    const Rect r = bounds(*a);
    const PageSize size = pageSize(a->page);
    recordJump();
    revealPoint(a->page, {r.left * size.width, r.top * size.height});
}

// ------------------------------------------------------------------- styles

void ReaderViewport::setInkColor(const QColor& color) {
    if (color == inkColor_) return;
    inkColor_ = color;
    emit inkStyleChanged();
    updateToolCursor();
}

void ReaderViewport::setInkWidth(qreal width) {
    width = std::clamp<qreal>(width, 0.1, 144.0);
    if (qFuzzyCompare(width, inkWidth_)) return;
    inkWidth_ = width;
    emit inkStyleChanged();
    updateToolCursor();
}

void ReaderViewport::setEraserSize(qreal size) {
    size = std::clamp<qreal>(size, 1.0, 144.0);
    if (qFuzzyCompare(size, eraserSize_)) return;
    eraserSize_ = size;
    emit inkStyleChanged();
    updateToolCursor();
}

// The pen and the eraser show their true size on the page.
void ReaderViewport::updateToolCursor() {
    const int tool = activeTool();
    const auto shape = [&]() -> std::optional<Qt::CursorShape> {
        switch (tool) {
        case HandTool:
            if (gesture_ == Gesture::none && (pressed_ ? byHand_ : hoverKind_ == 13)) return Qt::IBeamCursor;
            return (gesture_ == Gesture::none || spaceHeld_) && pressed_ ? Qt::ClosedHandCursor : Qt::OpenHandCursor;
        case SelectTool: return hoverKind_ == 13 ? Qt::IBeamCursor : Qt::ArrowCursor;
        case TypewriterTool: return Qt::IBeamCursor;
        case SelectAnnotationTool: return Qt::ArrowCursor;
        case HighlightTool:
        case UnderlineTool:
        case StrikeoutTool:
        case SquigglyTool:
        case ReplaceTextTool:
        case InsertTextTool:
        case PencilTool:
        case MarkerTool:
        case EraserTool: return std::nullopt;
        default: return Qt::CrossCursor;
        }
    }();
    if (shape) {
        setCursor(*shape);
        return;
    }
    if (isTextMarkupTool(tool) || tool == InsertTextTool) {
        setCursor(textPointer(toolPicture_, devicePixelRatio()));
        return;
    }
    const double scale = zoom() * atlas::reader::kPointsToLogicalPixels;
    const double across = std::clamp((tool == EraserTool ? eraserSize_ : inkWidth_) * scale, 4.0, 240.0);
    const double dpr = devicePixelRatio();
    const int side = static_cast<int>(std::ceil(across)) + 4;
    QPixmap picture{QSize{side, side} * dpr};
    picture.setDevicePixelRatio(dpr);
    picture.fill(Qt::transparent);
    QPainter painter{&picture};
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF circle{(side - across) / 2, (side - across) / 2, across, across};
    if (tool == EraserTool) {
        painter.setBrush(QColor{255, 255, 255, 90});
    } else {
        QColor fill = inkColor_;
        fill.setAlphaF(tool == MarkerTool ? 0.5f : 1.0f);
        painter.setBrush(fill);
    }
    painter.setPen(QPen{QColor{255, 255, 255, 200}, 2.5}); // seen on dark and on light pages
    painter.drawEllipse(circle);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen{QColor{40, 40, 40}, 1});
    painter.drawEllipse(circle);
    painter.end();
    setCursor(QCursor{picture, side / 2, side / 2});
}

Annotation ReaderViewport::styled(Kind kind, std::size_t page) const {
    Annotation a;
    a.id = "live";
    a.kind = kind;
    a.page = static_cast<std::uint32_t>(page);
    if (kind == Kind::arrow) a.toEnd = LineEnd::openArrow;
    applyStyle(a, inkStyle_);
    if (activeTool() == CloudTool && a.cloud <= 0 && kind == Kind::polygon) a.cloud = 1;
    a.color = static_cast<std::uint32_t>(inkColor_.red()) << 24 | static_cast<std::uint32_t>(inkColor_.green()) << 16
              | static_cast<std::uint32_t>(inkColor_.blue()) << 8 | 0xFFu;
    a.opacity = static_cast<float>(inkOpacity_);
    a.width = static_cast<float>(inkWidth_);
    return a;
}

// --------------------------------------------------------------- pen and hand

bool ReaderViewport::eventFilter(QObject* watched, QEvent* event) {
    // Only noted here. The pen arrives as mouse events, which do the work.
    if (watched == filtered_) {
        switch (event->type()) {
        case QEvent::TabletPress:
        case QEvent::TabletMove: {
            const auto* pen = static_cast<QTabletEvent*>(event);
            const bool down = event->type() == QEvent::TabletPress || pen->buttons() != Qt::NoButton;
            pen_ = down ? pen->pressure() : -1;
            if (gesture_ == Gesture::none) {
                const bool erasing = pen->pointerType() == QPointingDevice::PointerType::Eraser;
                const bool held = penButton_ != 0 && pen->buttons().testFlag(Qt::RightButton);
                if (erasing != penErasing_ || held != penHeld_) {
                    penErasing_ = erasing;
                    penHeld_ = held;
                    updateToolCursor();
                }
            }
            sincePen_.restart();
            break;
        }
        case QEvent::TabletRelease:
            pen_ = -1;
            sincePen_.restart();
            break;
        default: break;
        }
    }
    return QQuickItem::eventFilter(watched, event);
}

void ReaderViewport::pinch(qreal factor, qreal x, qreal y, qreal dx, qreal dy) {
    if (layout_.pageCount() == 0 || (sincePen_.isValid() && sincePen_.elapsed() < restingHandMs)) return; // a hand resting beside the pen
    if (factor > 0 && factor != 1.0) zoomAround(zoom() * factor, {x, y});
    if (dx != 0) scrollSideways(-dx);
    if (dy != 0) scrollBy(-dy);
}

void ReaderViewport::setGesture(Gesture gesture) {
    if (gesture == gesture_) return;
    const bool was = drawing();
    gesture_ = gesture;
    if (was != drawing()) emit drawingChanged();
}

// True when the press belongs to an annotation or a drawing tool.
bool ReaderViewport::annotationPress(QMouseEvent* event) {
    if (spaceHeld_) {
        spaceUsed_ = true;
        setGesture(Gesture::pan);
        updateToolCursor();
        return true;
    }
    if (!annotations_ || !documentReady_) return false;
    const QPointF at = event->position();
    if (gesture_ == Gesture::corners) {
        addCorner(at, event->modifiers());
        return true;
    }
    // The eraser end counts only while the pen itself is at work.
    if (penErasing_ && (!sincePen_.isValid() || sincePen_.elapsed() > 500)) penErasing_ = false;
    const int tool = activeTool();
    const bool finger = event->pointingDevice() != nullptr && event->pointingDevice()->type() == QInputDevice::DeviceType::TouchScreen;
    if (finger && sincePen_.isValid() && sincePen_.elapsed() < restingHandMs) return true; // a resting hand
    if (finger && sincePen_.isValid() && isPlaced(tool)) { // the pen writes, fingers move the page
        setGesture(Gesture::pan);
        return true;
    }
    const auto page = pageAtContent(toContent(at));
    const bool chooses = tool == HandTool || tool == SelectAnnotationTool || tool == LassoTool;
    forgetCorners();
    if (chooses && tool != LassoTool) {
        if (const QString sign = signAt(at); !sign.isEmpty()) {
            annotations_->select({sign.toStdString()});
            emit noteRequested(sign);
            return true;
        }
    }
    if (chooses || holdsWithTool()) {
        if (const int grip = gripAt(at); grip >= 0) {
            const Annotation& a = *onlySelected();
            gesturePage_ = a.page;
            gestureHandle_ = grip;
            if (a.quads.empty()) {
                setGesture(Gesture::grip);
                return true;
            }
            remarking_ = a.id;
            remarkPending_ = false;
            gestureStart_ = markEnds(a)[grip == 0 ? 1 : 0].letter; // the other end stays
            setGesture(Gesture::remark);
            return true;
        }
        if (const int handle = handleAt(at); handle >= 0) {
            int on = 0;
            gestureFrom_ = *selectionBounds(&on);
            gesturePage_ = static_cast<std::size_t>(on);
            gestureHandle_ = handle;
            turnMiddle_ = selectionFrame().center();
            if (handle == 8) {
                turnStart_ = degreesRound(turnMiddle_, at);
                turnBefore_ = selectionTurn();
                setGesture(Gesture::turn);
                emit selectionFrameChanged();
                return true;
            }
            gestureStart_ = toFraction(gesturePage_, upright(at, turnMiddle_));
            setGesture(Gesture::resize);
            return true;
        }
    }
    if (page && !chooses && holdsWithTool() && annotations_->selectionMoves() && ownKindAt(at) == clicked_) {
        gesturePage_ = *page;
        gestureStart_ = toFraction(*page, at);
        setGesture(Gesture::move);
        return true;
    }
    if (chooses) {
        const QString hit = annotationAt(at.x(), at.y());
        const auto& selected = annotations_->selected();
        const bool within = !selected.empty() && selected.size() > 1 && selectionFrame().contains(at);
        if (page && (!hit.isEmpty() || within)) {
            const std::string id = hit.toStdString();
            const bool already = std::find(selected.begin(), selected.end(), id) != selected.end();
            if ((event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier)) && !hit.isEmpty()) {
                annotations_->toggleChosen(hit);
            } else if (!already && !within) {
                annotations_->select({id});
            }
            gesturePage_ = *page;
            gestureStart_ = toFraction(*page, at);
            // A mark on words stays on its words; dragging it moves the page.
            setGesture(annotations_->selectionMoves() ? Gesture::move : Gesture::pan);
            return true;
        }
        annotations_->clearSelection();
        if (tool == HandTool || !page) return false;
        gesturePage_ = *page;
        gestureStart_ = toFraction(*page, at);
        if (tool == LassoTool) lasso_ = {gestureStart_};
        setGesture(tool == LassoTool ? Gesture::lasso : Gesture::frame);
        return true;
    }
    if (!isPlaced(tool) || isTextMarkupTool(tool) || tool == InsertTextTool) { // text tools select text first
        const bool onIt = holdsWithTool() && ownKindAt(at) == clicked_;
        if (!onIt && !annotations_->selected().empty()) annotations_->clearSelection();
        return false;
    }
    // A click beside a selection only lets go of it. A drag draws at once, or with
    // Keep Tool Selected every second shape would be lost.
    clickLetsGo_ = !annotations_->selected().empty() && !selectionFrame().contains(at);
    annotations_->clearSelection();
    // These work at the press; the others choose when the button comes up without a drag.
    if ((tool == TypewriterTool || tool == NoteTool || byCorners(tool)) && chooseWithTool(at)) return true;
    if (clickLetsGo_ && (tool == TypewriterTool || tool == NoteTool)) return true;
    if (!page) return true;
    if (!annotations_->editable()) {
        emit annotations_->refused(annotations_->isSaving() ? QStringLiteral("saving") : annotations_->status());
        return true;
    }
    gesturePage_ = *page;
    gestureStart_ = onPage(toFraction(*page, at));
    switch (tool) {
    case PencilTool:
    case MarkerTool: {
        Annotation ink = styled(Kind::ink, *page);
        ink.strokes.emplace_back();
        straightFrom_.reset();
        strokeJoins_ = tool == PencilTool && joinStrokesMs_ > 0 && sinceStroke_.isValid() && sinceStroke_.elapsed() <= joinStrokesMs_;
        setGesture(Gesture::stroke);
        live_ = std::move(ink);
        addPoint(at, pen_);
        tidied_ = false;
        heldAt_ = at;
        if (tidyShapes_ && tool == PencilTool) holdTimer_.start();
        if (pen_ >= 0) setCursor(Qt::BlankCursor); // the pen itself shows where it is
        break;
    }
    case EraserTool:
        if (annotations_->beginErase(static_cast<int>(*page), eraserSize_ / 2, pageSize(*page), eraserPartial_)) {
            setGesture(Gesture::erase);
            passedOver_ = false;
            rubOver(at);
            const Point path[] = {gestureStart_};
            annotations_->extendErase(path);
        }
        break;
    case NoteTool:
        addNote(static_cast<int>(*page), gestureStart_.x, gestureStart_.y);
        toolDone();
        break;
    case TypewriterTool:
        emit typingRequested(static_cast<int>(*page), gestureStart_.x, gestureStart_.y, at.x(), at.y());
        break;
    case PolygonTool:
    case PolylineTool:
    case CloudTool:
        if (clickLetsGo_) break;
        setGesture(Gesture::corners);
        addCorner(at, event->modifiers());
        break;
    default:
        setGesture(Gesture::shape);
        break;
    }
    return true;
}

void ReaderViewport::addPoint(QPointF itemPos, qreal pressure, bool lifting) {
    if (!live_ || live_->strokes.empty()) return;
    const PageSize size = pageSize(gesturePage_);
    Point p = onPage(toFraction(gesturePage_, itemPos));
    Stroke& stroke = live_->strokes.back();
    if (steadyPen_ && !lifting && !stroke.points.empty()) { // part of the way: small shakes even out
        const Point last = stroke.points.back();
        p = {last.x + (p.x - last.x) * steadyShare, last.y + (p.y - last.y) * steadyShare};
    }
    // The pen leaves the page before the last move arrives: go on as it was.
    if (pressure < 0 && !stroke.pressure.empty()) pressure = stroke.pressure.back();
    else if (pressure > 0 && pressureResponse_ != 1) pressure = std::pow(pressure, pressureResponse_ == 0 ? 0.6 : 1.7);
    const bool pen = penPressureOn_ && tool_ == PencilTool && pressure >= 0;
    if (!stroke.points.empty()) {
        const Point last = stroke.points.back();
        if (std::hypot((p.x - last.x) * size.width, (p.y - last.y) * size.height) < leastStep) return;
        if (pen && pressure <= 0) return; // lifting
    }
    stroke.points.push_back(p);
    if (pen || !stroke.pressure.empty()) {
        stroke.pressure.resize(stroke.points.size() - 1, 0.5f);
        stroke.pressure.push_back(static_cast<float>(std::clamp<qreal>(pressure, 0.0, 1.0)));
    }
    // The smoothed line bends back by up to two points when one is added.
    Annotation tail = *live_;
    const std::size_t from = stroke.points.size() > 4 ? stroke.points.size() - 4 : 0;
    tail.strokes = {Stroke{{stroke.points.begin() + static_cast<std::ptrdiff_t>(from), stroke.points.end()}, {}}};
    markLive(paintedArea(tail, size)); // drawn in the next frame
}

// ---- a shape clicked together, corner by corner

Point ReaderViewport::cornerFor(QPointF itemPos, Qt::KeyboardModifiers modifiers) const {
    const Point p = toFraction(gesturePage_, itemPos);
    return onPage(modifiers.testFlag(Qt::ShiftModifier) && !corners_.empty() ? evenly(corners_.back(), p, pageSize(gesturePage_)) : p);
}

void ReaderViewport::addCorner(QPointF itemPos, Qt::KeyboardModifiers modifiers) {
    constexpr double sameSpot = 4.0; // logical pixels: the second half of a double click
    constexpr double closing = 9.0;
    const Point p = cornerFor(itemPos, modifiers);
    const QPointF at = itemPoint(gesturePage_, p);
    const auto near = [&](Point corner, double reach) { return QLineF{at, itemPoint(gesturePage_, corner)}.length() <= reach; };
    if (tool_ != PolylineTool && corners_.size() >= 3 && near(corners_.front(), closing)) {
        pressed_ = false;
        endGesture(true);
        return;
    }
    if (!corners_.empty() && near(corners_.back(), sameSpot)) return;
    corners_.push_back(p);
    updateCorners(itemPos, modifiers);
}

void ReaderViewport::updateCorners(QPointF itemPos, Qt::KeyboardModifiers modifiers) {
    if (corners_.empty()) return;
    std::vector<Point> points = corners_;
    if (const Point next = cornerFor(itemPos, modifiers); !(next == points.back())) points.push_back(next);
    const bool open = tool_ == PolylineTool || points.size() < 3;
    Annotation shape = styled(open ? Kind::polyline : Kind::polygon, gesturePage_);
    if (tool_ != PolylineTool) shape.fromEnd = shape.toEnd = LineEnd::none;
    shape.strokes = {Stroke{std::move(points), {}}};
    setLive(std::move(shape));
}

bool ReaderViewport::undoCorner() {
    if (gesture_ != Gesture::corners) return false;
    corners_.pop_back();
    if (corners_.empty()) endGesture(false);
    else updateCorners(itemPoint(gesturePage_, corners_.back()), {});
    return true;
}

bool ReaderViewport::cornersMakeShape() const { return corners_.size() >= (tool_ == PolylineTool ? 2U : 3U); }

void ReaderViewport::endCorners(bool keep) {
    if (gesture_ == Gesture::corners) endGesture(keep);
}

void ReaderViewport::forgetCorners() {
    if (dropped_.empty()) return;
    dropped_.clear();
    emit drawingChanged();
}

bool ReaderViewport::bringBackCorners() {
    if (dropped_.empty() || gesture_ != Gesture::none || !byCorners(tool_)) return false;
    corners_ = std::exchange(dropped_, {}); // gesturePage_ is still theirs: a press forgets them
    setGesture(Gesture::corners);
    updateCorners(itemPoint(gesturePage_, corners_.back()), {});
    return true;
}

void ReaderViewport::finishCorners() {
    const bool open = tool_ == PolylineTool;
    if (!cornersMakeShape()) return;
    Annotation shape = styled(open ? Kind::polyline : Kind::polygon, gesturePage_);
    shape.strokes = {Stroke{corners_, {}}};
    const std::string id = annotations_->add(std::move(shape));
    if (!id.empty()) annotations_->select({id});
    toolDone();
    if (!id.empty()) emit commentMade(QString::fromStdString(id));
}

// ---- other words for a mark

void ReaderViewport::remarkTo(QPointF itemPos) {
    const PageSize size = pageSize(gesturePage_);
    const Point p = onPage(toFraction(gesturePage_, itemPos));
    const QPointF from{gestureStart_.x * size.width, gestureStart_.y * size.height};
    const QPointF to{p.x * size.width, p.y * size.height};
    askSelection([worker = textWorker_, page = static_cast<int>(gesturePage_), from, to](quint64 id) { worker->select(id, page, from, page, to); });
}

void ReaderViewport::remarkWhenSelected() {
    if (!selectionArrived_) {
        remarkPending_ = true;
        return;
    }
    remarkPending_ = false;
    const std::string id = std::exchange(remarking_, {});
    if (!annotations_ || id.empty()) return;
    const Annotation* mark = annotations_->editor().find(id);
    std::vector<Quad> quads;
    std::optional<Rect> caret;
    for (const SelectedLines& part : selection_) {
        if (mark == nullptr || part.page != static_cast<int>(mark->page)) continue;
        const PageSize size = pageSize(mark->page);
        for (const QVariant& value : part.rects) {
            const QRectF r = value.toRectF();
            if (r.isEmpty()) continue;
            quads.push_back(quadFromRect(rectBetween(onPage({r.left() / size.width, r.top() / size.height}),
                                                     onPage({r.right() / size.width, r.bottom() / size.height}))));
        }
        if (!quads.empty()) caret = caretAfter(quads, part.text.isRightToLeft(), size);
    }
    clearSelection();
    if (!quads.empty()) annotations_->setQuads(id, std::move(quads), caret);
}

void ReaderViewport::updateShape(QPointF itemPos, Qt::KeyboardModifiers modifiers) {
    const PageSize size = pageSize(gesturePage_);
    const Point end = onPage(toFraction(gesturePage_, itemPos));
    double dx = (end.x - gestureStart_.x) * size.width;
    double dy = (end.y - gestureStart_.y) * size.height;
    const bool even = modifiers.testFlag(Qt::ShiftModifier);
    const bool fromCentre = modifiers.testFlag(Qt::ControlModifier);
    const int tool = activeTool();
    const bool isLine = tool == LineTool || tool == ArrowTool;
    if (even && isLine) {
        const Point turned = evenly(gestureStart_, end, size);
        dx = (turned.x - gestureStart_.x) * size.width;
        dy = (turned.y - gestureStart_.y) * size.height;
    } else if (even) {
        const double side = std::max(std::abs(dx), std::abs(dy));
        dx = std::copysign(side, dx);
        dy = std::copysign(side, dy);
    }
    const auto away = [&](double way) {
        return onPage({gestureStart_.x + way * dx / size.width, gestureStart_.y + way * dy / size.height});
    };
    const Point a = fromCentre ? away(-1) : gestureStart_;
    const Point b = away(1);
    Annotation shape;
    if (isLine) {
        shape = styled(tool == ArrowTool ? Kind::arrow : Kind::line, gesturePage_);
        shape.from = a;
        shape.to = b;
    } else if (tool == ArcTool) {
        shape = styled(Kind::ink, gesturePage_);
        shape.subject = arcSubject;
        shape.strokes = {arcBetween(gestureStart_, b)};
    } else if (tool == CalloutTool) { // the box opens away from what it points at
        const double wide = std::min(1.0, clickedBox.width / size.width);
        const double tall = std::min(1.0, clickedBox.height / size.height);
        shape = styled(Kind::freeText, gesturePage_);
        const double left = std::clamp(dx < 0 ? end.x - wide : end.x, 0.0, 1 - wide);
        const double top = std::clamp(end.y - tall / 2, 0.0, 1 - tall);
        shape.rect = {left, top, left + wide, top + tall};
        shape.strokes = {Stroke{{gestureStart_, pointerStart(shape.rect, gestureStart_)}, {}}};
        applyStyle(shape, inkStyle_); // now that it has a pointer, its end too
    } else if (tool == AreaHighlightTool) {
        shape = styled(Kind::highlight, gesturePage_);
        shape.quads = {quadFromRect(rectBetween(a, b))};
    } else { // a text box shows its frame until the words are typed
        shape = styled(tool == EllipseTool ? Kind::ellipse : Kind::rectangle, gesturePage_);
        shape.rect = rectBetween(a, b);
    }
    setLive(std::move(shape));
}

void ReaderViewport::annotationMove(QMouseEvent* event) {
    const QPointF at = event->position();
    const QPointF moved = at - pressPos_;
    if (std::hypot(moved.x(), moved.y()) >= QGuiApplication::styleHints()->startDragDistance() / 2.0) dragged_ = true;
    switch (gesture_) {
    case Gesture::pan:
        if (!lockSideways_) setContentX(pressScroll_.x() - moved.x());
        setContentY(pressScroll_.y() - moved.y());
        break;
    case Gesture::stroke:
        if (tidied_) break; // done; it waits for the pen to lift
        if (holdTimer_.isActive() && QLineF{heldAt_, at}.length() > heldStill) {
            heldAt_ = at;
            holdTimer_.start();
        }
        if (event->modifiers().testFlag(Qt::ShiftModifier)) { // straight from here, in steps of 15 degrees
            Annotation ink = *live_;
            Stroke& stroke = ink.strokes.back();
            if (!straightFrom_) straightFrom_ = stroke.points.size();
            stroke.points.resize(*straightFrom_);
            stroke.points.push_back(onPage(evenly(stroke.points.back(), toFraction(gesturePage_, at), pageSize(gesturePage_))));
            if (!stroke.pressure.empty()) stroke.pressure.resize(stroke.points.size(), stroke.pressure.back());
            setLive(std::move(ink));
            break;
        }
        straightFrom_.reset();
        addPoint(at, pen_);
        break;
    case Gesture::corners: updateCorners(at, event->modifiers()); break;
    case Gesture::grip:
        if (dragged_) {
            const Annotation* a = onlySelected();
            Point p = toFraction(gesturePage_, at);
            if (a != nullptr && event->modifiers().testFlag(Qt::ShiftModifier) && (a->kind == Kind::line || a->kind == Kind::arrow))
                p = evenly(gestureHandle_ == 0 ? a->to : a->from, p, pageSize(gesturePage_));
            annotations_->dragPoint(static_cast<std::size_t>(gestureHandle_), onPage(p));
        }
        break;
    case Gesture::remark:
        if (dragged_) remarkTo(at);
        break;
    case Gesture::erase: {
        const Point path[] = {toFraction(gesturePage_, at)};
        annotations_->extendErase(path);
        rubOver(at);
        break;
    }
    case Gesture::shape:
        if (dragged_) updateShape(at, event->modifiers());
        break;
    case Gesture::move:
        if (dragged_) {
            const Point p = toFraction(gesturePage_, at);
            annotations_->dragBy(p.x - gestureStart_.x, p.y - gestureStart_.y);
        }
        break;
    case Gesture::turn: {
        if (!dragged_) break;
        qreal by = degreesRound(turnMiddle_, at) - turnStart_;
        // With Shift in steps of 15 degrees; without it, straight is easy to find.
        const qreal whole = turnBefore_ + by;
        const qreal straight = std::round(whole / 90) * 90;
        if (event->modifiers().testFlag(Qt::ShiftModifier)) by = std::round(whole / 15) * 15 - turnBefore_;
        else by = (std::abs(whole - straight) < 2 ? straight : std::round(whole)) - turnBefore_;
        turnedTo_ = (static_cast<int>(std::lround(turnBefore_ + by)) % 360 + 360) % 360;
        annotations_->dragTurn(by, pageSize(gesturePage_));
        emit selectionFrameChanged();
        break;
    }
    case Gesture::resize: {
        if (!dragged_) break;
        const Point p = toFraction(gesturePage_, upright(at, turnMiddle_));
        // Handles are on the page as shown; the box is on the page as stored.
        const int turns = static_cast<int>(layout_.settings().viewRotation);
        const int handle = (gestureHandle_ + 8 - 2 * turns) % 8;
        Rect to = gestureFrom_;
        const double dx = p.x - gestureStart_.x;
        const double dy = p.y - gestureStart_.y;
        const PageSize size = pageSize(gesturePage_);
        const double leastX = 4.0 / size.width;
        const double leastY = 4.0 / size.height;
        if (handle == 0 || handle == 6 || handle == 7) to.left = std::min(to.left + dx, to.right - leastX);
        if (handle >= 2 && handle <= 4) to.right = std::max(to.right + dx, to.left + leastX);
        if (handle <= 2) to.top = std::min(to.top + dy, to.bottom - leastY);
        if (handle >= 4 && handle <= 6) to.bottom = std::max(to.bottom + dy, to.top + leastY);
        if (event->modifiers().testFlag(Qt::ShiftModifier) && handle % 2 == 0 && !gestureFrom_.empty()) {
            const double factor = std::max(to.width() / gestureFrom_.width(), to.height() / gestureFrom_.height());
            const double w = gestureFrom_.width() * factor;
            const double h = gestureFrom_.height() * factor;
            if (handle == 0 || handle == 6) to.left = to.right - w;
            else to.right = to.left + w;
            if (handle <= 2) to.top = to.bottom - h;
            else to.bottom = to.top + h;
        }
        annotations_->dragTo(gestureFrom_, to);
        break;
    }
    case Gesture::frame:
        rubberBand_ = QRectF{pressPos_, at}.normalized();
        update();
        break;
    case Gesture::lasso: {
        lasso_.push_back(toFraction(gesturePage_, at));
        Annotation line;
        line.id = "live";
        line.kind = Kind::ink;
        line.page = static_cast<std::uint32_t>(gesturePage_);
        line.color = 0x0B4FAEFFu; // the colour of every selection in the view
        line.width = static_cast<float>(1.25 / (zoom() * atlas::reader::kPointsToLogicalPixels));
        line.strokes = {Stroke{lasso_, {}}};
        setLive(std::move(line));
        break;
    }
    case Gesture::none: break;
    }
}

void ReaderViewport::tidyStroke() {
    if (gesture_ != Gesture::stroke || !live_ || straightFrom_) return;
    auto shape = tidied(*live_, pageSize(gesturePage_));
    if (!shape) return; // writing: the pen only rests
    tidied_ = true;
    setLive(std::move(shape));
}

void ReaderViewport::finishStroke() {
    if (!dragged_ && chooseWithTool(pressPos_)) return;
    if (std::exchange(tidied_, false)) {
        const std::string id = annotations_->add(*live_);
        lastDrawing_.clear(); // the next stroke is not part of it
        if (!id.empty()) sinceStroke_.invalidate();
        return;
    }
    Annotation ink = *live_;
    Stroke stroke = simplify(ink.strokes.back(), pageSize(gesturePage_), keptDetail);
    const Annotation* last = strokeJoins_ ? annotations_->editor().find(lastDrawing_) : nullptr;
    // A page of handwriting is many drawings: one that only grew would make each stroke slower.
    const auto points = [](const Annotation& a) {
        return std::accumulate(a.strokes.begin(), a.strokes.end(), std::size_t{0}, [](std::size_t n, const Stroke& s) { return n + s.points.size(); });
    };
    const bool joins = last != nullptr && last->strokes.size() < mostJoinedStrokes && points(*last) < mostJoinedPoints && last->page == ink.page && last->color == ink.color && last->width == ink.width
                       && last->opacity == ink.opacity && last->state == StorageState::localOnly;
    if (!joins || !annotations_->addStroke(lastDrawing_, stroke)) {
        ink.strokes = {std::move(stroke)};
        lastDrawing_ = annotations_->add(std::move(ink));
    }
    sinceStroke_.restart();
}

void ReaderViewport::finishShape() {
    if (!dragged_ && chooseWithTool(pressPos_)) return;
    if (activeTool() == TextboxTool) { // a click alone makes a box of an ordinary size
        if (!dragged_ && clickLetsGo_) return;
        const PageSize size = pageSize(gesturePage_);
        Rect box = dragged_ && live_ ? live_->rect : Rect{gestureStart_.x, gestureStart_.y, 0, 0};
        if (!dragged_ || box.empty()) {
            const double wide = std::min(1.0, clickedBox.width / size.width);
            const double tall = std::min(1.0, clickedBox.height / size.height);
            box.left = std::clamp(gestureStart_.x, 0.0, 1 - wide);
            box.top = std::clamp(gestureStart_.y, 0.0, 1 - tall);
            box.right = box.left + wide;
            box.bottom = box.top + tall;
        }
        emit textboxRequested(static_cast<int>(gesturePage_), {QPointF{box.left, box.top}, QPointF{box.right, box.bottom}});
        return;
    }
    if (activeTool() == CalloutTool) {
        if (!dragged_ && clickLetsGo_) return;
        if (!live_ || !dragged_) { // a click: the box goes beside it, where there is room
            const double side = gestureStart_.x > 0.6 ? -1 : 1;
            const QPointF at = itemPoint(gesturePage_, gestureStart_);
            const double scale = zoom() * atlas::reader::kPointsToLogicalPixels;
            updateShape(at + QPointF{side * 48, gestureStart_.y < 0.1 ? 48.0 : -48.0} * scale, Qt::NoModifier);
        }
        const Rect box = live_->rect;
        emit calloutRequested(static_cast<int>(gesturePage_), {QPointF{box.left, box.top}, QPointF{box.right, box.bottom}},
                              {gestureStart_.x, gestureStart_.y});
        return;
    }
    if (!live_ || !dragged_) return;
    const std::string id = annotations_->add(*live_);
    if (!id.empty()) annotations_->select({id});
    toolDone();
    if (!id.empty()) emit commentMade(QString::fromStdString(id));
}

// A frame may go over several pages; a lasso stays on its own.
void ReaderViewport::finishSelecting(bool byLasso) {
    std::vector<std::string> ids;
    const auto band = layout_.pagesInBand(contentY_, height());
    if (!band || !annotations_->showAll()) return;
    for (std::size_t page = band->first; page <= band->last; ++page) {
        if (pageFrame(static_cast<int>(page)).isEmpty() || (byLasso && page != gesturePage_)) continue;
        for (const Annotation* a : annotations_->editor().onPage(static_cast<std::uint32_t>(page))) {
            if (a->hidden || !a->replyTo.empty()) continue;
            if (byLasso ? insideLasso(*a, lasso_) : rubberBand_.contains(toItem(page, bounds(*a)))) ids.push_back(a->id);
        }
    }
    annotations_->select(std::move(ids));
}

void ReaderViewport::rubOver(QPointF at) {
    if (passedOver_) return;
    const QString id = annotationAt(at.x(), at.y());
    const Annotation* a = id.isEmpty() ? nullptr : annotations_->editor().find(id.toStdString());
    passedOver_ = a != nullptr && a->kind != Kind::ink;
}

void ReaderViewport::endGesture(bool keep) {
    if (gesture_ == Gesture::none) return;
    // Over before its result is used: that may change the tool, which ends gestures.
    const Gesture was = gesture_;
    holdTimer_.stop();
    setGesture(Gesture::none);
    if (annotations_) {
        switch (was) {
        case Gesture::stroke:
            if (keep && live_) finishStroke();
            break;
        case Gesture::erase: {
            const auto before = annotations_->editor().revision();
            annotations_->endErase(keep);
            if (keep && passedOver_ && annotations_->editor().revision() == before) emit annotations_->refused(QStringLiteral("eraserInkOnly"));
            break;
        }
        case Gesture::shape:
            if (keep) finishShape();
            break;
        case Gesture::corners:
            if (keep) finishCorners();
            else dropped_ = corners_;
            break;
        case Gesture::remark:
            if (keep && dragged_) remarkWhenSelected();
            else {
                remarking_.clear();
                if (dragged_) clearSelection();
            }
            break;
        case Gesture::move:
        case Gesture::grip:
        case Gesture::turn:
        case Gesture::resize:
            annotations_->endDrag(keep);
            if (was == Gesture::turn) emit selectionFrameChanged();
            break;
        case Gesture::frame:
        case Gesture::lasso:
            if (keep && dragged_) finishSelecting(was == Gesture::lasso);
            break;
        case Gesture::pan:
        case Gesture::none: break;
        }
    }
    setLive(std::nullopt);
    lasso_.clear();
    corners_.clear();
    if (!dropped_.empty()) emit drawingChanged();
    rubberBand_ = {};
    const bool other = penErasing_ || penHeld_;
    penErasing_ = penHeld_ = false;
    if (other || spaceHeld_ || was == Gesture::stroke) updateToolCursor();
    update();
}

void ReaderViewport::annotationRelease(QMouseEvent* event) {
    if (gesture_ == Gesture::corners) { // goes on until a double click; a drag sets its corner where it ends
        if (dragged_) addCorner(event->position(), event->modifiers());
        return;
    }
    if (gesture_ == Gesture::stroke && !straightFrom_ && !tidied_) addPoint(event->position(), pen_, true);
    endGesture(true);
}

// Foxit's rule: after one, back to the Hand, unless Keep Tool Selected is on.
void ReaderViewport::toolDone() {
    if (!keepTool_) setTool(HandTool);
}

// The pointer was taken away (a dialog, another window). A drawing stays; a
// half-done move does not.
void ReaderViewport::mouseUngrabEvent() {
    pressed_ = false;
    if (std::exchange(selectingText_, false)) emit drawingChanged();
    if (gesture_ == Gesture::corners) return; // it lives between clicks
    endGesture(!byFinger_ && (gesture_ == Gesture::stroke || gesture_ == Gesture::erase)); // a second finger means zoom, not draw
}

void ReaderViewport::nudge(QPointF pixels) {
    if (!annotations_->selectionMoves()) return;
    const Annotation* first = annotations_->editor().find(annotations_->selected().front());
    if (first == nullptr || first->page >= layout_.pageCount()) return;
    const std::size_t on = first->page; // chosen on several pages, all go the same way
    const Point a = toFraction(on, {0, 0});
    const Point b = toFraction(on, pixels);
    annotations_->dragBy(b.x - a.x, b.y - a.y);
    annotations_->endDrag(true);
}

bool ReaderViewport::needsRender(const TextureKey& key) const {
    const auto raster = rasters_.find(key);
    if (raster == rasters_.end()) return false;
    return raster->second.stale || (raster->second.base.isNull() && isPlaced(tool_));
}

// ------------------------------------------------------------- text and typing

void ReaderViewport::askSelection(std::function<void(quint64)> ask) {
    if (!textWorker_) return;
    caretMoves_.clear();
    caretByKey_ = false;
    selectionArrived_ = false;
    if (selectionBusy_) {
        nextSelection_ = std::move(ask);
        return;
    }
    selectionBusy_ = true;
    sentSelection_ = ++selectionRequest_;
    QMetaObject::invokeMethod(textWorker_, [ask = std::move(ask), id = sentSelection_] { ask(id); }, Qt::QueuedConnection);
}

// The words from where the drag began to the pointer, over as many pages as lie between.
void ReaderViewport::selectTo(QPointF itemPos) {
    if (!pressPage_ || layout_.pageCount() == 0) return;
    const QPointF content = toContent(itemPos);
    std::size_t page = *pressPage_;
    if (const auto on = pageAtContent(content)) page = *on;
    else if (const auto row = layout_.pageAt(content.y()); row) {
        // Between two pages or beside them: the page at that height, unless it is the first one's own row.
        if (layout_.rowOf(*row) != layout_.rowOf(*pressPage_)) page = *row;
    }
    askSelection([worker = textWorker_, first = static_cast<int>(*pressPage_), from = pressPoints_, last = static_cast<int>(page), to = contentToPoints(page, content),
                  unit = dragUnit_, anchor = dragFromCaret_ ? caret_.anchor : atlas::reader::TextSpot{}](quint64 id) { worker->select(id, first, from, last, to, unit, anchor); });
}

void ReaderViewport::selectUnit(std::size_t page, QPointF at, atlas::reader::TextUnit unit) {
    askSelection([worker = textWorker_, p = static_cast<int>(page), at, unit](quint64 id) {
        if (unit == atlas::reader::TextUnit::page) worker->selectPage(id, p);
        else worker->select(id, p, at, p, at, unit);
    });
}

// A markup tool marks what was dragged over, once the text is known.
void ReaderViewport::markWhenSelected() {
    if (!selectionArrived_) {
        markupPending_ = tool_;
        return;
    }
    const int tool = markupPending_ >= 0 ? markupPending_ : tool_;
    markupPending_ = -1;
    if (!annotations_) return;
    if (!annotations_->editable()) emit annotations_->refused(annotations_->isSaving() ? QStringLiteral("saving") : annotations_->status());
    else if (selection_.empty()) emit annotations_->refused(QStringLiteral("noText"));
    else if (markSelection(tool)) toolDone();
}

bool ReaderViewport::markSelection(int tool) {
    if (!annotations_ || !isTextMarkupTool(tool)) return false;
    // A mark belongs to one page, so words on three pages get three. One Undo takes them all.
    std::vector<Annotation> marks;
    for (const SelectedLines& part : selection_) {
        Annotation mark = styled(markupKind(tool), static_cast<std::size_t>(part.page));
        const PageSize size = pageSize(mark.page);
        for (const QVariant& value : part.rects) {
            const QRectF r = value.toRectF();
            mark.quads.push_back(quadFromRect(rectBetween(onPage({r.left() / size.width, r.top() / size.height}),
                                                          onPage({r.right() / size.width, r.bottom() / size.height}))));
        }
        if (mark.quads.empty()) continue;
        if (mark.kind == Kind::caret) {
            if (&part != &selection_.back()) {
                mark.kind = Kind::strikeout; // the new words come after the last page of it
            } else {
                mark.rect = caretAfter(mark.quads, part.text.isRightToLeft(), size);
            }
        } else if (wordsInNote_) mark.contents = atlas::bookmarks::clipUtf8(part.text.normalized(QString::NormalizationForm_KC).simplified().toStdString(),
                                                                          AnnotationEditor::maxContentsBytes);
        marks.push_back(std::move(mark));
    }
    std::vector<std::string> ids = annotations_->addAll(std::move(marks));
    if (ids.empty()) return false;
    clearSelection();
    const QString made = QString::fromStdString(tool == ReplaceTextTool ? ids.back() : ids.front());
    annotations_->select(std::move(ids));
    if (tool == ReplaceTextTool) emit noteRequested(made); // for the new words
    else emit commentMade(made);
    return true;
}

void ReaderViewport::insertTextAt(QPointF itemPos) {
    const auto page = pageAtContent(toContent(itemPos));
    if (!page || !annotations_) return;
    if (!annotations_->editable()) {
        emit annotations_->refused(annotations_->isSaving() ? QStringLiteral("saving") : annotations_->status());
        return;
    }
    insertAt_ = {*page, contentToPoints(*page, toContent(itemPos)), mayBeWords(itemPos)};
    if (!insertAt_->words) return insertWhenPlaced(); // a scanned page, or the margin: just there
    askSelection([worker = textWorker_, on = static_cast<int>(*page), at = insertAt_->at](quint64 id) { worker->placeCaret(id, on, at); });
}

void ReaderViewport::insertWhenPlaced() {
    const auto [page, at, words] = *std::exchange(insertAt_, std::nullopt);
    if (!annotations_ || page >= layout_.pageCount()) return;
    constexpr double usual = 10.0; // the height of a line, where there is none
    QRectF line{at.x(), at.y() - usual / 2, 0, usual};
    if (words && caret_.head.page == static_cast<int>(page) && caret_.line.height() > 0) line = caret_.line;
    const PageSize size = pageSize(page);
    Annotation mark = styled(Kind::caret, page);
    mark.rect = caretOnLine(line.x(), line.top(), line.bottom(), size.width, size.height);
    clearSelection();
    const std::string id = annotations_->add(std::move(mark));
    if (!id.empty()) {
        annotations_->select({id});
        emit noteRequested(QString::fromStdString(id));
    }
    toolDone();
}

QVariantMap ReaderViewport::pasteSpot() const {
    const QPointF at = mapFromGlobal(QCursor::pos());
    return pasteSpot(at.x(), at.y());
}

QVariantMap ReaderViewport::pasteSpot(qreal x, qreal y) const {
    QPointF at{x, y};
    if (!contains(at) || !pageAtContent(toContent(at))) at = {width() / 2, height() / 4};
    std::optional<std::size_t> page = pageAtContent(toContent(at));
    if (!page && currentPage_ > 0) page = static_cast<std::size_t>(currentPage_ - 1);
    if (!page) return {};
    const Point p = toFraction(*page, at);
    // Room for a few words before the edge.
    return {{QStringLiteral("page"), static_cast<int>(*page)}, {QStringLiteral("fx"), std::clamp(p.x, 0.02, 0.8)}, {QStringLiteral("fy"), std::clamp(p.y, 0.02, 0.95)}};
}

void ReaderViewport::addNote(int page, qreal fx, qreal fy) {
    if (!annotations_ || page < 0 || static_cast<std::size_t>(page) >= layout_.pageCount()) return;
    const PageSize size = pageSize(static_cast<std::size_t>(page));
    Annotation note = styled(Kind::note, static_cast<std::size_t>(page));
    const double left = std::clamp(fx, 0.0, std::max(0.0, 1 - noteSide / size.width));
    const double top = std::clamp(fy, 0.0, std::max(0.0, 1 - noteSide / size.height));
    note.rect = {left, top, left + noteSide / size.width, top + noteSide / size.height};
    const std::string id = annotations_->add(std::move(note));
    if (id.empty()) return;
    annotations_->select({id});
    emit noteRequested(QString::fromStdString(id));
}

void ReaderViewport::markSearchHits(const QVariantList& leftOut) {
    if (!annotations_ || !markSpots_.empty()) return;
    const QSet<int> out = [&] {
        QSet<int> places;
        for (const QVariant& place : leftOut) places.insert(place.toInt());
        return places;
    }();
    for (qsizetype i = 0; i < searchHits_.size(); ++i) {
        if (out.contains(static_cast<int>(i))) continue;
        const QVariantMap hit = searchHits_.at(i).toMap();
        markSpots_.push_back(spotOf(hit));
        if (hit.contains(QStringLiteral("nextStart"))) markSpots_.push_back(spotOf(hit, true));
    }
    if (markSpots_.empty()) return;
    markLook_ = styled(Kind::highlight, 0);
    askHits(markSpots_);
    finishMarking();
}

void ReaderViewport::finishMarking() {
    const auto placed = std::ranges::count_if(markSpots_, [this](const HitSpot& spot) { return hitPlaces_.contains(spot); });
    if (placed < std::ssize(markSpots_)) {
        searchProgress_ = static_cast<qreal>(placed) / static_cast<qreal>(markSpots_.size());
        emit searchChanged();
        return;
    }
    std::vector<Annotation> marks;
    for (const HitSpot& spot : std::exchange(markSpots_, {})) {
        if (static_cast<std::size_t>(spot.page) >= layout_.pageCount()) continue;
        Annotation mark = markLook_;
        mark.page = static_cast<std::uint32_t>(spot.page);
        const PageSize size = pageSize(mark.page);
        for (const QVariant& rect : placeOf(spot)) {
            const QRectF r = rect.toRectF();
            if (r.isEmpty()) continue;
            mark.quads.push_back(quadFromRect(rectBetween(onPage({r.left() / size.width, r.top() / size.height}),
                                                          onPage({r.right() / size.width, r.bottom() / size.height}))));
        }
        if (!mark.quads.empty()) marks.push_back(std::move(mark));
    }
    searchProgress_ = 1.0;
    emit searchChanged();
    const auto count = static_cast<int>(marks.size());
    if (annotations_ && !annotations_->addAll(std::move(marks)).empty()) emit searchHitsMarked(count);
}

// As wide as its longest line, up to the page's edge, where it wraps. `corner` is
// the top left, or the top right when the text reads from right to left.
Rect ReaderViewport::textBox(std::size_t page, Point corner, const QString& text, double fontSize, const TextLook& look) const {
    const PageSize size = pageSize(page);
    const QFontMetricsF metrics{fontOf(look)};
    const double unit = fontSize / 100.0;
    const bool rightToLeft = readsRightToLeft(look, text);
    const double room = std::max(fontSize * 2.0, (rightToLeft ? corner.x : 1 - corner.x) * size.width);
    double wide = 0;
    for (const QString& line : text.split(u'\n')) wide = std::max(wide, metrics.horizontalAdvance(line) * unit);
    wide = std::min(room, wide + textPadding);
    const double tall = metrics.boundingRect(QRectF{0, 0, wide / unit, 1e6}, Qt::TextWrapAnywhere | Qt::TextWordWrap, text).height() * unit * look.spacing
                        + textPadding;
    const double left = std::clamp(rightToLeft ? corner.x - wide / size.width : corner.x, 0.0, std::max(0.0, 1 - wide / size.width));
    const double top = std::clamp(corner.y, 0.0, std::max(0.0, 1 - tall / size.height));
    return {left, top, std::min(1.0, left + wide / size.width), std::min(1.0, top + tall / size.height)};
}

// The box keeps its width; it is only made taller, when the words need it.
Rect ReaderViewport::boxFor(std::size_t page, Rect box, const QString& text, double fontSize, double inset, const TextLook& look) const {
    const PageSize size = pageSize(page);
    const double unit = fontSize / 100.0;
    const double wide = std::max(1.0, box.width() * size.width - 2 * inset);
    const double tall = QFontMetricsF{fontOf(look)}.boundingRect(QRectF{0, 0, wide / unit, 1e6}, Qt::TextWrapAnywhere | Qt::TextWordWrap, text).height() * unit * look.spacing
                        + 2 * inset;
    box.bottom = std::max(box.bottom, box.top + tall / size.height);
    if (box.bottom > 1) box = {box.left, std::max(0.0, box.top - (box.bottom - 1)), box.right, 1};
    return box;
}

QString ReaderViewport::addTextbox(int page, const QRectF& box, const QString& text, qreal fontSize) {
    if (!annotations_ || page < 0 || static_cast<std::size_t>(page) >= layout_.pageCount() || text.trimmed().isEmpty() || box.isEmpty()) return {};
    if (annotations_->afterSave([self = QPointer<ReaderViewport>{this}, page, box, text, fontSize] {
            if (self) self->addTextbox(page, box, text, fontSize);
        })) return {};
    Annotation typed = styled(Kind::freeText, static_cast<std::size_t>(page));
    typed.fontSize = static_cast<float>(std::clamp<qreal>(fontSize, 1.0, 400.0));
    typed.contents = text.toStdString();
    typed.rect = boxFor(typed.page, rectBetween(onPage({box.left(), box.top()}), onPage({box.right(), box.bottom()})), text, typed.fontSize,
                        textInset(typed), typed.text);
    const std::string id = annotations_->add(std::move(typed));
    if (id.empty()) return {};
    annotations_->select({id});
    toolDone();
    return QString::fromStdString(id);
}

QString ReaderViewport::addCallout(int page, const QRectF& box, const QPointF& tip, const QString& text, qreal fontSize) {
    if (!annotations_ || page < 0 || static_cast<std::size_t>(page) >= layout_.pageCount() || text.trimmed().isEmpty() || box.isEmpty()) return {};
    if (annotations_->afterSave([self = QPointer<ReaderViewport>{this}, page, box, tip, text, fontSize] {
            if (self) self->addCallout(page, box, tip, text, fontSize);
        })) return {};
    Annotation typed = styled(Kind::freeText, static_cast<std::size_t>(page));
    typed.fontSize = static_cast<float>(std::clamp<qreal>(fontSize, 1.0, 400.0));
    typed.contents = text.toStdString();
    typed.strokes = {Stroke{{onPage({tip.x(), tip.y()})}, {}}};
    applyStyle(typed, inkStyle_);
    typed.width = static_cast<float>(inkWidth_);
    moveBox(typed, boxFor(typed.page, rectBetween(onPage({box.left(), box.top()}), onPage({box.right(), box.bottom()})), text, typed.fontSize,
                          textInset(typed), typed.text));
    const std::string id = annotations_->add(std::move(typed));
    if (id.empty()) return {};
    annotations_->select({id});
    toolDone();
    return QString::fromStdString(id);
}

QString ReaderViewport::addText(int page, qreal fx, qreal fy, const QString& text, qreal fontSize) {
    if (!annotations_ || page < 0 || static_cast<std::size_t>(page) >= layout_.pageCount() || text.trimmed().isEmpty()) return {};
    if (annotations_->afterSave([self = QPointer<ReaderViewport>{this}, page, fx, fy, text, fontSize] {
            if (self) self->addText(page, fx, fy, text, fontSize);
        })) return {};
    Annotation typed = styled(Kind::freeText, static_cast<std::size_t>(page));
    typed.width = 0;
    typed.fontSize = static_cast<float>(std::clamp<qreal>(fontSize, 1.0, 400.0));
    typed.contents = text.toStdString();
    typed.rect = textBox(static_cast<std::size_t>(page), {fx, fy}, text, typed.fontSize, typed.text);
    const std::string id = annotations_->add(std::move(typed));
    if (id.empty()) return {};
    annotations_->select({id});
    toolDone();
    return QString::fromStdString(id);
}

TextEdit ReaderViewport::fitted(const Annotation& typed, const QString& text, double fontSize, const TextLook& look) const {
    TextEdit edit{typed.id, text.toStdString(), {}, static_cast<float>(fontSize), look};
    if (isTextBox(typed)) edit.box = boxFor(typed.page, typed.rect, text, fontSize, textInset(typed), look);
    else edit.box = textBox(typed.page, {readsRightToLeft(look, text) ? typed.rect.right : typed.rect.left, typed.rect.top}, text, fontSize, look);
    return edit;
}

bool ReaderViewport::styleText(const QVariantMap& changes) {
    if (!annotations_) return false;
    std::vector<TextEdit> edits;
    for (const std::string& id : annotations_->selected()) {
        const Annotation* a = annotations_->editor().find(id);
        if (a == nullptr || a->kind != Kind::freeText || a->page >= layout_.pageCount()) continue;
        const double size = std::clamp(changes.value(QStringLiteral("fontSize"), a->fontSize).toDouble(), 1.0, 400.0);
        edits.push_back(fitted(*a, QString::fromStdString(a->contents), size, textLookFrom(a->text, changes)));
    }
    return !edits.empty() && annotations_->setText(std::move(edits));
}

bool ReaderViewport::pasteAt(qreal x, qreal y) {
    const auto page = pageAtContent(toContent({x, y}));
    return page && annotations_ && annotations_->pasteAt(static_cast<int>(*page), toFraction(*page, {x, y}));
}

bool ReaderViewport::retype(const QString& id, const QString& text, const QVariantMap& look) {
    if (!annotations_ || text.trimmed().isEmpty()) return false;
    const Annotation* a = annotations_->editor().find(id.toStdString());
    if (a == nullptr || a->kind != Kind::freeText || a->page >= layout_.pageCount()) return false;
    return annotations_->setText({fitted(*a, text, a->fontSize, textLookFrom(a->text, look))});
}

void ReaderViewport::layTyped(QQuickTextDocument* typed, const QVariantMap& style) const {
    if (typed == nullptr || typed->textDocument() == nullptr) return;
    const TextLook look = textLookFrom({}, style);
    QTextOption option = typed->textDocument()->defaultTextOption();
    option.setTextDirection(look.flow == TextFlow::rightToLeft ? Qt::RightToLeft : look.flow == TextFlow::leftToRight ? Qt::LeftToRight : Qt::LayoutDirectionAuto);
    typed->textDocument()->setDefaultTextOption(option);
    QTextBlockFormat lines;
    lines.setLineHeight(look.spacing * 100, QTextBlockFormat::ProportionalHeight);
    QTextCursor all{typed->textDocument()};
    all.select(QTextCursor::Document);
    all.mergeBlockFormat(lines);
}

QRectF ReaderViewport::placeOf(int page, const QRectF& box) const {
    if (page < 0 || static_cast<std::size_t>(page) >= layout_.pageCount()) return {};
    return toItem(static_cast<std::size_t>(page), Rect{box.left(), box.top(), box.right(), box.bottom()});
}

void ReaderViewport::requestMarkedText(const QStringList& ids) {
    if (!annotations_ || !textWorker_) return;
    QList<DocumentTextWorker::TextMark> marks;
    for (const QString& id : ids) {
        const Annotation* a = annotations_->editor().find(id.toStdString());
        if (a == nullptr || a->quads.empty() || a->page >= layout_.pageCount()) continue;
        const PageSize size = pageSize(a->page);
        DocumentTextWorker::TextMark mark{id, static_cast<int>(a->page), {}};
        for (const Quad& quad : a->quads) {
            const Rect r = unite(rectBetween(quad.topLeft, quad.bottomRight), rectBetween(quad.topRight, quad.bottomLeft));
            mark.lines << QRectF{QPointF{r.left * size.width, r.top * size.height}, QPointF{r.right * size.width, r.bottom * size.height}};
        }
        marks << mark;
    }
    // Answered even when there is nothing to read, so the caller can go on.
    QMetaObject::invokeMethod(textWorker_, [worker = textWorker_, marks] { worker->readMarks(marks); }, Qt::QueuedConnection);
}

} // namespace atlas::app
