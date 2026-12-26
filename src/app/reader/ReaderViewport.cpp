#include "app/reader/ReaderViewport.h"

#include "app/reader/DocumentTextWorker.h"
#include "app/reader/PdfRenderWorker.h"
#include "app/reader/ReaderController.h"

#include <QClipboard>
#include <QAccessibilityHints>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QQuickWindow>
#include <QRunnable>
#include <QSGNode>
#include <QSGTransformNode>
#include <QSGSimpleRectNode>
#include <QSGSimpleTextureNode>
#include <QSGTexture>
#include <QStyleHints>
#include <QTimer>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace atlas::app {

namespace {

using atlas::reader::PageGeometry;
using atlas::reader::PageRotation;
using atlas::reader::RenderPriority;
using atlas::reader::TextureKey;

constexpr std::size_t kTextureBudgetBytes = 256ULL * 1024ULL * 1024ULL;
constexpr qreal kLineStep = 56.0;
constexpr qreal kWheelZoomStep = 1.1;

class TextureCleanupJob final : public QRunnable {
public:
    explicit TextureCleanupJob(std::vector<QSGTexture*> textures)
        : textures_{std::move(textures)} {}
    void run() override {
        for (QSGTexture* texture : textures_) delete texture;
    }

private:
    std::vector<QSGTexture*> textures_;
};

} // namespace

ReaderViewport::ReaderViewport(QQuickItem* parent)
    : QQuickItem{parent}, cache_{kTextureBudgetBytes} {
    setFlag(ItemHasContents, true);
    setFlag(ItemIsFocusScope, true);
    setActiveFocusOnTab(true);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton | Qt::MiddleButton | Qt::BackButton | Qt::ForwardButton);
    setAcceptHoverEvents(true);
    setCursor(Qt::OpenHandCursor);
    connect(this, &QQuickItem::activeFocusChanged, this, [this] {
        if (linkFocus_) update();
        if (spaceHeld_ && !hasActiveFocus()) letGoOfSpace();
        restartCaretBlink();
    });
    connect(&caretTimer_, &QTimer::timeout, this, [this] {
        caretOn_ = !caretOn_;
        update();
    });
    setClip(true);
    zoomPause_.setSingleShot(true);
    connect(&zoomPause_, &QTimer::timeout, this, &ReaderViewport::scheduleRender);
    glideTimer_.setInterval(16);
    connect(&glideTimer_, &QTimer::timeout, this, &ReaderViewport::glide);
    edgeTimer_.setInterval(16);
    connect(&edgeTimer_, &QTimer::timeout, this, [this] {
        const qreal past = dragPos_.y() < 0 ? dragPos_.y() : std::max(0.0, dragPos_.y() - height());
        if (!selectingText_ || past == 0) {
            edgeTimer_.stop();
            return;
        }
        scrollBy(std::clamp(past / 4, -40.0, 40.0)); // further out, faster
        selectTo(dragPos_);
    });
    connect(&autoScrollTimer_, &QTimer::timeout, this, &ReaderViewport::autoScroll);
    // Screen readers get the current page's text once the reader settles on a page.
    holdTimer_.setSingleShot(true);
    holdTimer_.setInterval(600);
    connect(&holdTimer_, &QTimer::timeout, this, &ReaderViewport::tidyStroke);
    // The Hand becomes a text pointer only when it rests on words, so a quick pull always moves the page.
    restTimer_.setSingleShot(true);
    restTimer_.setInterval(250);
    connect(&restTimer_, &QTimer::timeout, this, [this] { if (hovering_ && !pressed_) updateHover(pointer_, true); });
    const auto underPointerMoved = [this] { if (hovering_) restTimer_.start(); };
    connect(this, &ReaderViewport::scrollChanged, this, underPointerMoved);
    connect(this, &ReaderViewport::toolChanged, this, underPointerMoved);
    pageTextTimer_.setSingleShot(true);
    pageTextTimer_.setInterval(300);
    connect(&pageTextTimer_, &QTimer::timeout, this, &ReaderViewport::requestPageText);
    connect(this, &ReaderViewport::currentPageChanged, this, [this] { pageTextTimer_.start(); });
    // Everything placed over a selection moves with the page.
    connect(this, &ReaderViewport::scrollChanged, this, &ReaderViewport::selectionFrameChanged);
    connect(this, &ReaderViewport::layoutChanged, this, &ReaderViewport::selectionFrameChanged);
    connect(this, &ReaderViewport::selectionChanged, this, &ReaderViewport::selectionFrameChanged);
}

std::vector<QSGTexture*> ReaderViewport::takeTextures() {
    std::vector<QSGTexture*> taken;
    for (auto& [key, texture] : textures_) taken.push_back(texture);
    for (auto& [key, tiles] : tileTextures_) {
        for (auto& [tile, texture] : tiles) taken.push_back(texture);
    }
    for (auto& [page, texture] : partTextures_) taken.push_back(texture);
    textures_.clear();
    tileTextures_.clear();
    partTextures_.clear();
    return taken;
}

ReaderViewport::~ReaderViewport() {
    stopTextWorker();
    stopWorker();
    if (std::vector<QSGTexture*> textures = takeTextures(); !textures.empty()) {
        if (QQuickWindow* w = window()) {
            w->scheduleRenderJob(new TextureCleanupJob(std::move(textures)),
                                 QQuickWindow::BeforeSynchronizingStage);
        }
    }
}

// ----------------------------------------------------------------- properties

void ReaderViewport::setController(ReaderController* controller) {
    if (controller_ == controller) return;
    if (controller_) disconnect(controller_, nullptr, this, nullptr);
    controller_ = controller;
    if (controller_) {
        const auto refresh = [this] { openDocument(); };
        connect(controller_, &QAbstractItemModel::dataChanged, this, refresh);
        connect(controller_, &QAbstractItemModel::modelReset, this, refresh);
    }
    emit controllerChanged();
    openDocument();
}

void ReaderViewport::setSessionId(qulonglong sessionId) {
    if (sessionId_ == sessionId) return;
    sessionId_ = sessionId;
    documentRevision_ = 0;
    emit sessionIdChanged();
    openDocument();
}

void ReaderViewport::setActive(bool active) {
    if (active_ == active) return;
    active_ = active;
    emit activeChanged();
    if (active_) {
        openDocument();
        scheduleRender();
    } else {
        stopAutoScroll();
        // Hidden tabs keep their layout and position but give back texture memory.
        dropAllTextures();
    }
}

qreal ReaderViewport::contentWidth() const { return layout_.contentSize().width; }
// In single-page modes the last page can end above the bottom of the view, so
// the scrollable height is what the last page's position needs.
qreal ReaderViewport::contentHeight() const {
    return singlePageMode() ? std::max<qreal>(layout_.contentSize().height, maxContentY() + height())
                            : layout_.contentSize().height;
}

qreal ReaderViewport::maxContentY() const {
    if (singlePageMode() && !layout_.rows().empty()) return rowScrollRange(layout_.rows().size() - 1).second;
    return std::max<qreal>(0.0, layout_.contentSize().height - height());
}

void ReaderViewport::setContentX(qreal value) {
    const qreal maxX = std::max<qreal>(0.0, contentWidth() - width());
    value = std::clamp<qreal>(std::isfinite(value) ? value : 0.0, 0.0, maxX);
    if (qFuzzyCompare(1.0 + contentX_, 1.0 + value)) return;
    contentX_ = value;
    emit scrollChanged();
    scheduleRender(); // of a very large page only a part is sharp
    update();
}

void ReaderViewport::setContentY(qreal value) {
    askedPage_.reset();
    placeContentY(value);
}

void ReaderViewport::placeContentY(qreal value) {
    value = std::clamp<qreal>(std::isfinite(value) ? value : 0.0, 0.0, maxContentY());
    if (singlePageMode() && !layout_.rows().empty()) {
        // One page (or spread) at a time: a jump selects the row, scrolling stays inside it.
        const auto page = layout_.pageAt(value + layout_.settings().pageGap).value_or(0);
        showRow(layout_.rowOf(page), value);
        return;
    }
    applyContentY(value);
}

void ReaderViewport::showRow(std::size_t row, qreal value) {
    const bool turned = row != singleRow_;
    singleRow_ = row;
    const auto [low, high] = rowScrollRange(row);
    value = std::clamp(value, low, high);
    if (turned && qFuzzyCompare(1.0 + contentY_, 1.0 + value)) contentY_ = -1.0; // still another page
    applyContentY(value);
}

void ReaderViewport::scrollToPage(std::size_t page, qreal value) {
    askedPage_ = page; // the current one now, also while an earlier one is still partly in view
    if (singlePageMode()) showRow(layout_.rowOf(page), value);
    else placeContentY(value);
    updateCurrentPage(); // it can have been in view already
}

void ReaderViewport::applyContentY(qreal value) {
    if (qFuzzyCompare(1.0 + contentY_, 1.0 + value)) return;
    contentY_ = value;
    emit scrollChanged();
    updateCurrentPage();
    scheduleRender();
    requestVisibleLinks();
    update();
}

void ReaderViewport::setZoom(qreal zoom) {
    if (fitMode_ != FitMode::None) {
        fitMode_ = FitMode::None;
        emit fitModeChanged();
    }
    zoomAround(zoom, QPointF{width() / 2.0, height() / 3.0});
}

void ReaderViewport::zoomAround(double zoom, QPointF anchor) {
    auto settings = layout_.settings();
    const double clamped = atlas::reader::clampZoom(zoom);
    if (std::abs(settings.zoom - clamped) < 1e-9) return;

    // Keep the document point under `anchor` stable across the zoom change.
    std::optional<std::size_t> page;
    double fraction = 0.0;
    if (layout_.pageCount() > 0) {
        page = singlePageMode() ? layout_.rows()[std::min(singleRow_, layout_.rows().size() - 1)].first
                                : layout_.pageAt(contentY_ + anchor.y());
        const auto before = layout_.pageRect(*page);
        fraction = before.height > 0 ? (contentY_ + anchor.y() - before.y) / before.height : 0.0;
        fraction = std::clamp(fraction, -1.0, 2.0); // margins/gaps scale with their page
    }
    const double widthBefore = std::max<qreal>(1.0, contentWidth());
    const double xFraction = (contentX_ + anchor.x() - horizontalInset()) / widthBefore;

    constexpr int pause = 80; // ms
    const bool goesOn = lastZoom_.isValid() && lastZoom_.elapsed() < 2 * pause;
    lastZoom_.start();
    if (goesOn && !zoomPause_.isActive()) zoomPause_.start(pause);

    settings.zoom = clamped;
    layout_.setSettings(settings);
    if (page) {
        const auto after = layout_.pageRect(*page);
        contentY_ = after.y + fraction * after.height - anchor.y();
    }
    contentX_ = xFraction * contentWidth() - anchor.x() + horizontalInset();
    relayout();
    emit zoomChanged();
}

void ReaderViewport::setFitMode(FitMode mode) {
    if (fitMode_ == mode) return;
    const int page = currentPage_;
    fitMode_ = mode;
    emit fitModeChanged();
    applyFit();
    if ((mode == FitMode::Page || mode == FitMode::Height) && page > 0) showPage(page); // from the top of the current page
}

void ReaderViewport::setPageColor(const QColor& color) {
    if (pageColor_ == color) return;
    pageColor_ = color;
    emit pageColorChanged();
    update();
}

void ReaderViewport::setPageShadowColor(const QColor& color) {
    if (pageShadowColor_ == color) return;
    pageShadowColor_ = color;
    emit pageColorChanged();
    update();
}

// ------------------------------------------------------------------- commands

void ReaderViewport::goToPage(int oneBasedPage) {
    if (layout_.pageCount() == 0) return;
    const auto index = static_cast<std::size_t>(
        std::clamp(oneBasedPage, 1, static_cast<int>(layout_.pageCount())) - 1);
    recordJump();
    jumpToIndex(index);
}

void ReaderViewport::showPage(int oneBasedPage, qreal down, qreal across) {
    if (layout_.pageCount() == 0) return;
    const auto index = static_cast<std::size_t>(std::clamp(oneBasedPage, 1, static_cast<int>(layout_.pageCount())) - 1);
    jumpToIndex(index);
    const auto rect = layout_.pageRect(index);
    if (down > 0.0 && down <= 1.0) scrollToPage(index, rect.y + down * rect.height);
    if (across > 0.0 && across <= 1.0) setContentX(across * contentWidth());
}

QVariantMap ReaderViewport::placeInPage() const {
    if (currentPage_ < 1) return {{QStringLiteral("down"), 0.0}, {QStringLiteral("across"), 0.0}};
    const auto rect = layout_.pageRect(static_cast<std::size_t>(currentPage_ - 1));
    return {{QStringLiteral("down"), std::clamp((contentY_ - rect.y) / std::max(1.0, rect.height), 0.0, 1.0)},
            {QStringLiteral("across"), std::clamp(contentX_ / std::max<qreal>(1.0, contentWidth()), 0.0, 1.0)}};
}

QRectF ReaderViewport::partInView(int oneBasedPage) const {
    if (oneBasedPage < 1 || static_cast<std::size_t>(oneBasedPage) > layout_.pageCount()) return {};
    const auto index = static_cast<std::size_t>(oneBasedPage - 1);
    if (singlePageMode() && layout_.rowOf(index) != singleRow_) return {};
    const auto r = layout_.pageRect(index);
    const QRectF seen = QRectF{toContent({0.0, 0.0}), QSizeF{width(), height()}}.intersected(QRectF{r.x, r.y, r.width, r.height});
    if (seen.isEmpty()) return {};
    return {(seen.x() - r.x) / r.width, (seen.y() - r.y) / r.height, seen.width() / r.width, seen.height() / r.height};
}

void ReaderViewport::centreOn(int oneBasedPage, qreal across, qreal down) {
    if (oneBasedPage < 1 || static_cast<std::size_t>(oneBasedPage) > layout_.pageCount()) return;
    const auto index = static_cast<std::size_t>(oneBasedPage - 1);
    const auto r = layout_.pageRect(index);
    setContentX(r.x + across * r.width - width() / 2.0);
    scrollToPage(index, r.y + down * r.height - height() / 2.0);
}

void ReaderViewport::jumpToIndex(std::size_t index) {
    askedPage_ = index;
    fitPageFor(index);
    scrollToPage(index, layout_.scrollOffsetForPage(index));
    if (!lockSideways_) showAcross(index);
}

// Beside another page and too wide for the view together: the page that was asked for is shown.
void ReaderViewport::showAcross(std::size_t index) {
    const auto rect = layout_.pageRect(index);
    const qreal edge = layout_.settings().margin + 1.0;
    const qreal left = rect.x - contentX_;
    const qreal right = left + rect.width - width();
    if (contentWidth() <= width() || (left >= -edge && right <= edge) || (left <= edge && right >= -edge)) return;
    const bool toLeft = rect.width <= width() ? left < 0.0 : !rightToLeft();
    setContentX(toLeft ? rect.x - layout_.settings().margin : rect.x + rect.width + layout_.settings().margin - width());
}

void ReaderViewport::fitPageFor(std::size_t page) {
    if ((fitMode_ != FitMode::Page && fitMode_ != FitMode::Height) || width() <= 0.0 || height() <= 0.0) return;
    const double fit = fitMode_ == FitMode::Page ? layout_.fitPageZoom({width(), height()}, page) : layout_.fitHeightZoom(height(), page);
    zoomAround(fit, QPointF{width() / 2.0, 0.0});
}

QSizeF ReaderViewport::uprightPageSize(std::size_t page) const {
    const QSizeF size = pageSizePoints(static_cast<int>(page) + 1);
    return static_cast<int>(layout_.settings().viewRotation) % 2 == 0 ? size : size.transposed();
}

atlas::reader::ViewPosition ReaderViewport::currentPosition() const {
    if (layout_.pageCount() == 0) return {};
    const auto index = singlePageMode() ? layout_.rows()[std::min(singleRow_, layout_.rows().size() - 1)].first
                                        : layout_.pageAt(contentY_ + layout_.settings().pageGap).value_or(0);
    const auto rect = layout_.pageRect(index);
    const double fraction = rect.height > 0.0 ? std::clamp((contentY_ - rect.y) / rect.height, 0.0, 1.0) : 0.0;
    return {index, fraction, contentX_ / std::max<qreal>(1.0, contentWidth()), zoom(), static_cast<int>(fitMode_), pageDisplay(),
            static_cast<std::size_t>(std::max(currentPage_, 1) - 1)};
}

void ReaderViewport::showPosition(const atlas::reader::ViewPosition& position) {
    if (layout_.pageCount() == 0) return;
    const auto index = std::min(position.page, layout_.pageCount() - 1);
    if (position.zoom > 0.0) {
        setPageDisplay(position.display);
        const auto fit = static_cast<FitMode>(position.fit);
        if (fit == FitMode::None) setZoom(position.zoom);
        else setFitMode(fit);
    }
    askedPage_ = index;
    fitPageFor(index);
    const auto rect = layout_.pageRect(index);
    scrollToPage(index, std::max(layout_.scrollOffsetForPage(index), rect.y + position.fraction * rect.height));
    setContentX(position.across * contentWidth());
    askedPage_ = std::min(position.shown, layout_.pageCount() - 1);
    updateCurrentPage();
}

void ReaderViewport::recordJump() {
    if (layout_.pageCount() == 0) return;
    history_.recordJump(currentPosition());
    emit historyChanged();
}

void ReaderViewport::goBack() {
    if (const auto target = history_.back(currentPosition())) showPosition(*target);
    emit historyChanged();
}

void ReaderViewport::goForward() {
    if (const auto target = history_.forward(currentPosition())) showPosition(*target);
    emit historyChanged();
}

QSizeF ReaderViewport::pageSizePoints(int oneBasedPage) const {
    if (oneBasedPage < 1 || static_cast<std::size_t>(oneBasedPage) > layout_.pageCount()) return {};
    const auto index = static_cast<std::size_t>(oneBasedPage - 1);
    const auto rect = layout_.pageRect(index);
    const double scale = layout_.settings().zoom * atlas::reader::kPointsToLogicalPixels;
    return scale > 0.0 ? QSizeF{rect.width / scale, rect.height / scale} : QSizeF{};
}

void ReaderViewport::zoomStep(int direction) { setZoom(atlas::reader::nextZoom(zoom(), direction)); }

void ReaderViewport::resetZoom() { setZoom(1.0); }

void ReaderViewport::scrollByPages(qreal screens) {
    scrollBy(screens * std::max<qreal>(kLineStep, height() * 0.9));
}

bool ReaderViewport::singlePageMode() const {
    return !atlas::reader::isContinuous(layout_.settings().display);
}

std::pair<qreal, qreal> ReaderViewport::rowScrollRange(std::size_t row) const {
    const auto& r = layout_.rows().at(row);
    const qreal gap = layout_.settings().pageGap;
    const qreal low = std::max<qreal>(0.0, r.top - gap / 2.0);
    const qreal bottom = r.top + r.height + (row + 1 == layout_.rows().size() ? layout_.settings().margin : gap / 2.0);
    return {low, std::max(low, bottom - height())};
}

bool ReaderViewport::atRowEnd(int direction) const {
    if (layout_.rows().empty()) return false;
    const auto [low, high] = rowScrollRange(singleRow_);
    return direction > 0 ? contentY_ >= high - 0.5 : contentY_ <= low + 0.5;
}

void ReaderViewport::scrollSideways(qreal delta) {
    if (!lockSideways_) setContentX(contentX_ + delta);
}

void ReaderViewport::scrollBy(qreal delta) {
    if (lockUpDown_) return;
    askedPage_.reset();
    if (!singlePageMode() || layout_.rows().empty()) {
        setContentY(contentY_ + delta);
        return;
    }
    const auto [low, high] = rowScrollRange(singleRow_);
    const qreal target = contentY_ + delta;
    if (delta > 0 && contentY_ >= high - 0.5 && singleRow_ + 1 < layout_.rows().size()) {
        fitPageFor(layout_.rows()[singleRow_ + 1].first);
        showRow(singleRow_ + 1, rowScrollRange(singleRow_ + 1).first); // turn to the next page
    } else if (delta < 0 && contentY_ <= low + 0.5 && singleRow_ > 0) {
        fitPageFor(layout_.rows()[singleRow_ - 1].first);
        showRow(singleRow_ - 1, rowScrollRange(singleRow_ - 1).second); // back to the end of the previous page
    } else {
        showRow(singleRow_, target);
    }
}

void ReaderViewport::changeLayout(const std::function<void(atlas::reader::LayoutSettings&)>& edit) {
    auto settings = layout_.settings();
    edit(settings);
    const int page = currentPage_;
    // The part of the page that was at the top stays there.
    double fraction = 0.0;
    if (page > 0) {
        const auto rect = layout_.pageRect(static_cast<std::size_t>(page - 1));
        if (rect.height > 0.0) fraction = std::clamp((contentY_ - rect.y) / rect.height, 0.0, 1.0);
    }
    layout_.setSettings(settings);
    emit pageDisplayChanged();
    if (fitMode_ != FitMode::None) applyFit();
    relayout();
    if (page > 0) {
        const auto index = static_cast<std::size_t>(page - 1);
        jumpToIndex(index);
        const auto rect = layout_.pageRect(index);
        if (fraction > 0.0) scrollToPage(index, rect.y + fraction * rect.height);
        showAcross(index);
    }
    update();
}

void ReaderViewport::setPageDisplay(int display) {
    display = std::clamp(display, 0, 3);
    if (display == pageDisplay()) return;
    changeLayout([display](auto& s) { s.display = static_cast<atlas::reader::PageDisplay>(display); });
}

void ReaderViewport::setCoverPage(bool cover) {
    if (cover == coverPage()) return;
    changeLayout([cover](auto& s) { s.coverPage = cover; });
}

void ReaderViewport::setRightToLeft(bool rightToLeft) {
    if (rightToLeft == this->rightToLeft()) return;
    changeLayout([rightToLeft](auto& s) { s.rightToLeft = rightToLeft; });
}

void ReaderViewport::nextPage() {
    if (layout_.pageCount() == 0 || currentPage_ < 1) return;
    // Move by row so facing spreads turn two pages at a time.
    const auto row = layout_.rowOf(static_cast<std::size_t>(currentPage_ - 1));
    if (row + 1 < layout_.rows().size()) jumpToIndex(layout_.rows()[row + 1].first);
}

void ReaderViewport::previousPage() {
    if (layout_.pageCount() == 0 || currentPage_ < 1) return;
    const auto row = layout_.rowOf(static_cast<std::size_t>(currentPage_ - 1));
    if (row > 0) jumpToIndex(layout_.rows()[row - 1].first);
    else jumpToIndex(0);
}

void ReaderViewport::firstPage() { goToPage(1); }

void ReaderViewport::lastPage() {
    if (layout_.pageCount() > 0) goToPage(static_cast<int>(layout_.pageCount()));
}

void ReaderViewport::actualSize() { setZoom(1.0); }

void ReaderViewport::rotateView(int quarterTurns) {
    auto settings = layout_.settings();
    const int turns = ((static_cast<int>(settings.viewRotation) + quarterTurns) % 4 + 4) % 4;
    settings.viewRotation = static_cast<atlas::reader::PageRotation>(turns);
    const int page = currentPage_;
    // The page turns around the middle of the view.
    const QPointF middle = toContent({width() / 2.0, height() / 2.0});
    const auto held = pageAtContent(middle);
    const QPointF points = held ? contentToPoints(*held, middle) : QPointF{};
    layout_.setSettings(settings);
    emit rotationChanged();
    if (fitMode_ != FitMode::None) applyFit();
    relayout();
    if (page > 0) jumpToIndex(static_cast<std::size_t>(page - 1));
    if (held && fitMode_ != FitMode::Page && fitMode_ != FitMode::Height) {
        const QPointF now = pointsToContent(*held, QRectF{points, QSizeF{0, 0}}).topLeft();
        scrollToPage(*held, now.y() - height() / 2.0);
        setContentX(now.x() - width() / 2.0);
    }
}

void ReaderViewport::setPageGap(qreal gap) {
    if (gap == pageGap()) return;
    changeLayout([gap](atlas::reader::LayoutSettings& settings) { settings.pageGap = gap; });
}

void ReaderViewport::setOwnColors(const QVariantList& colors) {
    if (colors == ownColors_ || colors.size() != 2) return;
    ownColors_ = colors;
    setOwnReadingColors(colors[0].value<QColor>().rgb(), colors[1].value<QColor>().rgb());
    emit ownColorsChanged();
    if (readingColors_ != kOwnColors) return;
    dropAllTextures(); // and what is being drawn with the old ones
    scheduleRender();
}

void ReaderViewport::setReadingColors(int colors) {
    colors = std::clamp(colors, 0, kLastReadingColors);
    if (colors == readingColors_) return;
    readingColors_ = colors;
    emit readingColorsChanged();
    queueTextureRelease(cache_.clear()); // textures for the old colours are no longer useful
    scheduleRender();
    update();
}

void ReaderViewport::reload() {
    documentRevision_ = 0;
    openDocument();
}

// ------------------------------------------------------------------ document

void ReaderViewport::ensureWorker() {
    if (worker_) return;
    cancellation_ = std::make_shared<RenderCancellation>();
    worker_ = new PdfRenderWorker{cancellation_};
    workerThread_ = std::make_unique<QThread>();
    worker_->moveToThread(workerThread_.get());
    connect(workerThread_.get(), &QThread::finished, worker_, &QObject::deleteLater);
    connect(worker_, &PdfRenderWorker::opened, this, &ReaderViewport::onOpened);
    connect(worker_, &PdfRenderWorker::rendered, this, &ReaderViewport::onRendered);
    connect(worker_, &PdfRenderWorker::renderFailed, this, &ReaderViewport::onRenderFailed);
    connect(worker_, &PdfRenderWorker::partRendered, this, [this](quint64 ticket, int page, const QImage& image) {
        const auto asked = partsAsked_.find(page);
        if (asked == partsAsked_.end() || asked->second.ticket != ticket) return;
        PagePart part = std::move(asked->second);
        partsAsked_.erase(asked);
        part.image = image;
        part.failed = image.isNull();
        parts_[page] = std::move(part);
        scheduleRender(); // the view can have moved on
        update();
    });
    connect(worker_, &PdfRenderWorker::pictureReady, this, [this](quint64 id, const QImage& picture) {
        if (id != pictureRequest_) return;
        if (picture.isNull()) {
            emit snapshotFailed();
            return;
        }
        if (auto* clipboard = QGuiApplication::clipboard()) clipboard->setImage(picture);
        emit snapshotCopied();
    });
    connect(worker_, &PdfRenderWorker::documentBytes, this,
            [this](quint64 revision, const QByteArray& bytes, const QString& password, const QString& path) {
                if (revision != documentRevision_) return;
                ensureTextWorker();
                QMetaObject::invokeMethod(textWorker_, [worker = textWorker_, bytes, password, revision, path] {
                    worker->open(bytes, password, revision, path);
                }, Qt::QueuedConnection);
            });
    workerThread_->setObjectName(QStringLiteral("AtlasPageRenderer"));
    workerThread_->start();
}

namespace {

// Threads of closed tabs that were in the middle of something.
QList<QPointer<QThread>>& lateThreads() {
    static QList<QPointer<QThread>> threads;
    return threads;
}

} // namespace

// Ends a thread without making the window wait: one that draws a heavy page ends by
// itself. Only Atlas closing waits for it.
void ReaderViewport::letGo(std::unique_ptr<QThread> thread) {
    thread->requestInterruption();
    thread->quit();
    if (thread->wait(50)) return;
    static const bool waits = [] {
        qAddPostRoutine([] { for (const auto& late : std::as_const(lateThreads())) if (late) late->wait(); });
        return true;
    }();
    Q_UNUSED(waits)
    lateThreads().removeIf([](const QPointer<QThread>& late) { return late.isNull(); });
    lateThreads().push_back(thread.get());
    connect(thread.get(), &QThread::finished, thread.get(), &QObject::deleteLater);
    (void)thread.release();
}

void ReaderViewport::stopWorker() {
    if (!worker_) return;
    disconnect(worker_, nullptr, this, nullptr);
    QMetaObject::invokeMethod(worker_, &PdfRenderWorker::close, Qt::QueuedConnection);
    letGo(std::move(workerThread_));
    worker_ = nullptr; // deleted by QThread::finished -> deleteLater
}

void ReaderViewport::openDocument() {
    if (!controller_ || sessionId_ == 0 || !active_) return;
    const auto source = controller_->renderSource(sessionId_);
    if (!source) return; // not ready (loading, password, error): the status view handles it
    if (documentRevision_ == source->revision && (documentReady_ || loading_)) return;
    if (documentReady_ && documentRevision_ != 0 && opening_ == source->opening) {
        refreshDocument(source->revision);
        QMetaObject::invokeMethod(worker_, "open", Qt::QueuedConnection,
                                  Q_ARG(QString, source->path), Q_ARG(QString, source->password),
                                  Q_ARG(quint64, source->revision));
        return;
    }

    ensureWorker();
    outline_.clear();
    pageLabels_.clear();
    openingPlace_.clear();
    hasText_ = true;
    textReady_ = false;
    links_.clear();
    dropLinkFocus();
    linksRequested_.clear();
    textAreas_.clear();
    linesAsked_.clear();
    taken_.reset();
    emit textInfoChanged();
    emit hasTextChanged();
    clearSearch();
    clearSelection();
    caret_ = {};
    history_.clear();
    emit historyChanged();
    documentRevision_ = source->revision;
    opening_ = source->opening;
    previousRevision_ = 0;
    refreshing_ = false;
    awaitComments_ = false;
    emit documentRevisionChanged();
    documentReady_ = false;
    loading_ = true;
    errorKey_.clear();
    emit loadingChanged();
    dropParts();
    cancellation_->clear();
    ticketKeys_.clear();
    scheduler_.reset();
    endGesture(false);
    ticketPaints_.clear();
    paints_.clear();
    pictures_.clear();
    lastDrawing_.clear();
    queueTextureRelease(cache_.clear());
    QMetaObject::invokeMethod(worker_, "open", Qt::QueuedConnection,
                              Q_ARG(QString, source->path), Q_ARG(QString, source->password),
                              Q_ARG(quint64, source->revision));
}

// Atlas saved the open file. Its pages, their text and the reader's place are the
// same, so everything stays; only the page images are made again.
void ReaderViewport::refreshDocument(quint64 revision) {
    endGesture(false);
    previousRevision_ = documentRevision_;
    documentRevision_ = revision;
    refreshing_ = true;
    awaitComments_ = annotations_ && annotations_->status() == QStringLiteral("saving");
    cancellation_->clear();
    ticketKeys_.clear();
    scheduler_.reset();
    ticketPaints_.clear();
    paints_.clear();
    pictures_.clear();
    emit documentRevisionChanged();
}

void ReaderViewport::onOpened(quint64 revision, int error, const QList<QSizeF>& pageSizes) {
    if (revision != documentRevision_) return;
    if (std::exchange(refreshing_, false) && error == static_cast<int>(PdfRenderWorker::OpenError::none)
        && static_cast<std::size_t>(pageSizes.size()) == layout_.pageCount()) {
        scheduleRender();
        return;
    }
    loading_ = false;
    if (error != static_cast<int>(PdfRenderWorker::OpenError::none)) {
        documentReady_ = false;
        switch (static_cast<PdfRenderWorker::OpenError>(error)) {
        case PdfRenderWorker::OpenError::missing: errorKey_ = QStringLiteral("missing"); break;
        case PdfRenderWorker::OpenError::password: errorKey_ = QStringLiteral("password"); break;
        case PdfRenderWorker::OpenError::unsupportedSecurity:
            errorKey_ = QStringLiteral("unsupportedSecurity");
            break;
        case PdfRenderWorker::OpenError::malformed: errorKey_ = QStringLiteral("malformed"); break;
        case PdfRenderWorker::OpenError::tooLarge: errorKey_ = QStringLiteral("tooLarge"); break;
        case PdfRenderWorker::OpenError::noMemory: errorKey_ = QStringLiteral("noMemory"); break;
        default: errorKey_ = QStringLiteral("failed"); break;
        }
        emit loadingChanged();
        return;
    }

    std::vector<PageGeometry> pages;
    pages.reserve(static_cast<std::size_t>(pageSizes.size()));
    for (const QSizeF& size : pageSizes) {
        // Sizes already include each page's /Rotate, so the layout treats them
        // as upright; only the user view rotation is added on top.
        pages.push_back(PageGeometry{size.width(), size.height(), PageRotation::r0});
    }
    layout_ = atlas::reader::ViewportLayout{std::move(pages), layout_.settings()};
    documentReady_ = true;
    errorKey_.clear();
    contentY_ = 0.0;
    contentX_ = 0.0;
    singleRow_ = 0;
    askedPage_.reset();
    failedPages_.clear();
    emit loadingChanged();
    emit layoutChanged();
    applyFit();
    contentY_ = 0.0; // a freshly opened document starts at its first page
    contentX_ = 0.0;
    relayout();
}

void ReaderViewport::onRendered(quint64 ticket, quint64 revision, int page, const QImage& image, const QImage& base) {
    std::shared_ptr<const atlas::annotations::PagePaint> shown;
    if (const auto it = ticketPaints_.find(ticket); it != ticketPaints_.end()) {
        shown = std::move(it->second);
        ticketPaints_.erase(it);
    }
    const auto keyIt = ticketKeys_.find(ticket);
    const bool current = revision == documentRevision_ && keyIt != ticketKeys_.end() &&
                         scheduler_.isCurrent(ticket);
    if (!current) {
        if (keyIt != ticketKeys_.end()) ticketKeys_.erase(keyIt);
        dispatch(scheduler_.finished(ticket));
        return;
    }
    const TextureKey key = keyIt->second;
    ticketKeys_.erase(keyIt);
    if (failedPages_.erase(page) > 0) emit currentPageFailedChanged();
    const auto bytes = static_cast<std::size_t>(image.sizeInBytes());
    queueTextureRelease(cache_.insert(key, bytes));
    if (!cache_.contains(key)) { // no room for it beside what is seen
        dispatch(scheduler_.finished(ticket));
        return;
    }
    uploads_[key] = image;
    // This image has everything Atlas drew when it was asked for. What changed
    // since then is painted over it.
    dropRaster(key);
    InkRaster& raster = rasters_[key];
    raster.pixels = image.size();
    raster.base = base;
    raster.paint = paintFor(page);
    if (shown) {
        raster.stale = !shown->samePage(*raster.paint);
        markDifference(key, raster, *shown, *raster.paint);
    }
    if (live_ && gesturePage_ == key.page) markTiles(key, raster, atlas::annotations::paintedArea(*live_, pageSize(key.page)), false);
    const bool again = raster.stale;
    dispatch(scheduler_.finished(ticket));
    if (again) scheduleRender();
    polish();
    update();
}

void ReaderViewport::onRenderFailed(quint64 ticket, quint64 revision, int page) {
    if (revision == documentRevision_ && scheduler_.isCurrent(ticket) && failedPages_.insert(page).second) emit currentPageFailedChanged();
    ticketKeys_.erase(ticket);
    ticketPaints_.erase(ticket);
    dispatch(scheduler_.finished(ticket));
}

// ------------------------------------------------------------------ scheduling

void ReaderViewport::scheduleRender() {
    // Each step of a zoom would be a new picture. While they follow one another, one now and then is enough.
    if (zoomPause_.isActive()) return;
    if (scheduleQueued_) return;
    scheduleQueued_ = true;
    QTimer::singleShot(0, this, [this] {
        scheduleQueued_ = false;
        runSchedule();
    });
}

void ReaderViewport::runSchedule() {
    if (!documentReady_ || !active_ || !worker_ || height() <= 0.0 || refreshing_ || awaitComments_) return;

    atlas::reader::ViewportState state;
    state.scrollTop = contentY_;
    state.viewportHeight = height();
    state.devicePixelRatio = devicePixelRatio();
    state.prefetchScreens = 1.0;
    state.documentRevision = documentRevision_;
    state.theme = static_cast<std::uint8_t>(readingColors_);
    state.textureBudget = cache_.byteBudget();
    const atlas::reader::RenderPlan plan = atlas::reader::planRenders(layout_, state);

    std::vector<TextureKey> visible;
    for (const auto& request : plan.requests) {
        if (request.priority == RenderPriority::visible) visible.push_back(request.key);
    }
    queueTextureRelease(cache_.pin(visible));

    // Page images are kept in memory only near what is shown.
    for (auto& [key, raster] : rasters_) {
        const bool near = std::any_of(plan.requests.begin(), plan.requests.end(),
                                      [&key](const auto& request) { return request.key == key; });
        if (!near) {
            raster.base = {};
            raster.settled.clear();
        }
    }
    const auto isCached = [this](const TextureKey& key) {
        return (cache_.contains(key) || uploads_.contains(key)) && !needsRender(key);
    };
    // The sharp part of what is seen comes before the pages next to it, but after a first view of the page.
    const bool shown = std::all_of(visible.begin(), visible.end(), isCached);
    if (shown) sharpen(plan);
    dispatch(scheduler_.update(plan, isCached));
    if (!shown) sharpen(plan);
    update();
}

static QSize onScreen(const atlas::reader::RectF& page, double dpr) {
    const auto pixels = atlas::reader::pixelsOnScreen(page, dpr);
    return {static_cast<int>(pixels.width), static_cast<int>(pixels.height)};
}

// A page can be too large for one picture, from about 730% on. What is seen of it, and
// some more on every side, then gets a picture of its own, drawn at the right size.
void ReaderViewport::sharpen(const atlas::reader::RenderPlan& plan) {
    const double dpr = devicePixelRatio();
    const int wanted = atlas::reader::renderScale(layout_.settings().zoom * atlas::reader::kPointsToLogicalPixels * dpr);
    std::unordered_set<int> needed;
    for (const auto& request : plan.requests) {
        if (request.priority != RenderPriority::visible || request.key.scale >= wanted) continue;
        if (layout_.settings().viewRotation != atlas::reader::PageRotation::r0) continue; // Qt draws parts only upright
        const int page = static_cast<int>(request.key.page);
        const auto r = layout_.pageRect(request.key.page);
        const QSize whole = onScreen(r, dpr);
        const QRectF view{(contentX_ - horizontalInset() - r.x) * dpr, (contentY_ - r.y) * dpr, width() * dpr, height() * dpr};
        const QRect seen = view.toAlignedRect().intersected(QRect{{0, 0}, whole});
        if (seen.isEmpty()) continue;
        needed.insert(page);
        PagePart part;
        part.whole = whole;
        part.revision = documentRevision_;
        part.colors = static_cast<int>(readingColors_);
        part.paint = paintFor(page);
        const auto serves = [&](const PagePart& other) {
            return other.whole == part.whole && other.revision == part.revision && other.colors == part.colors && other.paint == part.paint && other.area.contains(seen);
        };
        if (const auto have = parts_.find(page); have != parts_.end() && serves(have->second)) continue;
        if (const auto asked = partsAsked_.find(page); asked != partsAsked_.end()) {
            if (serves(asked->second)) continue;
            cancellation_->cancel(asked->second.ticket);
        }
        part.area = seen.adjusted(-seen.width() / 3, -seen.height() / 3, seen.width() / 3, seen.height() / 3).intersected(QRect{{0, 0}, whole});
        part.ticket = ++partTicket_;
        QMetaObject::invokeMethod(worker_, [worker = worker_, page, part] {
            worker->renderPart(part.ticket, part.revision, page, part.whole, part.area, part.colors, part.paint);
        }, Qt::QueuedConnection);
        partsAsked_[page] = std::move(part);
    }
    std::erase_if(parts_, [&](const auto& entry) { return !needed.contains(entry.first); });
    std::erase_if(partsAsked_, [&](const auto& entry) {
        if (needed.contains(entry.first)) return false;
        cancellation_->cancel(entry.second.ticket);
        return true;
    });
}

void ReaderViewport::dispatch(const atlas::reader::SchedulerActions& actions) {
    for (const auto ticket : actions.cancel) {
        cancellation_->cancel(ticket);
        ticketKeys_.erase(ticket);
        ticketPaints_.erase(ticket);
    }
    for (const auto& [ticket, request] : actions.start) {
        ticketKeys_[ticket] = request.key;
        const QSize pixels{static_cast<int>(request.pixelSize.width),
                           static_cast<int>(request.pixelSize.height)};
        const auto paint = paintFor(static_cast<int>(request.key.page));
        ticketPaints_[ticket] = paint;
        QMetaObject::invokeMethod(worker_, [worker = worker_, ticket = ticket, key = request.key, pixels, paint,
                                            turns = static_cast<int>(layout_.settings().viewRotation)] {
            worker->render(ticket, key.documentRevision, static_cast<int>(key.page), pixels, turns,
                           static_cast<int>(key.theme), paint);
        }, Qt::QueuedConnection);
    }
}

// -------------------------------------------------------------------- layout

void ReaderViewport::applyFit() {
    if (!documentReady_ || width() <= 0.0 || height() <= 0.0) return;
    auto settings = layout_.settings();
    double zoom = settings.zoom;
    if (fitMode_ == FitMode::Width) {
        zoom = layout_.fitWidthZoom(width());
    } else if (fitMode_ == FitMode::Page) {
        const auto reference = static_cast<std::size_t>(std::max(0, currentPage_ - 1));
        zoom = layout_.fitPageZoom({width(), height()}, reference);
    } else if (fitMode_ == FitMode::Height) {
        zoom = layout_.fitHeightZoom(height(), static_cast<std::size_t>(std::max(0, currentPage_ - 1)));
    } else {
        return;
    }
    zoomAround(zoom, QPointF{width() / 2.0, 0.0});
}

void ReaderViewport::relayout() {
    emit layoutChanged();
    clampScroll();
    emit scrollChanged();
    updateCurrentPage();
    queueTextureRelease(cache_.enforceBudget());
    scheduleRender();
    update();
}

void ReaderViewport::clampScroll() {
    if (singlePageMode() && !layout_.rows().empty()) {
        singleRow_ = std::min(singleRow_, layout_.rows().size() - 1);
        const auto [low, high] = rowScrollRange(singleRow_);
        contentY_ = std::clamp(contentY_, low, high);
    } else {
        contentY_ = std::clamp<qreal>(contentY_, 0.0, maxContentY());
    }
    contentX_ = std::clamp<qreal>(contentX_, 0.0, std::max<qreal>(0.0, contentWidth() - width()));
}

void ReaderViewport::updateCurrentPage() {
    int page = 0;
    if (layout_.pageCount() > 0) {
        std::size_t index = singlePageMode() ? layout_.rows()[std::min(singleRow_, layout_.rows().size() - 1)].first
                                             : layout_.pageAt(contentY_ + currentPageLine()).value_or(0);
        if (askedPage_ && *askedPage_ < layout_.pageCount()) {
            const auto row = layout_.rowOf(*askedPage_);
            const auto rect = layout_.pageRect(*askedPage_);
            const bool seen = singlePageMode() ? row == singleRow_
                                               : rect.y < contentY_ + height() && rect.y + rect.height > contentY_;
            if (seen) index = *askedPage_;
        }
        page = static_cast<int>(index) + 1;
    }
    if (page != currentPage_) {
        currentPage_ = page;
        emit currentPageChanged();
        emit currentPageFailedChanged();
    }
    std::pair<bool, bool> place{};
    if (page > 0) {
        const auto row = layout_.rowOf(static_cast<std::size_t>(page - 1));
        place = {row > 0, row + 1 < layout_.rows().size()};
    }
    if (place != rowPlace_) {
        rowPlace_ = place;
        emit rowChanged();
    }
}

// Where in the view the current page is read: a third down, and at the start and
// the end of the book moving to the edge, so that its first and last pages count too.
double ReaderViewport::currentPageLine() const {
    const double line = height() / 3.0;
    const double room = maxContentY();
    if (room <= 0.0) return 0.0;
    if (room < height()) return height() * contentY_ / room;
    const double below = room - contentY_;
    if (contentY_ < line) return contentY_;
    return below < height() - line ? height() - below : line;
}

double ReaderViewport::devicePixelRatio() const {
    if (const QQuickWindow* w = window()) return w->effectiveDevicePixelRatio();
    return 1.0;
}

double ReaderViewport::horizontalInset() const {
    return std::max<qreal>(0.0, (width() - contentWidth()) / 2.0);
}

void ReaderViewport::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) {
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() == oldGeometry.size()) return;
    if (fitMode_ != FitMode::None) {
        applyFit();
    }
    clampScroll();
    if (singlePageMode()) emit layoutChanged(); // the scrollable height depends on the view's height
    emit scrollChanged();
    updateCurrentPage();
    scheduleRender();
    update();
}

// --------------------------------------------------------------------- input

void ReaderViewport::wheelEvent(QWheelEvent* event) {
    if (!documentReady_) {
        event->ignore();
        return;
    }
    glideTimer_.stop();
    QPoint pixels = event->pixelDelta();
    QPoint degrees = event->angleDelta();
    if (event->modifiers().testFlag(Qt::ShiftModifier) && degrees.x() == 0) { // sideways, as in Foxit
        pixels = pixels.transposed();
        degrees = degrees.transposed();
    }
    if (event->modifiers().testFlag(Qt::ControlModifier)) {
        const double steps = degrees.y() / 120.0;
        if (steps != 0.0) {
            if (fitMode_ != FitMode::None) {
                fitMode_ = FitMode::None;
                emit fitModeChanged();
            }
            zoomAround(zoom() * std::pow(kWheelZoomStep, steps), event->position());
        }
        event->accept();
        return;
    }
    // One notch goes as many lines as Windows is set to, or a screen.
    const int lines = QGuiApplication::styleHints()->wheelScrollLines();
    const qreal notchStep = lines > 0 ? std::min(lines * kLineStep / 2.0, height() * 0.9) : height() * 0.9;
    const qreal dy = !pixels.isNull() ? pixels.y() : degrees.y() / 120.0 * notchStep;
    const qreal dx = !pixels.isNull() ? pixels.x() : degrees.x() / 120.0 * notchStep;
    // One stroke on a touchpad turns one page; each notch of a wheel turns its own.
    const bool notch = pixels.isNull() && std::abs(degrees.y()) >= 120;
    if (!notch && dy != 0.0) {
        if (!lastFineWheel_.isValid() || lastFineWheel_.elapsed() > 200) {
            turnPull_ = 0.0;
            turnedNow_ = false;
        }
        lastFineWheel_.start();
        if (singlePageMode() && atRowEnd(dy < 0 ? 1 : -1)) {
            turnPull_ += std::abs(dy);
            if (turnedNow_ || turnPull_ < kLineStep * 1.5) {
                event->accept();
                return;
            }
            turnedNow_ = true;
        }
        turnPull_ = 0.0;
    }
    scrollBy(-dy);
    scrollSideways(-dx);
    event->accept();
}

// Esc ends what is going on, and otherwise puts the tool away and lets go of
// everything chosen, in one press as in Foxit. False: there was nothing to end.
bool ReaderViewport::escape() {
    if (autoScrolling()) {
        stopAutoScroll();
        return true;
    }
    if (gesture_ != Gesture::none) {
        pressed_ = false;
        endGesture(false);
        return true;
    }
    bool ended = linkFocus_.has_value();
    dropLinkFocus();
    if (std::exchange(taken_, std::nullopt)) {
        ended = true;
        update();
    }
    if (annotations_ && !annotations_->selected().empty()) {
        annotations_->clearSelection();
        ended = true;
    }
    if (hasSelection()) {
        clearSelection();
        ended = true;
    }
    if (tool_ != HandTool && tool_ != SelectTool) {
        setTool(HandTool);
        ended = true;
    }
    return ended;
}

int ReaderViewport::pageNumberAt(qreal x, qreal y) const {
    const auto page = pageAtContent(toContent({x, y}));
    return page ? static_cast<int>(*page) + 1 : currentPage_;
}

// The Menu key: the menu of the chosen comment, or the page's, next to the chosen words.
void ReaderViewport::openMenuByKey() {
    if (annotations_ && annotations_->selected().size() == 1) {
        const QString id = QString::fromStdString(annotations_->selected().front());
        const QPointF at = frameOf(id).intersected(boundingRect()).center();
        emit annotationMenuRequested(id, at.x(), at.y());
        return;
    }
    QPointF at = boundingRect().center();
    setHoveredLink(linkFocus_); // the menu is about this link, not one under the pointer
    if (linkFocus_) {
        at = linkPlace(*linkFocus_).bottomLeft();
    } else if (!selection_.empty() && !selection_.back().rects.isEmpty()) {
        const int page = selection_.back().page;
        const QRectF last = selection_.back().rects.last().toRectF();
        const auto size = pageSize(static_cast<std::size_t>(page));
        const QRectF shown = placeOf(page, {last.x() / size.width, last.y() / size.height, last.width() / size.width, last.height() / size.height});
        if (boundingRect().contains(shown.bottomLeft())) at = shown.bottomLeft();
    }
    emit contextMenuRequested(at.x(), at.y());
}

void ReaderViewport::keyPressEvent(QKeyEvent* event) {
    if (!documentReady_) {
        QQuickItem::keyPressEvent(event);
        return;
    }
    glideTimer_.stop();
    const bool ctrl = event->modifiers().testFlag(Qt::ControlModifier);
    const bool shift = event->modifiers().testFlag(Qt::ShiftModifier);
    if (autoScrolling() && autoScrollKey(event)) {
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Escape) {
        if (!escape()) return QQuickItem::keyPressEvent(event);
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Menu || (event->key() == Qt::Key_F10 && shift)) {
        openMenuByKey();
        event->accept();
        return;
    }
    if (gesture_ == Gesture::corners) {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) endGesture(true);
        else if (event->key() == Qt::Key_Backspace || event->key() == Qt::Key_Delete) static_cast<void>(undoCorner());
        else return QQuickItem::keyPressEvent(event);
        event->accept();
        return;
    }
    // Tab goes through the links and comments in view, then on to the rest of the window.
    if ((event->key() == Qt::Key_Tab || event->key() == Qt::Key_Backtab) && !ctrl && focusNext(event->key() == Qt::Key_Tab ? 1 : -1)) {
        event->accept();
        return;
    }
    if (linkFocus_ && (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)) {
        followLink(QVariantMap{linkFocus_->link});
        event->accept();
        return;
    }
    // A selected annotation takes these keys first.
    if (annotations_ && !annotations_->selected().empty() && !event->modifiers().testFlag(Qt::AltModifier)) {
        const qreal step = (shift ? 10.0 : 1.0) * zoom() * atlas::reader::kPointsToLogicalPixels;
        bool used = true;
        switch (event->key()) {
        case Qt::Key_Delete:
        case Qt::Key_Backspace: annotations_->removeSelected(); break;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            used = !ctrl && annotations_->selected().size() == 1;
            if (used) emit noteRequested(QString::fromStdString(annotations_->selected().front()));
            break;
        case Qt::Key_Left:
        case Qt::Key_Right:
        case Qt::Key_Up:
        case Qt::Key_Down:
            used = annotations_->selectionMoves(); // over a mark on words the arrows move the page
            if (!used) break;
            nudge(event->key() == Qt::Key_Left    ? QPointF{-step, 0}
                  : event->key() == Qt::Key_Right ? QPointF{step, 0}
                  : event->key() == Qt::Key_Up    ? QPointF{0, -step}
                                                  : QPointF{0, step});
            break;
        case Qt::Key_C:
        case Qt::Key_Insert: used = ctrl && annotations_->copySelected(); break;
        case Qt::Key_X: used = ctrl && annotations_->cutSelected(); break;
        default: used = false; break;
        }
        if (used) {
            event->accept();
            return;
        }
    }
    if (caretKey(event)) {
        event->accept();
        return;
    }
    switch (event->key()) {
    case Qt::Key_Down: scrollBy(kLineStep); break;
    case Qt::Key_Up: scrollBy(-kLineStep); break;
    case Qt::Key_V:
        if (!ctrl || shift || !annotations_ || currentPage_ < 1 || !annotations_->paste(currentPage_ - 1)) return QQuickItem::keyPressEvent(event);
        break;
    case Qt::Key_C:
    case Qt::Key_Insert:
        if (!ctrl || (!hasSelection() && !selecting())) return QQuickItem::keyPressEvent(event);
        copySelection();
        break;
    case Qt::Key_A:
        if (!ctrl) return QQuickItem::keyPressEvent(event);
        // With comments in hand, all the comments of the page; else all its words.
        if (annotations_ && (tool_ == SelectAnnotationTool || tool_ == LassoTool || !annotations_->selected().empty())
            && annotations_->selectPage(currentPage_ - 1)) break;
        if (shift) return QQuickItem::keyPressEvent(event);
        selectAll();
        break;
    case Qt::Key_Right:
    case Qt::Key_Left: {
        if (event->modifiers().testFlag(Qt::AltModifier)) { // Foxit Previous/Next View
            if (event->key() == Qt::Key_Left) goBack();
            else goForward();
            break;
        }
        // Scroll sideways when the page is wider than the view; otherwise turn
        // the page. Right-to-left book progression arrives with N4.4 spreads.
        // Reverse View (right-to-left books): Left turns forward.
        const bool forward = (event->key() == Qt::Key_Right) != rightToLeft();
        if (contentWidth() > width() + 1.0) {
            scrollSideways(event->key() == Qt::Key_Right ? kLineStep : -kLineStep);
        } else if (forward) {
            nextPage();
        } else {
            previousPage();
        }
        break;
    }
    case Qt::Key_PageDown:
        if (ctrl) nextPage();
        else scrollByPages(1.0);
        break;
    case Qt::Key_PageUp:
        if (ctrl) previousPage();
        else scrollByPages(-1.0);
        break;
    case Qt::Key_Space:
        // With another tool on, Space held down is the Hand; pressed and let go it scrolls.
        if (tool_ == HandTool) {
            scrollByPages(shift ? -1.0 : 1.0);
        } else if (!event->isAutoRepeat() && !pressed_) {
            spaceHeld_ = true;
            spaceUsed_ = false;
            updateToolCursor();
        }
        break;
    case Qt::Key_Home:
        goToPage(1);
        break;
    case Qt::Key_End:
        recordJump();
        setContentY(contentHeight());
        break;
    case Qt::Key_Plus:
    case Qt::Key_Equal:
        if (!ctrl) return QQuickItem::keyPressEvent(event);
        if (shift) rotateView(1);
        else zoomStep(1);
        break;
    case Qt::Key_Minus:
    case Qt::Key_Underscore:
        if (!ctrl) return QQuickItem::keyPressEvent(event);
        if (shift) rotateView(-1);
        else zoomStep(-1);
        break;
    case Qt::Key_1: // Foxit-compatible: Ctrl+1 actual size
        if (!ctrl) return QQuickItem::keyPressEvent(event);
        actualSize();
        break;
    case Qt::Key_2: // Ctrl+2 fit width
        if (!ctrl) return QQuickItem::keyPressEvent(event);
        setFitMode(FitMode::Width);
        break;
    case Qt::Key_0: // Ctrl+0 fit page
        if (!ctrl) return QQuickItem::keyPressEvent(event);
        setFitMode(FitMode::Page);
        break;
    case Qt::Key_3: // Ctrl+3 fit visible
        if (!ctrl) return QQuickItem::keyPressEvent(event);
        fitVisible();
        break;
    default: QQuickItem::keyPressEvent(event); return;
    }
    event->accept();
}

void ReaderViewport::keyReleaseEvent(QKeyEvent* event) {
    if (event->key() != Qt::Key_Space || event->isAutoRepeat() || !spaceHeld_) return QQuickItem::keyReleaseEvent(event);
    letGoOfSpace();
    if (!spaceUsed_) scrollByPages(event->modifiers().testFlag(Qt::ShiftModifier) ? -1.0 : 1.0);
    event->accept();
}

void ReaderViewport::letGoOfSpace() {
    spaceHeld_ = false;
    updateToolCursor();
}

// ----------------------------------------------------------------- textures

void ReaderViewport::queueTextureRelease(const std::vector<TextureKey>& keys) {
    for (const auto& key : keys) {
        uploads_.erase(key);
        dropRaster(key);
        releases_.push_back(key);
    }
    if (!keys.empty()) update();
}

void ReaderViewport::dropAllTextures() {
    if (cancellation_) {
        for (const auto& entry : ticketKeys_) cancellation_->cancel(entry.first);
    }
    dropParts();
    ticketKeys_.clear();
    ticketPaints_.clear();
    scheduler_.reset();
    (void)cache_.clear();
    uploads_.clear();
    releases_.clear();
    rasters_.clear();
    tileUploads_.clear();
    tileReleases_.clear();
    releaseAll_ = true;
    update();
}

void ReaderViewport::dropParts() {
    if (cancellation_) for (const auto& entry : partsAsked_) cancellation_->cancel(entry.second.ticket);
    partsAsked_.clear();
    parts_.clear(); // and their textures when the page is next drawn
}

void ReaderViewport::releaseResources() {
    std::vector<QSGTexture*> textures = takeTextures();
    if (QQuickWindow* w = window(); w && !textures.empty()) {
        w->scheduleRenderJob(new TextureCleanupJob(std::move(textures)),
                             QQuickWindow::BeforeSynchronizingStage);
    }
    parts_.clear();
    (void)cache_.clear();
    uploads_.clear();
    releases_.clear();
    rasters_.clear();
    tileUploads_.clear();
    tileReleases_.clear();
}

void ReaderViewport::itemChange(ItemChange change, const ItemChangeData& value) {
    QQuickItem::itemChange(change, value);
    if (change == ItemDevicePixelRatioHasChanged) { // on another screen the pages have another size in pixels
        scheduleRender();
        update();
    }
    if (change == ItemSceneChange) {
        disconnect(invalidatedConnection_);
        if (filtered_) filtered_->removeEventFilter(this);
        filtered_ = value.window;
        if (filtered_) filtered_->installEventFilter(this);
    }
    if (change == ItemSceneChange && value.window) {
        invalidatedConnection_ = connect(value.window, &QQuickWindow::sceneGraphInvalidated, this,
                [this] {
                    // Render thread: the scene graph is gone, so are our textures.
                    for (QSGTexture* texture : takeTextures()) delete texture;
                    QMetaObject::invokeMethod(
                        this,
                        [this] {
                            (void)cache_.clear();
                            parts_.clear();
                            uploads_.clear();
                            releases_.clear();
                            rasters_.clear();
                            tileUploads_.clear();
                            tileReleases_.clear();
                            scheduleRender();
                        },
                        Qt::QueuedConnection);
                },
                Qt::DirectConnection);
    }
}

std::optional<reader::PageRange> ReaderViewport::pagesShown() const {
    // Single-page modes show only the current page or spread.
    if (singlePageMode() && singleRow_ < layout_.rows().size()) {
        const auto& row = layout_.rows()[singleRow_];
        return reader::PageRange{row.first, row.last};
    }
    return layout_.pagesInBand(contentY_, height());
}

QList<int> ReaderViewport::visiblePages() const {
    const auto shown = pagesShown();
    return shown ? QList<int>{static_cast<int>(shown->first) + 1, static_cast<int>(shown->last) + 1} : QList<int>{};
}

QSGNode* ReaderViewport::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*) {
    // A transform node root keeps every scene-graph backend (including the
    // software renderer) placing and clipping our children in item space.
    auto* root = oldNode ? static_cast<QSGTransformNode*>(oldNode) : new QSGTransformNode;
    // Children reference textures; remove them before any texture is released.
    while (QSGNode* child = root->firstChild()) {
        root->removeChildNode(child);
        delete child;
    }

    if (releaseAll_) {
        for (QSGTexture* texture : takeTextures()) delete texture;
        releaseAll_ = false;
    }
    for (const auto& key : releases_) {
        if (const auto it = textures_.find(key); it != textures_.end()) {
            delete it->second;
            textures_.erase(it);
        }
    }
    releases_.clear();
    for (const auto& key : tileReleases_) {
        if (const auto it = tileTextures_.find(key); it != tileTextures_.end()) {
            for (auto& [tile, texture] : it->second) delete texture;
            tileTextures_.erase(it);
        }
    }
    tileReleases_.clear();

    QQuickWindow* w = window();
    if (w) {
        for (auto& [key, image] : uploads_) {
            if (auto existing = textures_.find(key); existing != textures_.end()) {
                delete existing->second;
                textures_.erase(existing);
            }
            if (QSGTexture* texture = w->createTextureFromImage(image)) {
                texture->setFiltering(QSGTexture::Linear);
                textures_.emplace(key, texture);
            }
        }
        uploads_.clear(); // no duplicate CPU copy once on the GPU
        for (auto& [key, tiles] : tileUploads_) {
            auto& shown = tileTextures_[key];
            for (auto& [tile, image] : tiles) {
                QSGTexture* texture = w->createTextureFromImage(image);
                if (texture == nullptr) continue;
                texture->setFiltering(QSGTexture::Linear);
                delete std::exchange(shown[tile], texture);
            }
        }
        tileUploads_.clear();
    }

    for (auto it = partTextures_.begin(); it != partTextures_.end();) {
        const auto part = parts_.find(it->first);
        if (part != parts_.end() && part->second.image.isNull() && !part->second.failed) {
            ++it;
            continue;
        }
        delete it->second;
        it = partTextures_.erase(it);
    }
    for (auto& [page, part] : parts_) {
        if (part.image.isNull() || !w) continue;
        if (QSGTexture* texture = w->createTextureFromImage(part.image)) partTextures_[page] = texture;
        part.image = {};
    }

    if (!documentReady_ || !active_ || layout_.pageCount() == 0) return root;
    const auto band = pagesShown();
    if (!band) return root;

    const double dpr = devicePixelRatio();
    const int wanted = atlas::reader::renderScale(layout_.settings().zoom * atlas::reader::kPointsToLogicalPixels * dpr);
    // Pages lie on whole pixels of the screen, also where Windows enlarges by 125% or 150%.
    const QPointF origin = mapToScene({0.0, 0.0});
    const auto onPixel = [dpr](qreal at, qreal from) { return std::round((from + at) * dpr) / dpr - from; };
    const qreal dx = horizontalInset() - contentX_;
    const qreal dy = -contentY_;

    for (std::size_t i = band->first; i <= band->last; ++i) {
        const auto r = layout_.pageRect(i);
        const QSize whole = onScreen(r, dpr);
        const QRectF rect{onPixel(r.x + dx, origin.x()), onPixel(r.y + dy, origin.y()), whole.width() / dpr, whole.height() / dpr};

        appendPageShadow(root, rect, pageShadowColor_);
        auto* paper = new QSGSimpleRectNode(rect, pageColor_);
        root->appendChildNode(paper);

        const auto drawn = [&](quint64 revision) {
            return cache_.bestAvailable(revision, static_cast<std::uint32_t>(i), layout_.effectiveRotation(i),
                                        static_cast<std::uint8_t>(readingColors_), wanted);
        };
        auto best = drawn(documentRevision_);
        if (!best && previousRevision_ != 0) best = drawn(previousRevision_);
        if (!best) continue;
        const auto texture = textures_.find(*best);
        if (texture == textures_.end()) continue;
        cache_.touch(*best);
        auto* node = new QSGSimpleTextureNode;
        node->setOwnsTexture(false);
        node->setTexture(texture->second);
        node->setFiltering(QSGTexture::Linear);
        node->setRect(rect);
        root->appendChildNode(node);

        const auto part = parts_.find(static_cast<int>(i));
        const auto partTexture = partTextures_.find(static_cast<int>(i));
        if (part != parts_.end() && partTexture != partTextures_.end() && part->second.whole == whole &&
            part->second.colors == static_cast<int>(readingColors_) &&
            (part->second.revision == documentRevision_ || part->second.revision == previousRevision_)) {
            const QRect area = part->second.area;
            auto* sharp = new QSGSimpleTextureNode;
            sharp->setOwnsTexture(false);
            sharp->setTexture(partTexture->second);
            sharp->setFiltering(QSGTexture::Linear);
            sharp->setRect(QRectF{rect.x() + area.x() / dpr, rect.y() + area.y() / dpr, area.width() / dpr, area.height() / dpr});
            root->appendChildNode(sharp);
            const auto known = paints_.find(static_cast<int>(i));
            const bool changed = known == paints_.end() || known->second != part->second.paint || (live_ && gesturePage_ == i);
            if (!changed) continue;
        }

        // The parts painted since, over it.
        const auto tiles = tileTextures_.find(*best);
        const auto raster = rasters_.find(*best);
        if (tiles == tileTextures_.end() || raster == rasters_.end()) continue;
        const QSize pixels = raster->second.pixels;
        const qreal sx = rect.width() / pixels.width();
        const qreal sy = rect.height() / pixels.height();
        for (const auto& [tile, tileTexture] : tiles->second) {
            const QRect square = inkTileRect(tile, pixels);
            auto* over = new QSGSimpleTextureNode;
            over->setOwnsTexture(false);
            over->setTexture(tileTexture);
            over->setFiltering(QSGTexture::Linear);
            over->setRect(QRectF{rect.x() + square.x() * sx, rect.y() + square.y() * sy, square.width() * sx, square.height() * sy});
            root->appendChildNode(over);
        }
    }

    // Overlays: search hits (current hit stronger), text selection, rubber band.
    const QPointF shift{dx, dy};
    const auto addRect = [root](const QRectF& r, const QColor& color) {
        root->appendChildNode(new QSGSimpleRectNode(r, color));
    };
    std::vector<std::pair<int, int>> hitsHere; // page, hit
    for (auto page = static_cast<int>(band->first); page <= static_cast<int>(band->last); ++page) {
        if (const auto on = hitsOn_.find(page); on != hitsOn_.end()) for (const int hit : on->second) hitsHere.emplace_back(page, hit);
    }
    const bool contrast = QGuiApplication::styleHints()->accessibility()->contrastPreference() == Qt::ContrastPreference::HighContrast;
    for (const auto& [page, h] : hitsHere) {
        const bool current = h == searchIndex_;
        if (!current && !highlightAllHits_) continue;
        const QVariantMap hit = searchHits_.at(h).toMap();
        for (const QVariant& r : placeOf(spotOf(hit, spotOf(hit).page != page))) {
            const QRectF at = pointsToContent(static_cast<std::size_t>(page), r.toRectF()).translated(shift);
            addRect(at, current ? QColor{255, 140, 0, 130} : QColor{255, 214, 0, 90});
            if (!current || !contrast) continue;
            // In the contrast themes a line tells the one in turn from the others. Else it is the darker one.
            const QRectF out = at.adjusted(-2, -2, 2, 2);
            const QColor line = isDarkPaper(readingColors_) ? Qt::white : QColor{0x33, 0x1f, 0x00};
            for (const QRectF& side : {QRectF{out.x(), out.y(), out.width(), 1.5}, QRectF{out.x(), out.bottom() - 1.5, out.width(), 1.5},
                                       QRectF{out.x(), out.y(), 1.5, out.height()}, QRectF{out.right() - 1.5, out.y(), 1.5, out.height()}}) addRect(side, line);
        }
    }
    for (const SelectedLines& part : selection_) {
        if (part.page < static_cast<int>(band->first) || part.page > static_cast<int>(band->last)) continue;
        for (const QVariant& r : part.rects) {
            addRect(pointsToContent(static_cast<std::size_t>(part.page), r.toRectF()).translated(shift),
                    QColor{11, 79, 174, 80}); // Atlas Blue at 30 %
        }
    }
    if (selectedAll_) {
        for (auto page = band->first; page <= band->last; ++page) {
            const auto lines = textAreas_.find(static_cast<int>(page));
            if (lines == textAreas_.end()) continue;
            for (const QRectF& line : lines->second) addRect(pointsToContent(page, line).translated(shift), QColor{11, 79, 174, 80});
        }
    }
    // The sign of a note: a small sheet with two lines, seen on every paper.
    for (auto page = band->first; page <= band->last; ++page) {
        for (const auto& [id, place] : signs(page)) {
            const QColor line{0x33, 0x33, 0x33};
            addRect(place, line);
            addRect(place.adjusted(1, 1, -1, -1), Qt::white);
            const qreal row = place.height() / 3;
            for (const int at : {1, 2}) addRect({place.x() + 3, std::round(place.y() + at * row), place.width() - 6, 1}, line);
        }
    }
    if (const QRectF caret = caretPlace(); !caret.isEmpty() && caretOn_ && hasActiveFocus()) addRect(caret, isDarkPaper(readingColors_) ? Qt::white : Qt::black);
    const auto addFrame = [&addRect](const QRectF& b) {
        addRect(b, QColor{11, 79, 174, 40});
        const QColor edge{11, 79, 174, 220};
        addRect({b.left(), b.top(), b.width(), 1}, edge);
        addRect({b.left(), b.bottom() - 1, b.width(), 1}, edge);
        addRect({b.left(), b.top(), 1, b.height()}, edge);
        addRect({b.right() - 1, b.top(), 1, b.height()}, edge);
    };
    if (!rubberBand_.isEmpty()) addFrame(rubberBand_);
    if (taken_ && (!singlePageMode() || layout_.rowOf(taken_->first) == singleRow_)) addFrame(pointsToContent(taken_->first, taken_->second).translated(shift));
    if (linkFocus_ && hasActiveFocus() && linkFocus_->page >= static_cast<int>(band->first) && linkFocus_->page <= static_cast<int>(band->last)) {
        // White around black: seen on every paper.
        const auto ring = [&](const QRectF& r, qreal thick, const QColor& color) {
            addRect({r.left(), r.top(), r.width(), thick}, color);
            addRect({r.left(), r.bottom() - thick, r.width(), thick}, color);
            addRect({r.left(), r.top() + thick, thick, r.height() - 2 * thick}, color);
            addRect({r.right() - thick, r.top() + thick, thick, r.height() - 2 * thick}, color);
        };
        for (const QRectF& piece : linkPieces(*linkFocus_)) {
            const QRectF place = piece.adjusted(-3, -3, 3, 3);
            ring(place.adjusted(-1, -1, 1, 1), 1, Qt::white);
            ring(place, 2, Qt::black);
        }
    }
    return root;
}

// Soft at the sides and below, as if the page lay just above the desk.
void ReaderViewport::appendPageShadow(QSGNode* root, const QRectF& page, const QColor& color) {
    if (color.alpha() == 0) return;
    QColor part = color;
    part.setAlpha(std::max(1, color.alpha() / 3));
    for (const int out : {3, 2, 1}) root->appendChildNode(new QSGSimpleRectNode(page.adjusted(-out, 1 - out, out, out + 1), part));
}

} // namespace atlas::app
