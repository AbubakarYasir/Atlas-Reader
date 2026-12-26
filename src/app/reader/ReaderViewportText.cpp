// ReaderViewport, N4.5 part: text, outline, search, selection, links, tools
// (Hand, Select, SnapShot, Marquee zoom), Fit Visible, AutoScroll.
// All PDF text work runs on DocumentTextWorker's thread.

#include "app/reader/DocumentTextWorker.h"
#include "app/reader/PdfRenderWorker.h"
#include "app/reader/ReaderController.h"
#include "app/reader/ReaderViewport.h"
#include "core/bookmarks/HeadingDetector.h"

#include "core/reader/JoinLines.h"

#include <QClipboard>
#include <QCursor>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QImage>
#include <QMouseEvent>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QStyleHints>

#include <algorithm>
#include <cmath>
#include <utility>

namespace atlas::app {

namespace {

// What goes on the clipboard: shaped Arabic glyphs and joined letters of print as plain
// letters (NFKC), and a hyphen where PDFium marks a word divided at a line's end.
QString copied(const QString& text, bool joined) {
    QString plain = joined ? QString::fromStdU16String(atlas::reader::joinLines(std::u16string{reinterpret_cast<const char16_t*>(text.utf16()), static_cast<std::size_t>(text.size())}))
                           : text;
    plain.replace(QChar{0x0002}, u'-').replace(QChar{0xFFFE}, u'-');
    return plain.normalized(QString::NormalizationForm_KC);
}

} // namespace

namespace {
bool followsText(int tool) {
    return tool == ReaderViewport::SelectTool || (tool >= ReaderViewport::HighlightTool && tool <= ReaderViewport::SquigglyTool)
           || tool == ReaderViewport::ReplaceTextTool;
}
} // namespace

using atlas::reader::CaretMove;
using atlas::reader::TextUnit;

namespace {
constexpr qreal kDragThreshold = 4.0;
constexpr qreal kSteerRest = 12.0;    // so near to the middle click AutoScroll stands still
constexpr qreal kTurnPull = 80.0;     // how far past its end the Hand pulls a page to turn it
}

// ------------------------------------------------------------ text worker

void ReaderViewport::ensureTextWorker() {
    if (textWorker_) return;
    latestSearch_ = std::make_shared<std::atomic<quint64>>(0);
    textWorker_ = new DocumentTextWorker{latestSearch_};
    textThread_ = std::make_unique<QThread>();
    textWorker_->moveToThread(textThread_.get());
    connect(textThread_.get(), &QThread::finished, textWorker_, &QObject::deleteLater);
    connect(textWorker_, &DocumentTextWorker::info, this, &ReaderViewport::onTextInfo);
    connect(textWorker_, &DocumentTextWorker::textFound, this, [this](quint64 revision) {
        if (revision != documentRevision_ || hasText_) return;
        hasText_ = true;
        emit hasTextChanged();
        requestPageText();
    });
    connect(textWorker_, &DocumentTextWorker::searchBatch, this, &ReaderViewport::onSearchBatch);
    connect(textWorker_, &DocumentTextWorker::hitsPlaced, this, &ReaderViewport::onHitsPlaced);
    connect(textWorker_, &DocumentTextWorker::selected, this, &ReaderViewport::onSelected);
    connect(textWorker_, &DocumentTextWorker::pageLinesReady, this, [this](quint64 revision, int page, const QVariantList& rects) {
        if (revision != documentRevision_) return;
        std::vector<QRectF>& areas = textAreas_[page];
        areas.clear();
        for (const QVariant& rect : rects) areas.push_back(rect.toRectF());
        if (selectedAll_) update();
    });
    connect(textWorker_, &DocumentTextWorker::textCollected, this, [this](quint64 id, const QString& text) {
        if (id != collecting_) return;
        collecting_ = 0;
        if (auto* clipboard = QGuiApplication::clipboard()) clipboard->setText(copied(text, copyJoined_));
        emit bookCopied(pageCount());
    });
    connect(textWorker_, &DocumentTextWorker::markedText, this, &ReaderViewport::markedTextReady);
    connect(textWorker_, &DocumentTextWorker::pageLinks, this, &ReaderViewport::onPageLinks);
    connect(textWorker_, &DocumentTextWorker::wordCountReady, this,
            [this](quint64 id, int pages, const QVariantMap& counts) {
                if (id == wordCountRequest_) emit wordCountReady(pages, counts);
            });
    connect(textWorker_, &DocumentTextWorker::headingsProgress, this, [this](quint64 id, int done, int count) {
        if (id == headingScan_) emit headingsProgress(done, count);
    });
    connect(textWorker_, &DocumentTextWorker::headingsReady, this,
            [this](quint64 id, const QVariantList& headings, double bodySize, bool truncated) {
                if (id == headingScan_) emit headingsReady(headings, bodySize, truncated);
            });
    connect(textWorker_, &DocumentTextWorker::contentBoxReady, this,
            [this](quint64 id, int page, const QRectF& fraction) {
                if (id != contentBoxRequest_ || page < 0 || static_cast<std::size_t>(page) >= layout_.pageCount())
                    return;
                // `fraction` is of the page as stored; the view may show it turned.
                const auto index = static_cast<std::size_t>(page);
                const QSizeF size = uprightPageSize(index);
                const QRectF box{fraction.x() * size.width(), fraction.y() * size.height(),
                                 fraction.width() * size.width(), fraction.height() * size.height()};
                const bool turned = static_cast<int>(layout_.settings().viewRotation) % 2 != 0;
                const double contentWidthPoints = std::max(1.0, turned ? box.height() : box.width());
                const double available = width() - 2.0 * layout_.settings().pageGap;
                setZoom(available / (contentWidthPoints * atlas::reader::kPointsToLogicalPixels));
                if (const auto place = std::exchange(contentPlace_, std::nullopt)) revealPoint(index, *place);
                setContentX(pointsToContent(index, box).x() - layout_.settings().pageGap);
            });
    textThread_->setObjectName(QStringLiteral("AtlasDocumentText"));
    textThread_->start(QThread::LowPriority);
}

void ReaderViewport::stopTextWorker() {
    if (!textWorker_) return;
    if (latestSearch_) latestSearch_->fetch_add(1); // stop a running search
    disconnect(textWorker_, nullptr, this, nullptr);
    letGo(std::move(textThread_));
    textWorker_ = nullptr; // deleted by QThread::finished -> deleteLater
}

void ReaderViewport::onTextInfo(quint64 revision, const QVariantList& outline, const QStringList& labels,
                                bool hasText, const QVariantMap& openingPlace) {
    if (revision != documentRevision_) return;
    outline_ = outline;
    pageLabels_ = labels;
    openingPlace_ = openingPlace;
    collecting_ = 0; // the worker forgot it with the old file
    linksRequested_.clear(); // what was asked of the old file got no answer
    linesAsked_.clear();
    const bool known = std::exchange(textReady_, true); // the same book, saved by Atlas
    hasText_ = hasText || (known && hasText_);
    if (!known) emit textInfoChanged();
    emit hasTextChanged();
    requestVisibleLinks();
    requestPageText();
}

void ReaderViewport::setPrintedNumbers(bool on) {
    if (on == printedNumbers_) return;
    printedNumbers_ = on;
    emit textInfoChanged();
}

// Page-text requests use the top bit so they never collide with selection requests.
constexpr quint64 kPageTextBit = quint64{1} << 63;

void ReaderViewport::requestPageText() {
    if (!textWorker_ || !textReady_ || currentPage_ < 1) return;
    if (!hasText_) {
        if (!pageText_.isEmpty()) { pageText_.clear(); emit pageTextChanged(); }
        return;
    }
    const quint64 id = kPageTextBit | ++pageTextRequest_;
    const int page = currentPage_ - 1;
    QMetaObject::invokeMethod(textWorker_, [worker = textWorker_, id, page] { worker->selectPage(id, page); },
                              Qt::QueuedConnection);
}

// ---------------------------------------------------------------- search

void ReaderViewport::setHighlightAllHits(bool all) {
    if (all == highlightAllHits_) return;
    highlightAllHits_ = all;
    emit highlightAllHitsChanged();
    update();
}

void ReaderViewport::find(const QString& query, int flags) {
    typedFrom_ = -1;
    wantedHit_ = {-1, 0};
    beginSearch(query, flags, std::max(0, currentPage_ - 1));
}

void ReaderViewport::findTyped(const QString& query, int flags) {
    if (typedFrom_ < 0) {
        typedFrom_ = std::max(0, currentPage_ - 1);
        recordJump();
    }
    wantedHit_ = {-1, 0};
    beginSearch(query, flags, typedFrom_);
}

void ReaderViewport::findAt(const QString& query, int flags, int page, int nth) {
    typedFrom_ = -1;
    wantedHit_ = {page, nth};
    if (query.trimmed() == searchQuery_ && flags == searchFlags_ && !searching_ && showWantedHit()) return;
    beginSearch(query, flags, std::max(0, page));
}

bool ReaderViewport::showWantedHit() {
    int nth = wantedHit_.second;
    for (int i = 0; i < searchHits_.size(); ++i) {
        if (searchHits_.at(i).toMap().value(QStringLiteral("page")).toInt() != wantedHit_.first || nth-- > 0) continue;
        wantedHit_ = {-1, 0};
        searchWantsFirstHit_ = false;
        showSearchHit(i);
        return true;
    }
    return false;
}

void ReaderViewport::beginSearch(const QString& query, int flags, int fromPage) {
    searchQuery_ = query.trimmed();
    searchFlags_ = flags;
    forgetHits();
    searchIndex_ = -1;
    searchProgress_ = 0.0;
    if (!textWorker_ || searchQuery_.isEmpty() || (flags & atlas::reader::kSearchNoText) != 0) {
        if (latestSearch_) latestSearch_->fetch_add(1); // the running search is over
        searching_ = false;
        emit searchChanged();
        update();
        return;
    }
    const quint64 id = latestSearch_->fetch_add(1) + 1;
    searching_ = true;
    searchWantsFirstHit_ = true;
    emit searchChanged();
    searchFromPage_ = fromPage;
    QMetaObject::invokeMethod(textWorker_, [worker = textWorker_, id, query = searchQuery_, options = atlas::reader::searchOptions(flags), fromPage] {
        worker->search(id, query, options, fromPage);
    }, Qt::QueuedConnection);
    update();
}

void ReaderViewport::onSearchBatch(quint64 searchId, const QVariantList& hits, int pagesDone, int pageCount,
                                   bool finished) {
    if (!latestSearch_ || searchId != latestSearch_->load()) return;
    const auto page = [](const QVariant& hit) { return hit.toMap().value(QStringLiteral("page")).toInt(); };
    for (const QVariant& hit : hits) {
        hitsOn_[page(hit)].push_back(static_cast<int>(searchHits_.size()));
        if (hit.toMap().contains(QStringLiteral("nextStart"))) hitsOn_[page(hit) + 1].push_back(static_cast<int>(searchHits_.size()));
        searchHits_.push_back(hit);
    }
    requestHits();
    searchProgress_ = pageCount > 0 ? static_cast<qreal>(pagesDone) / pageCount : 1.0;
    if (finished) {
        searching_ = false;
        sortHits();
    }
    if (searchWantsFirstHit_ && wantedHit_.first >= 0 && (showWantedHit() || !finished)) {
        emit searchChanged();
        update();
        return;
    }
    if (searchWantsFirstHit_ && !searchHits_.isEmpty()) {
        searchWantsFirstHit_ = false;
        // The first match from the page being read, else from the start.
        const auto next = std::find_if(searchHits_.cbegin(), searchHits_.cend(), [this](const QVariant& hit) {
            return hit.toMap().value(QStringLiteral("page")).toInt() >= searchFromPage_;
        });
        showSearchHit(next == searchHits_.cend() ? 0 : static_cast<int>(std::distance(searchHits_.cbegin(), next)));
        return;
    }
    emit searchChanged();
    update();
}

// Results arrive starting at the current page and wrap; keep reading order for the list
// and keep the hit that is shown.
void ReaderViewport::sortHits() {
    const auto page = [](const QVariant& hit) { return hit.toMap().value(QStringLiteral("page")).toInt(); };
    // The search goes round once, so the pages before the first one are all at the end.
    const auto wrap = std::ranges::adjacent_find(searchHits_, [&page](const QVariant& a, const QVariant& b) { return page(b) < page(a); });
    if (wrap == searchHits_.end()) return;
    const auto front = static_cast<int>(std::distance(searchHits_.begin(), wrap)) + 1; // hits before the turn
    const auto total = static_cast<int>(searchHits_.size());
    std::rotate(searchHits_.begin(), wrap + 1, searchHits_.end());
    const auto moved = [&](int at) { return at < front ? at + total - front : at - front; };
    if (searchIndex_ >= 0) searchIndex_ = moved(searchIndex_);
    for (auto& [on, places] : hitsOn_) for (int& at : places) at = moved(at);
}

void ReaderViewport::stopSearch() {
    if (!searching_) return;
    latestSearch_->fetch_add(1);
    searching_ = false;
    sortHits();
    emit searchChanged();
}

void ReaderViewport::forgetHits() {
    searchHits_.clear();
    hitsOn_.clear();
    hitPlaces_.clear();
    hitsAsked_.clear();
    hitWaits_ = false;
    ++hitRound_;
    if (!markSpots_.empty() && textWorker_) // it need not go on with these
        QMetaObject::invokeMethod(textWorker_, [worker = textWorker_, round = hitRound_] { worker->placeHits(round, {}); }, Qt::QueuedConnection);
    markSpots_.clear();
}

HitSpot ReaderViewport::spotOf(const QVariantMap& hit, bool next) {
    const auto value = [&](const char16_t* key) { return hit.value(QString::fromUtf16(key)).toInt(); };
    if (next) return {value(u"page") + 1, value(u"nextStart"), value(u"nextLength")};
    return {value(u"page"), value(u"start"), value(u"length")};
}

QVariantList ReaderViewport::placeOf(const HitSpot& spot) const {
    const auto known = hitPlaces_.find(spot);
    return known != hitPlaces_.end() ? known->second : QVariantList{};
}

void ReaderViewport::askHits(const std::vector<HitSpot>& spots) {
    QList<HitSpot> asked;
    for (const HitSpot& spot : spots) if (hitsAsked_.insert(spot).second) asked << spot;
    if (asked.isEmpty() || !textWorker_) return;
    QMetaObject::invokeMethod(textWorker_, [worker = textWorker_, round = hitRound_, asked] { worker->placeHits(round, asked); }, Qt::QueuedConnection);
}

void ReaderViewport::requestHits() {
    if (searchHits_.isEmpty()) return;
    const auto band = layout_.pagesInBand(contentY_, height());
    if (!band) return;
    std::vector<HitSpot> spots;
    for (auto page = static_cast<int>(band->first); page <= static_cast<int>(band->last); ++page) {
        const auto on = hitsOn_.find(page);
        if (on == hitsOn_.end()) continue;
        for (const int at : on->second) {
            const QVariantMap hit = searchHits_.at(at).toMap();
            spots.push_back(spotOf(hit, spotOf(hit).page != page));
        }
    }
    askHits(spots);
}

void ReaderViewport::onHitsPlaced(quint64 round, const QList<HitSpot>& spots, const QList<QVariantList>& rects) {
    if (round != hitRound_) return;
    for (qsizetype i = 0; i < spots.size(); ++i) hitPlaces_[spots.at(i)] = rects.at(i);
    if (hitWaits_ && searchIndex_ >= 0 && hitPlaces_.contains(spotOf(searchHits_.at(searchIndex_).toMap()))) {
        bringHitIntoView();
        emit searchChanged(); // the Find bar looks where the hit is
    }
    if (!markSpots_.empty()) finishMarking();
    update();
}

QRectF ReaderViewport::searchHitPlace() const {
    if (searchIndex_ < 0 || searchIndex_ >= searchHits_.size()) return {};
    const QVariantMap hit = searchHits_.at(searchIndex_).toMap();
    const auto page = static_cast<std::size_t>(hit.value(QStringLiteral("page")).toInt());
    const QVariantList rects = placeOf(spotOf(hit));
    if (rects.isEmpty() || page >= layout_.pageCount() || (singlePageMode() && layout_.rowOf(page) != singleRow_)) return {};
    return pointsToContent(page, rects.first().toRectF()).translated(-contentX_, -contentY_);
}

void ReaderViewport::showSearchHit(int index) {
    if (searchHits_.isEmpty()) return;
    index = ((index % searchHits_.size()) + searchHits_.size()) % searchHits_.size();
    searchIndex_ = index;
    const HitSpot spot = spotOf(searchHits_.at(index).toMap());
    if (static_cast<std::size_t>(spot.page) < layout_.pageCount()) {
        if (typedFrom_ < 0) recordJump();
        hitWaits_ = true;
        if (hitPlaces_.contains(spot)) bringHitIntoView();
        else askHits({spot});
    }
    emit searchChanged();
    update();
}

void ReaderViewport::bringHitIntoView() {
    hitWaits_ = false;
    const HitSpot spot = spotOf(searchHits_.at(searchIndex_).toMap());
    const int page = spot.page;
    const QVariantList rects = placeOf(spot);
    if (static_cast<std::size_t>(page) < layout_.pageCount()) {
        if (!rects.isEmpty()) {
            const auto target = static_cast<std::size_t>(page);
            const bool otherRow = singlePageMode() && layout_.rowOf(target) != singleRow_;
            if (otherRow) fitPageFor(target);
            const QRectF area = pointsToContent(target, rects.first().toRectF());
            // Bring the hit into view with some context above it.
            const bool under = covered_.intersects(area.translated(-contentX_, -contentY_));
            if (otherRow || under || area.top() < contentY_ || area.bottom() > contentY_ + height()) {
                const qreal above = height() / 3.0;
                const bool clear = covered_.bottom() < above || covered_.top() > above + area.height();
                scrollToPage(target, area.top() - (clear ? above : covered_.bottom() + area.height()));
            } else {
                askedPage_ = target;
                updateCurrentPage();
            }
            if (area.left() < contentX_ || area.right() > contentX_ + width()) {
                setContentX(area.left() - width() / 3.0);
            }
        } else {
            jumpToIndex(static_cast<std::size_t>(page));
        }
    }
    update();
}

void ReaderViewport::findNext() {
    typedFrom_ = -1;
    if (searchHits_.size() > 1 && searchIndex_ + 1 >= searchHits_.size() && !searching_) emit searchWrapped(true);
    showSearchHit(searchIndex_ + 1);
}

void ReaderViewport::findPrevious() {
    typedFrom_ = -1;
    if (searchHits_.size() > 1 && searchIndex_ == 0 && !searching_) emit searchWrapped(false);
    showSearchHit(searchIndex_ - 1);
}

void ReaderViewport::clearSearch() {
    if (latestSearch_) latestSearch_->fetch_add(1);
    typedFrom_ = -1;
    wantedHit_ = {-1, 0};
    searchQuery_.clear();
    forgetHits();
    searchExtras_.clear();
    searchIndex_ = -1;
    searching_ = false;
    searchProgress_ = 0.0;
    emit searchChanged();
    update();
}

// ------------------------------------------------------------- selection

void ReaderViewport::onSelected(quint64 requestId, const QString& text, const QVariantList& pages, const TextCaret& caret) {
    if ((requestId & kPageTextBit) != 0) {
        if (requestId != (kPageTextBit | pageTextRequest_)) return;
        const QString plain = text.normalized(QString::NormalizationForm_KC).simplified();
        if (plain != pageText_) { pageText_ = plain; emit pageTextChanged(); }
        return;
    }
    selectionBusy_ = false;
    const bool wanted = requestId == selectionRequest_;
    if (wanted) {
        selection_.clear();
        for (const QVariant& value : pages) {
            const QVariantMap part = value.toMap();
            selection_.push_back({part.value(QStringLiteral("page")).toInt(), part.value(QStringLiteral("rects")).toList(),
                                  part.value(QStringLiteral("text")).toString()});
        }
        selectedText_ = text;
        selectionArrived_ = true;
        caret_ = caret;
    }
    if (nextSelection_) askSelection(std::exchange(nextSelection_, nullptr));
    if (!wanted) return;
    emit selectionChanged();
    if (caretByKey_) {
        if (!caret_.head.valid()) caretMoves_.clear(); // no text to go through
        else if (caretMoves_.empty()) {
            revealCaret();
            if (!caret_.passed.isEmpty()) emit caretPassed(caret_.passed);
        }
    }
    restartCaretBlink();
    runCaretMoves();
    if (copyWaits_ && !selecting()) copySelection(*std::exchange(copyWaits_, std::nullopt));
    if (selectionArrived_ && markupPending_ >= 0) markWhenSelected();
    if (selectionArrived_ && insertAt_) insertWhenPlaced();
    if (selectionArrived_ && remarkPending_) remarkWhenSelected();
    if (!selecting()) emit selectionSettled();
}

bool ReaderViewport::selecting() const {
    return nextSelection_ || !caretMoves_.empty() || (selectionBusy_ && sentSelection_ == selectionRequest_);
}

void ReaderViewport::copySelection(bool joined) {
    if (selecting()) {
        copyWaits_ = joined;
        return;
    }
    if (!hasSelection()) return;
    if (!copyAllowed_) {
        emit copyRefused();
        return;
    }
    if (selectedAll_) {
        if (collecting_ != 0 || !textWorker_) return;
        collecting_ = ++copyRequest_;
        copyJoined_ = joined;
        emit bookCopying(pageCount());
        QMetaObject::invokeMethod(textWorker_, [worker = textWorker_, id = collecting_] { worker->collectText(id); }, Qt::QueuedConnection);
        return;
    }
    if (auto* clipboard = QGuiApplication::clipboard()) clipboard->setText(copied(selectedText_, joined));
}

void ReaderViewport::selectAll() {
    if (!textReady_ || !hasText_) return;
    if (layout_.pageCount() == 1) {
        selectAllOnPage();
        return;
    }
    clearSelection();
    caret_ = {};
    selectedAll_ = true;
    requestLines();
    emit selectionChanged();
    update();
}

void ReaderViewport::setHandSelectsText(bool on) {
    if (on == handSelectsText_) return;
    handSelectsText_ = on;
    emit handSelectsTextChanged();
}

void ReaderViewport::requestLines() {
    requestHits();
    const auto band = textWorker_ && textReady_ ? layout_.pagesInBand(contentY_, height()) : std::nullopt;
    if (!band) return;
    for (auto page = static_cast<int>(band->first); page <= static_cast<int>(band->last); ++page) {
        if (!linesAsked_.insert(page).second) continue;
        QMetaObject::invokeMethod(textWorker_, [worker = textWorker_, revision = documentRevision_, page] { worker->pageLines(revision, page); }, Qt::QueuedConnection);
    }
}

void ReaderViewport::selectAllOnPage() {
    if (!textWorker_ || currentPage_ < 1) return;
    clearSelection();
    askSelection([worker = textWorker_, page = currentPage_ - 1](quint64 id) { worker->selectPage(id, page); });
}

void ReaderViewport::clearSelection() {
    const bool waited = selecting();
    copyWaits_.reset();
    ++selectionRequest_;
    nextSelection_ = nullptr;
    caretMoves_.clear();
    if (caretMode_) caret_.anchor = caret_.head;
    else caret_ = {};
    update();
    if (waited) emit selectionSettled();
    if (!hasSelection() && selection_.empty()) return;
    selection_.clear();
    selectedText_.clear();
    selectedAll_ = false;
    emit selectionChanged();
    update();
}

// ----------------------------------------------------------------- caret

void ReaderViewport::setCaretMode(bool on) {
    if (on == caretMode_) return;
    caretMode_ = on;
    if (on && !caret_.head.valid()) moveCaret(CaretMove::lineStart, false); // stands on the first line in view
    else if (!on && selection_.empty()) caret_ = {};
    restartCaretBlink();
    emit caretModeChanged();
}

// Shift with the arrows, Home and End selects, from the caret or from the first line in
// view. With the text cursor on, the same keys without Shift move it.
bool ReaderViewport::caretKey(QKeyEvent* event) {
    const auto mods = event->modifiers();
    const bool shift = mods.testFlag(Qt::ShiftModifier);
    const bool ctrl = mods.testFlag(Qt::ControlModifier);
    if ((!shift && !caretMode_) || mods.testFlag(Qt::AltModifier) || pressed_ || !textReady_ || !hasText_) return false;
    switch (event->key()) {
    case Qt::Key_Left: moveCaret(ctrl ? CaretMove::wordLeft : CaretMove::left, shift); return true;
    case Qt::Key_Right: moveCaret(ctrl ? CaretMove::wordRight : CaretMove::right, shift); return true;
    case Qt::Key_Up: moveCaret(CaretMove::up, shift); return true;
    case Qt::Key_Down: moveCaret(CaretMove::down, shift); return true;
    case Qt::Key_Home: moveCaret(ctrl ? CaretMove::bookStart : CaretMove::lineStart, shift); return true;
    case Qt::Key_End: moveCaret(ctrl ? CaretMove::bookEnd : CaretMove::lineEnd, shift); return true;
    case Qt::Key_Return:
    case Qt::Key_Enter: {
        const QRectF caret = caretPlace();
        const auto link = caret.isEmpty() ? std::nullopt : linkAt(caret.center());
        if (link) followLink(link->link);
        return link.has_value();
    }
    default: return false;
    }
}

void ReaderViewport::moveCaret(CaretMove move, bool extend) {
    if (selectedAll_) clearSelection();
    caretMoves_.emplace_back(move, extend); // each key starts from where the one before ended
    runCaretMoves();
}

void ReaderViewport::runCaretMoves() {
    if (selectionBusy_ || caretMoves_.empty() || !textWorker_ || currentPage_ < 1) return;
    const auto [move, extend] = caretMoves_.front();
    caretMoves_.pop_front();
    caretByKey_ = true;
    selectionBusy_ = true;
    selectionArrived_ = false;
    const auto page = static_cast<std::size_t>(currentPage_ - 1);
    const auto r = layout_.pageRect(page);
    const QPointF at = contentToPoints(page, {r.x + r.width / 2, std::clamp(contentY_ + 8.0, r.y, r.bottom())});
    sentSelection_ = ++selectionRequest_;
    QMetaObject::invokeMethod(textWorker_, [worker = textWorker_, id = sentSelection_, from = caret_, move, extend, page = static_cast<int>(page), at] {
        worker->moveCaret(id, from.anchor, from.head, move, extend, from.goalX, page, at);
    }, Qt::QueuedConnection);
}

QRectF ReaderViewport::caretPlace() const {
    if (!caret_.head.valid() || caret_.line.height() <= 0 || static_cast<std::size_t>(caret_.head.page) >= layout_.pageCount()) return {};
    if (!caretMode_ && (tool_ != SelectTool || !selection_.empty())) return {};
    const double scale = zoom() * atlas::reader::kPointsToLogicalPixels;
    return pointsToContent(static_cast<std::size_t>(caret_.head.page), caret_.line.adjusted(-1 / scale, 0, 1 / scale, 0)).translated(horizontalInset() - contentX_, -contentY_);
}

void ReaderViewport::restartCaretBlink() {
    caretOn_ = true;
    const int flash = QGuiApplication::styleHints()->cursorFlashTime(); // 0: Windows is told not to blink
    if (hasActiveFocus() && flash > 0 && !caretPlace().isEmpty()) caretTimer_.start(flash / 2);
    else caretTimer_.stop();
    update();
}

void ReaderViewport::revealCaret() {
    if (caret_.line.height() <= 0) return;
    const auto page = static_cast<std::size_t>(caret_.head.page);
    if (page >= layout_.pageCount()) return;
    if (singlePageMode() && layout_.rowOf(page) != singleRow_) jumpToIndex(page);
    const QRectF line = pointsToContent(page, caret_.line.adjusted(-0.5, 0, 0.5, 0));
    const double margin = std::min(24.0, height() / 8);
    if (line.top() < contentY_ + margin) scrollToPage(page, line.top() - margin);
    else if (line.bottom() > contentY_ + height() - margin) scrollToPage(page, line.bottom() + margin - height());
    if (line.left() < contentX_ + margin || line.right() > contentX_ + width() - margin) setContentX(line.center().x() - width() / 2);
}

// ----------------------------------------------------------------- links

void ReaderViewport::requestVisibleLinks() {
    requestLines();
    if (!textWorker_ || !textReady_ || layout_.pageCount() == 0) return;
    const auto band = layout_.pagesInBand(contentY_, height());
    if (!band) return;
    for (std::size_t i = band->first; i <= band->last; ++i) {
        const int page = static_cast<int>(i);
        if (linksRequested_[page]) continue;
        linksRequested_[page] = true;
        QMetaObject::invokeMethod(textWorker_, [worker = textWorker_, page] { worker->links(page); },
                                  Qt::QueuedConnection);
    }
}

void ReaderViewport::onPageLinks(quint64 revision, int page, const QVariantList& links) {
    if (revision != documentRevision_) return;
    links_[page] = links;
}

std::optional<ReaderViewport::PageLink> ReaderViewport::linkAt(QPointF itemPos) const {
    const QPointF content = toContent(itemPos);
    const auto page = pageAtContent(content);
    if (!page) return std::nullopt;
    const auto it = links_.find(static_cast<int>(*page));
    if (it == links_.end()) return std::nullopt;
    const QPointF points = contentToPoints(*page, content);
    for (const QVariant& value : it->second) {
        const QVariantMap link = value.toMap();
        if (!works(link)) continue;
        for (const QVariant& piece : link.value(QStringLiteral("rects")).toList()) {
            if (piece.toRectF().contains(points)) return PageLink{static_cast<int>(*page), link};
        }
    }
    return std::nullopt;
}

void ReaderViewport::followLinkAt(qreal x, qreal y) {
    if (const auto link = linkAt({x, y})) followLink(link->link);
}

void ReaderViewport::followLink(const QVariantMap& link) {
    if (link.contains(QStringLiteral("fx"))) goToPlace(link);
    else emit linkRequested(link);
}

std::vector<QRectF> ReaderViewport::linkPieces(const PageLink& link) const {
    std::vector<QRectF> pieces;
    if (static_cast<std::size_t>(link.page) >= layout_.pageCount()) return pieces;
    for (const QVariant& piece : link.link.value(QStringLiteral("rects")).toList())
        pieces.push_back(pointsToContent(static_cast<std::size_t>(link.page), piece.toRectF()).translated(horizontalInset() - contentX_, -contentY_));
    return pieces;
}

QRectF ReaderViewport::linkPlace(const PageLink& link) const {
    QRectF whole;
    for (const QRectF& piece : linkPieces(link)) whole = whole.united(piece);
    return whole;
}

void ReaderViewport::setHoveredLink(std::optional<PageLink> link) {
    if (link == hoveredLink_) return;
    hoveredLink_ = std::move(link);
    emit hoveredLinkChanged();
}

void ReaderViewport::dropLinkFocus() {
    if (!linkFocus_) return;
    linkFocus_.reset();
    emit focusedLinkChanged();
    update();
}

void ReaderViewport::setFocusedAnnotation(const QString& id) {
    if (id == focusedAnnotation_) return;
    focusedAnnotation_ = id;
    emit focusedAnnotationChanged();
}

// The next link or comment that can be seen, from the top of the view down. False when
// there is none left that way: Tab then leaves the page.
bool ReaderViewport::focusNext(int step) {
    const auto band = layout_.pageCount() == 0 ? std::nullopt : layout_.pagesInBand(contentY_, height());
    if (!band) return false;
    struct Stop final {
        QRectF place;
        std::optional<PageLink> link;
        std::string comment;
    };
    std::vector<Stop> seen;
    for (std::size_t page = band->first; page <= band->last; ++page) {
        if (singlePageMode() && layout_.rowOf(page) != singleRow_) continue; // not on the screen
        if (const auto links = links_.find(static_cast<int>(page)); links != links_.end()) {
            for (const QVariant& link : links->second) {
                PageLink one{static_cast<int>(page), link.toMap()};
                const QRectF place = linkPlace(one);
                if (boundingRect().intersects(place)) seen.push_back({place, std::move(one), {}});
            }
        }
        if (!annotations_ || !annotations_->showAll()) continue;
        for (const annotations::Annotation* a : annotations_->editor().onPage(static_cast<std::uint32_t>(page))) {
            if (a->hidden || !a->replyTo.empty()) continue;
            const QRectF place = toItem(page, bounds(*a));
            if (boundingRect().intersects(place)) seen.push_back({place, {}, a->id});
        }
    }
    std::stable_sort(seen.begin(), seen.end(), [](const Stop& a, const Stop& b) {
        if (std::abs(a.place.top() - b.place.top()) > std::min(a.place.height(), b.place.height()) / 2) return a.place.top() < b.place.top();
        return a.place.left() < b.place.left();
    });
    // From the link reached last, or from the comment chosen, whichever way it was chosen.
    const std::string chosen = annotations_ && annotations_->selected().size() == 1 ? annotations_->selected().front() : std::string{};
    auto next = std::find_if(seen.begin(), seen.end(), [&](const Stop& stop) { return linkFocus_ ? stop.link == linkFocus_ : !stop.link && stop.comment == chosen; });
    if (next == seen.end()) {
        if (seen.empty()) {
            dropLinkFocus();
            return false;
        }
        next = step > 0 ? seen.begin() : std::prev(seen.end());
    } else if (step > 0 ? std::next(next) == seen.end() : next == seen.begin()) {
        dropLinkFocus();
        return false;
    } else {
        next += step;
    }
    const Stop& stop = *next;
    if (!stop.link) {
        dropLinkFocus();
        annotations_->select({stop.comment});
        setFocusedAnnotation(QString::fromStdString(stop.comment));
        return true;
    }
    if (annotations_) annotations_->clearSelection(); // Delete is not for a comment one has left
    linkFocus_ = stop.link;
    emit focusedLinkChanged();
    update();
    return true;
}

void ReaderViewport::goToPlace(const QVariantMap& place) {
    if (layout_.pageCount() == 0) return;
    const auto page = static_cast<std::size_t>(std::clamp(place.value(QStringLiteral("page")).toInt(), 0, static_cast<int>(layout_.pageCount()) - 1));
    const double fx = place.value(QStringLiteral("fx")).toDouble();
    const double fy = place.value(QStringLiteral("fy")).toDouble();
    const QSizeF size = uprightPageSize(page);
    bool visible = false;
    recordJump();
    if (!keepZoom_) {
        const QString fit = place.value(QStringLiteral("fit")).toString();
        const double zoom = place.value(QStringLiteral("zoom")).toDouble();
        const QRectF box = place.value(QStringLiteral("box")).toRectF();
        if (fit == QStringLiteral("box") && !box.isEmpty()) {
            showArea(page, {box.x() * size.width(), box.y() * size.height(), box.width() * size.width(), box.height() * size.height()});
            return;
        }
        if (fit == QStringLiteral("page")) setFitMode(FitMode::Page);
        else if (fit == QStringLiteral("width")) setFitMode(FitMode::Width);
        else if (fit == QStringLiteral("height")) setFitMode(FitMode::Height);
        else if (zoom > 0.0 && std::isfinite(zoom)) setZoom(zoom);
        visible = fit == QStringLiteral("visible");
    }
    // Some files carry garbage: trust only a point on the page.
    const bool usable = place.value(QStringLiteral("hasTop"), true).toBool() && std::isfinite(fx) && std::isfinite(fy) && fy > 0.0 && fy <= 1.0;
    const QPointF point{std::clamp(fx, 0.0, 1.0) * size.width(), fy * size.height()};
    if (usable) revealPoint(page, point);
    else jumpToIndex(page);
    if (visible) fitVisibleOf(static_cast<int>(page), usable ? point : QPointF{});
}

void ReaderViewport::openAt(const QVariantMap& place) {
    goToPlace(place);
    history_.clear();
    emit historyChanged();
}

void ReaderViewport::revealPoint(std::size_t page, QPointF points) {
    fitPageFor(page);
    const QRectF target = pointsToContent(page, QRectF{points, QSizeF{1, 1}});
    scrollToPage(page, target.top() - layout_.settings().pageGap);
    // Sideways only when the point is out of view, so a zoomed page does not jump about.
    if (target.left() < contentX_ || target.right() > contentX_ + width()) setContentX(target.left() - width() / 8.0);
}

QVariantMap ReaderViewport::viewLocation() const {
    QVariantMap result;
    if (layout_.pageCount() == 0 || currentPage_ < 1) return result;
    const auto page = static_cast<std::size_t>(currentPage_ - 1);
    const auto r = layout_.pageRect(page);
    const QSizeF size = pageSizePoints(currentPage_);
    const bool upright = static_cast<int>(layout_.settings().viewRotation) % 2 == 0;
    const double w = upright ? size.width() : size.height();
    const double h = upright ? size.height() : size.width();
    // The top of the view, or the top of the page when the view starts above it.
    const QPointF points = contentToPoints(page, QPointF{r.x, std::max<double>(contentY_, r.y)});
    const double fx = w > 0 ? std::clamp(points.x() / w, 0.0, 1.0) : 0.0;
    const double fy = h > 0 ? std::clamp(points.y() / h, 0.0, 1.0) : 0.0;
    result.insert(QStringLiteral("page"), static_cast<int>(page));
    result.insert(QStringLiteral("fx"), fx);
    result.insert(QStringLiteral("fy"), fy);
    result.insert(QStringLiteral("zoom"), layout_.settings().zoom);
    return result;
}

// ------------------------------------------------------------ geometry

QPointF ReaderViewport::toContent(QPointF itemPos) const {
    return {itemPos.x() - horizontalInset() + contentX_, itemPos.y() + contentY_};
}

std::optional<std::size_t> ReaderViewport::pageAtContent(QPointF content) const {
    if (layout_.pageCount() == 0) return std::nullopt;
    const auto band = layout_.pagesInBand(content.y() - 1.0, 2.0);
    if (!band) return std::nullopt;
    for (std::size_t i = band->first; i <= band->last; ++i) {
        if (singlePageMode() && layout_.rowOf(i) != singleRow_) continue; // not on screen
        const auto r = layout_.pageRect(i);
        if (content.x() >= r.x && content.x() <= r.right() && content.y() >= r.y && content.y() <= r.bottom()) return i;
    }
    return std::nullopt;
}

QRectF ReaderViewport::pointsToContent(std::size_t page, const QRectF& points) const {
    const auto r = layout_.pageRect(page);
    const QSizeF size = pageSizePoints(static_cast<int>(page) + 1); // upright (view rotation removed below)
    const double s = layout_.settings().zoom * atlas::reader::kPointsToLogicalPixels;
    const int turns = static_cast<int>(layout_.settings().viewRotation);
    // pageSizePoints() is already rotated by the view; recover the unrotated size.
    const double w = (turns % 2 == 0) ? size.width() : size.height();
    const double h = (turns % 2 == 0) ? size.height() : size.width();
    QRectF out;
    switch (turns) {
    case 1: out = QRectF{(h - points.bottom()) * s, points.left() * s, points.height() * s, points.width() * s}; break;
    case 2: out = QRectF{(w - points.right()) * s, (h - points.bottom()) * s, points.width() * s, points.height() * s}; break;
    case 3: out = QRectF{points.top() * s, (w - points.right()) * s, points.height() * s, points.width() * s}; break;
    default: out = QRectF{points.left() * s, points.top() * s, points.width() * s, points.height() * s}; break;
    }
    return out.translated(r.x, r.y);
}

QPointF ReaderViewport::contentToPoints(std::size_t page, QPointF content) const {
    const auto r = layout_.pageRect(page);
    const QSizeF size = pageSizePoints(static_cast<int>(page) + 1);
    const double s = layout_.settings().zoom * atlas::reader::kPointsToLogicalPixels;
    const int turns = static_cast<int>(layout_.settings().viewRotation);
    const double w = (turns % 2 == 0) ? size.width() : size.height();
    const double h = (turns % 2 == 0) ? size.height() : size.width();
    const double x = (content.x() - r.x) / s;
    const double y = (content.y() - r.y) / s;
    switch (turns) {
    case 1: return {y, h - x};
    case 2: return {w - x, h - y};
    case 3: return {w - y, x};
    default: return {x, y};
    }
}

// On a line of text, or so near to one that the pointer does not change between two lines.
bool ReaderViewport::wordsAt(QPointF itemPos) const {
    const QPointF content = toContent(itemPos);
    const auto page = pageAtContent(content);
    const auto areas = page ? textAreas_.find(static_cast<int>(*page)) : textAreas_.end();
    if (areas == textAreas_.end()) return false;
    const QPointF points = contentToPoints(*page, content);
    QRectF above, below;
    for (const QRectF& line : areas->second) {
        const qreal by = std::min(line.width(), line.height()) / 4;
        if (line.adjusted(-by, -by, by, by).contains(points)) return true;
        if (points.x() < line.left() - by || points.x() > line.right() + by) continue;
        if (line.bottom() < points.y() && (above.isNull() || line.bottom() > above.bottom())) above = line;
        if (line.top() > points.y() && (below.isNull() || line.top() < below.top())) below = line;
    }
    // Between two lines of one paragraph, also where they stand far apart as in Urdu books.
    return !above.isNull() && !below.isNull() && below.top() - above.bottom() < 1.5 * std::max(above.height(), below.height());
}

bool ReaderViewport::mayBeWords(QPointF itemPos) const {
    const auto page = pageAtContent(toContent(itemPos));
    return page && (!textAreas_.contains(static_cast<int>(*page)) || wordsAt(itemPos));
}

void ReaderViewport::setToolPicture(const QUrl& picture) {
    if (picture == toolPicture_) return;
    toolPicture_ = picture;
    updateToolCursor();
    emit toolPictureChanged();
}

// ----------------------------------------------------------------- tools

void ReaderViewport::setTool(int tool) {
    tool = std::clamp(tool, static_cast<int>(HandTool), static_cast<int>(InsertTextTool));
    if (tool == tool_) return;
    endGesture(true);
    tool_ = tool;
    forgetCorners();
    hoverKind_ = -1;
    markupPending_ = -1;
    insertAt_.reset();
    taken_.reset();
    lastDrawing_.clear(); // the next drawing is a new one
    // A click beside a selection only lets go of it. The first click of a tool just picked must do its work.
    if (annotations_ && tool > LassoTool) annotations_->clearSelection();
    updateToolCursor();
    emit toolChanged();
    scheduleRender(); // a drawing tool wants the page image at hand
}

void ReaderViewport::askForMenu(qreal x, qreal y) {
    if (const QString id = annotationAt(x, y); !id.isEmpty()) {
        const std::string key = id.toStdString();
        const auto& selected = annotations_->selected();
        if (std::find(selected.begin(), selected.end(), key) == selected.end()) annotations_->select({key});
        emit annotationMenuRequested(id, x, y);
        return;
    }
    if (byFinger_) setHoveredLink(linkAt({x, y})); // a finger does not hover
    emit contextMenuRequested(x, y);
}

void ReaderViewport::mousePressEvent(QMouseEvent* event) {
    forceActiveFocus(Qt::MouseFocusReason);
    dropLinkFocus();
    setFocusedAnnotation({});
    glideTimer_.stop();
    pull_.clear();
    pullClock_.start();
    byFinger_ = event->pointingDevice() != nullptr && event->pointingDevice()->type() == QInputDevice::DeviceType::TouchScreen;
    if (autoScrolling()) { // any click stops AutoScroll (Foxit)
        stopAutoScroll();
        event->accept();
        return;
    }
    if (event->button() == Qt::MiddleButton || event->button() == Qt::BackButton || event->button() == Qt::ForwardButton) {
        if (!pressed_) {
            if (event->button() == Qt::MiddleButton) steerAutoScroll(event->position());
            else if (event->button() == Qt::BackButton) goBack();
            else goForward();
        }
        event->accept();
        return;
    }
    if (event->button() == Qt::RightButton && !penHeld_) {
        if (gesture_ != Gesture::none) {
            if (gesture_ == Gesture::corners) emit cornersMenuRequested(event->position().x(), event->position().y());
            event->accept();
            return;
        }
        askForMenu(event->position().x(), event->position().y());
        event->accept();
        return;
    }
    pressed_ = true;
    dragged_ = false;
    byHand_ = false;
    dropsTaken_ = std::exchange(taken_, std::nullopt).has_value();
    // By the time the hand clicked: a busy PC can bring a click long after it.
    const bool stamped = event->timestamp() > 0 && lastClickStamp_ > 0;
    const qint64 since = stamped ? static_cast<qint64>(event->timestamp() - lastClickStamp_) : lastClick_.elapsed();
    const bool again = lastClick_.isValid() && since >= 0 && since < QGuiApplication::styleHints()->mouseDoubleClickInterval() &&
                       (event->position() - pressPos_).manhattanLength() < 2 * kDragThreshold;
    clicks_ = clicks_ >= 2 && again ? clicks_ + 1 : 1;
    dragUnit_ = TextUnit::letter;
    dragFromCaret_ = false;
    boxSelecting_ = false;
    pressPos_ = event->position();
    pressScroll_ = {contentX_, contentY_};
    pressPage_ = pageAtContent(toContent(pressPos_));
    if (pressPage_) pressPoints_ = contentToPoints(*pressPage_, toContent(pressPos_));
    turnedNow_ = false;
    // A click on the other page of the spread makes that one the current page.
    if (pressPage_ && currentPage_ > 0 && layout_.rowOf(*pressPage_) == layout_.rowOf(static_cast<std::size_t>(currentPage_ - 1))) {
        askedPage_ = pressPage_;
        updateCurrentPage();
    }
    if (annotationPress(event)) {
        if (gesture_ == Gesture::none) pressed_ = false; // the click did all there was to do
        event->accept();
        return;
    }
    byHand_ = tool_ == HandTool && handSelectsText_ && !byFinger_ && (hoverKind_ == 13 || clicks_ > 1) && wordsAt(pressPos_);
    const bool onWords = byHand_ || mayBeWords(pressPos_);
    const bool selects = tool_ == SelectTool || byHand_;
    if (tool_ == HandTool) updateToolCursor();
    if (selects && onWords && pressPage_ && clicks_ >= 3) { // three clicks a line, four the page
        lastClick_.restart();
        dragUnit_ = clicks_ == 3 ? TextUnit::line : TextUnit::page;
        lastClickStamp_ = event->timestamp();
        selectUnit(*pressPage_, pressPoints_, dragUnit_);
    } else if (selects && pressPage_ && event->modifiers().testFlag(Qt::ShiftModifier) && caret_.anchor.valid()) {
        dragFromCaret_ = true;
        selectTo(pressPos_);
    } else {
        boxSelecting_ = selects && pressPage_ && (!onWords || event->modifiers().testFlag(Qt::AltModifier));
        if (followsText(tool_) || byHand_) clearSelection();
    }
    event->accept();
}

// The Hand moves inside the page. In the layouts that show one page at a time a
// clear pull past its end turns it, once for each drag.
void ReaderViewport::dragPage(qreal target, QPointF at) {
    if (lockUpDown_) return;
    if (!singlePageMode() || layout_.rows().empty()) {
        setContentY(target);
        return;
    }
    const auto [low, high] = rowScrollRange(singleRow_);
    showRow(singleRow_, target);
    const qreal over = target > high ? target - high : std::min(0.0, target - low);
    if (turnedNow_ || std::abs(over) < kTurnPull) return;
    const auto before = singleRow_;
    scrollBy(over);
    if (singleRow_ == before) return;
    turnedNow_ = true;
    pressPos_ = at;
    pressScroll_ = {contentX_, contentY_};
}

// A page pulled quickly and let go moves on and slows down. One page at a time stays put.
void ReaderViewport::startGlide() {
    if (!glides_ || pull_.size() < 2 || singlePageMode()) return;
    const auto took = pull_.back().first - pull_.front().first;
    if (took <= 0 || pullClock_.elapsed() - pull_.back().first > 60) return; // it was held still first
    glide_ = (pull_.back().second - pull_.front().second) / static_cast<qreal>(took);
    if (std::hypot(glide_.x(), glide_.y()) < 0.4) return;
    glideAt_ = {contentX_, contentY_};
    glideTimer_.start();
}

void ReaderViewport::glide() {
    const bool moved = std::abs(contentX_ - glideAt_.x()) > 0.5 || std::abs(contentY_ - glideAt_.y()) > 0.5;
    if (moved || lockSideways_ || lockUpDown_ || std::hypot(glide_.x(), glide_.y()) < 0.05) {
        glideTimer_.stop();
        return;
    }
    setContentX(contentX_ - glide_.x() * 16);
    setContentY(contentY_ - glide_.y() * 16);
    glide_ *= 0.94;
    if (QPointF{contentX_, contentY_} == glideAt_) glideTimer_.stop(); // the end of the book
    glideAt_ = {contentX_, contentY_};
}

void ReaderViewport::mouseMoveEvent(QMouseEvent* event) {
    pointer_ = event->position();
    if (!pressed_) return;
    if (gesture_ != Gesture::none) {
        annotationMove(event);
        event->accept();
        return;
    }
    const QPointF delta = event->position() - pressPos_;
    if (!dragged_ && std::hypot(delta.x(), delta.y()) < kDragThreshold) return;
    dragged_ = true;
    if (dragUnit_ == TextUnit::page) return;
    switch (boxSelecting_ ? static_cast<int>(SnapshotTool) : byHand_ ? static_cast<int>(SelectTool) : tool_) { // a box, as SnapShot draws it
    case HandTool:
        if (!lockSideways_) setContentX(pressScroll_.x() - delta.x());
        dragPage(pressScroll_.y() - delta.y(), event->position());
        pull_.emplace_back(pullClock_.elapsed(), event->position());
        while (pull_.size() > 2 && pull_.back().first - pull_.front().first > 100) pull_.pop_front();
        break;
    case SelectTool:
    case HighlightTool:
    case UnderlineTool:
    case StrikeoutTool:
    case SquigglyTool:
    case ReplaceTextTool:
        if (pressPage_) {
            if (!std::exchange(selectingText_, true)) emit drawingChanged();
            dragPos_ = event->position();
            if (dragPos_.y() < 0 || dragPos_.y() > height()) edgeTimer_.start();
            selectTo(dragPos_);
        }
        break;
    case InsertTextTool: break; // it goes where the button comes up
    default:
        rubberBand_ = QRectF{pressPos_, event->position()}.normalized();
        update();
        break;
    }
    event->accept();
}

void ReaderViewport::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::MiddleButton && steerFrom_ && (event->position() - *steerFrom_).manhattanLength() > kSteerRest) stopAutoScroll(); // it was held and pulled
    if (event->button() == Qt::MiddleButton || event->button() == Qt::BackButton || event->button() == Qt::ForwardButton) return event->accept();
    if (std::exchange(selectingText_, false)) emit drawingChanged();
    if (!pressed_) return;
    pressed_ = false;
    if (hovering_) restTimer_.start(); // what is under the pointer now
    if (gesture_ != Gesture::none) {
        annotationRelease(event);
        event->accept();
        return;
    }
    if (tool_ == HandTool) {
        updateToolCursor();
        if (dragged_ && !byHand_) startGlide();
    }
    if (dragged_ && tool_ != SelectTool && followsText(tool_)) markWhenSelected();
    if (tool_ == InsertTextTool) {
        if (dragged_ || !chooseWithTool(event->position())) insertTextAt(event->position());
    } else if (!dragged_) {
        // A click: follow a link (any tool), otherwise put the caret there.
        if (tool_ == HandTool && handSelectsText_ && !byHand_) clearSelection();
        if (clicks_ > 1 || dragFromCaret_) {
            // the words are chosen already
        } else if (chooseWithTool(event->position())) {
            // a mark of the tool's own kind
        } else if (tool_ == SnapshotTool && dropsTaken_) {
            // the click let go of what was taken before
        } else if (pressPage_ && tool_ == SnapshotTool) { // takes the page
            const auto r = layout_.pageRect(*pressPage_);
            copyPicture({r.x, r.y, r.width, r.height});
        } else if (tool_ == MarqueeTool) { // one step in, with Ctrl out
            zoomAround(atlas::reader::nextZoom(zoom(), event->modifiers().testFlag(Qt::ControlModifier) ? -1 : 1), event->position());
        } else if (const auto link = linkAt(event->position())) {
            followLink(link->link);
        } else if (pressPage_ && (caretMode_ || (tool_ == SelectTool && mayBeWords(event->position())))) {
            askSelection([worker = textWorker_, page = static_cast<int>(*pressPage_), at = pressPoints_](quint64 id) { worker->placeCaret(id, page, at); });
        }
    } else if (boxSelecting_) {
        const auto page = static_cast<std::size_t>(*pressPage_);
        const QRectF box = QRectF{pressPoints_, contentToPoints(page, toContent(event->position()))}.normalized();
        askSelection([worker = textWorker_, page = static_cast<int>(page), box](quint64 id) { worker->selectBox(id, page, box); });
    } else if (tool_ == SnapshotTool && rubberBand_.width() > 4 && rubberBand_.height() > 4) {
        copyPicture({toContent(rubberBand_.topLeft()), rubberBand_.size()});
    } else if (tool_ == MarqueeTool && rubberBand_.width() > 4 && rubberBand_.height() > 4) {
        finishMarquee(rubberBand_);
    }
    rubberBand_ = {};
    update();
    event->accept();
}

void ReaderViewport::mouseDoubleClickEvent(QMouseEvent* event) {
    if (gesture_ == Gesture::corners) {
        pressed_ = false;
        endGesture(true);
        event->accept();
        return;
    }
    if (const std::string own = ownKindAt(event->position()); !own.empty() && holdsWithTool() && own == clicked_) {
        pressed_ = false;
        endGesture(false);
        emit noteRequested(QString::fromStdString(own), true);
    } else if (const bool hand = tool_ == HandTool && handSelectsText_ && !byFinger_; (hand && wordsAt(event->position())) || (followsText(tool_) && mayBeWords(event->position()))) {
        byHand_ = hand;
        if (hand) updateToolCursor();
        if (clicks_ >= 3) { // Windows calls the fourth click a double one too
            event->accept();
            return;
        }
        clicks_ = 2;
        lastClickStamp_ = event->timestamp();
        lastClick_.restart();
        if (const auto page = pageAtContent(toContent(event->position()))) {
            if (tool_ == SelectTool || byHand_) dragUnit_ = TextUnit::word;
            selectUnit(*page, contentToPoints(*page, toContent(event->position())), TextUnit::word);
            if (tool_ != SelectTool && !byHand_) markWhenSelected();
        }
    } else if ((tool_ == HandTool || tool_ == SelectAnnotationTool) && signAt(event->position()).isEmpty()) { // the first click on a sign did it
        if (const QString id = annotationAt(event->position().x(), event->position().y()); !id.isEmpty()) {
            pressed_ = false;
            endGesture(false);
            emit noteRequested(id, true);
        }
    }
    event->accept();
}

void ReaderViewport::hoverLeaveEvent(QHoverEvent* event) {
    hovering_ = false;
    restTimer_.stop();
    hoverKind_ = -1;
    if (!hoveredAnnotation_.isEmpty()) {
        hoveredAnnotation_.clear();
        emit hoveredAnnotationChanged();
    }
    setHoveredLink(std::nullopt);
    QQuickItem::hoverLeaveEvent(event);
}

void ReaderViewport::hoverMoveEvent(QHoverEvent* event) {
    pointer_ = event->position();
    hovering_ = true;
    if (steerFrom_) return;
    if (gesture_ == Gesture::corners) {
        updateCorners(event->position(), event->modifiers());
        return;
    }
    restTimer_.start();
    updateHover(pointer_, false);
}

void ReaderViewport::updateHover(QPointF at, bool rested) {
    if (steerFrom_ || gesture_ == Gesture::corners) return;
    if (auto link = linkAt(at); link != hoveredLink_) {
        setHoveredLink(std::move(link));
        if (hoveredLink_) setCursor(Qt::PointingHandCursor);
        else updateToolCursor();
    }
    const QString sign = drawing() ? QString{} : signAt(at);
    const QString over = drawing() ? QString{} : sign.isEmpty() ? annotationAt(at.x(), at.y()) : sign;
    if (over != hoveredAnnotation_) {
        hoveredAnnotation_ = over;
        emit hoveredAnnotationChanged();
    }
    int kind = -1;
    if (annotations_ && (tool_ == HandTool || tool_ == SelectAnnotationTool || tool_ == LassoTool)) {
        kind = gripAt(at) >= 0 ? 10 : handleAt(at);
        if (kind < 0 && !over.isEmpty()) {
            const auto& chosen = annotations_->selected();
            const bool moves = annotations_->selectionMoves() && std::ranges::find(chosen, over.toStdString()) != chosen.end();
            kind = !sign.isEmpty() && tool_ != LassoTool ? 12 : moves ? 14 : 9;
        }
    } else if (annotations_) {
        if (holdsWithTool()) kind = gripAt(at) >= 0 ? 10 : handleAt(at);
        if (kind < 0 && !ownKindAt(at).empty()) kind = 11;
    }
    if (kind < 0 && !hoveredLink_) {
        const bool hand = tool_ == HandTool && handSelectsText_ && (rested || hoverKind_ == 13) && wordsAt(at);
        if (hand || (tool_ == SelectTool && mayBeWords(at))) kind = 13;
    }
    if (kind == hoverKind_) return;
    hoverKind_ = kind;
    if (kind == 13) updateToolCursor();
    else if (kind == 10 && !onlySelected()->quads.empty()) setCursor(Qt::SizeHorCursor);
    else if (kind == 9 || kind == 11) setCursor(Qt::ArrowCursor);
    else if (kind == 8 || kind == 12) setCursor(Qt::PointingHandCursor);
    else if (kind >= 10) setCursor(Qt::SizeAllCursor);
    else if (kind >= 0) { // from the top left, going round; a turned selection turns them along
        constexpr Qt::CursorShape shapes[] = {Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor, Qt::SizeHorCursor};
        setCursor(shapes[(kind + static_cast<int>(std::lround(selectionTurn() / 45))) % 4]);
    }
    else if (hoveredLink_) setCursor(Qt::PointingHandCursor);
    else updateToolCursor();
}

// The pages are drawn again for the picture, so it is as sharp as asked at any zoom.
void ReaderViewport::copyPicture(QRectF content) {
    if (!copyAllowed_) {
        emit copyRefused();
        return;
    }
    if (!worker_) return;
    std::vector<std::pair<std::size_t, QRectF>> pages; // and what is taken of each
    QRectF taken;
    for (std::size_t page = 0; page < layout_.pageCount(); ++page) {
        if (singlePageMode() && layout_.rowOf(page) != singleRow_) continue;
        const auto r = layout_.pageRect(page);
        const QRectF part = QRectF{r.x, r.y, r.width, r.height}.intersected(content);
        if (part.width() < 1 || part.height() < 1) continue;
        pages.emplace_back(page, part);
        taken = taken.united(part);
    }
    if (pages.empty()) return;
    const std::size_t first = pages.front().first;
    taken_ = {first, QRectF{contentToPoints(first, taken.topLeft()), contentToPoints(first, taken.bottomRight())}.normalized()};
    constexpr double kMostPixels = 64e6; // of one page; larger sheets are drawn less finely
    double scale = snapshotDpi_ / (96.0 * zoom());
    for (const auto& [page, part] : pages) {
        const auto r = layout_.pageRect(page);
        scale = std::min(scale, std::sqrt(kMostPixels / (r.width * r.height)));
    }
    std::vector<PicturePart> parts;
    for (const auto& [page, part] : pages) {
        const auto r = layout_.pageRect(page);
        const QSize pixels{qMax(1, qRound(r.width * scale)), qMax(1, qRound(r.height * scale))};
        const QRect area = QRectF{(part.left() - r.x) * scale, (part.top() - r.y) * scale, part.width() * scale, part.height() * scale}.toRect();
        parts.push_back({static_cast<int>(page), pixels, area.intersected(QRect{QPoint{}, pixels}), ((part.topLeft() - taken.topLeft()) * scale).toPoint(), paintFor(static_cast<int>(page))});
    }
    QMetaObject::invokeMethod(worker_, [worker = worker_, id = ++pictureRequest_, revision = documentRevision_, size = (taken.size() * scale).toSize().expandedTo({1, 1}),
                                        dpi = qRound(scale * 96.0 * zoom()), turns = static_cast<int>(layout_.settings().viewRotation), parts = std::move(parts)] {
        worker->makePicture(id, revision, size, dpi, turns, parts);
    }, Qt::QueuedConnection);
}

void ReaderViewport::finishMarquee(const QRectF& itemRect) {
    if (layout_.pageCount() == 0) return;
    // Hold on to the point of the page: margins and gaps between pages do not zoom.
    const QPointF centre = toContent(itemRect.center());
    const auto page = pageAtContent(centre).value_or(layout_.pageAt(centre.y()).value_or(0));
    const QPointF points = contentToPoints(page, centre);
    const QSizeF size = itemRect.size() / (zoom() * atlas::reader::kPointsToLogicalPixels);
    const QSizeF half = (static_cast<int>(layout_.settings().viewRotation) % 2 == 0 ? size : size.transposed()) / 2;
    showArea(page, {points - QPointF{half.width(), half.height()}, points + QPointF{half.width(), half.height()}});
}

void ReaderViewport::showArea(std::size_t page, const QRectF& points) {
    const QRectF now = pointsToContent(page, points); // turned with the view
    if (now.isEmpty()) return;
    setZoom(zoom() * std::min(width() / now.width(), height() / now.height()));
    const QPointF target = pointsToContent(page, points).center();
    setContentX(target.x() - width() / 2.0);
    scrollToPage(page, target.y() - height() / 2.0);
}

// ------------------------------------------------------------ commands

void ReaderViewport::requestWordCount() {
    if (!textWorker_) return;
    const quint64 id = ++wordCountRequest_;
    QMetaObject::invokeMethod(textWorker_, [worker = textWorker_, id, page = currentPage() - 1, text = selectedText_] { worker->wordCount(id, page, text); },
                              Qt::QueuedConnection);
}

double ReaderViewport::selectedTypeSize() const {
    if (selection_.empty() || selection_.front().rects.isEmpty()) return 0;
    const QString first = selection_.front().text.section(QRegularExpression{QStringLiteral("[\\r\\n]+")}, 0, 0, QString::SectionSkipEmpty);
    QRectF line = selection_.front().rects.front().toRectF();
    for (const QVariant& value : selection_.front().rects) { // in some books every letter has a box of its own
        const QRectF box = value.toRectF();
        if (box.center().y() > line.top() && box.center().y() < line.bottom()) line = line.united(box);
    }
    return atlas::bookmarks::estimateTypeSize(first.trimmed().toStdString(), line.height());
}

QList<int> ReaderViewport::pagesIn(const QString& range) const {
    static const QRegularExpression commas{QStringLiteral("[,;\\x{060C}\\x{061B}]")};
    static const QRegularExpression dash{QStringLiteral("\\s*[-\\x{2013}]\\s*")};
    QList<int> pages;
    for (const QString& part : range.split(commas)) {
        if (part.trimmed().isEmpty()) continue;
        int first = pageOfLabel(part); // a printed number may have a dash of its own
        int last = first;
        if (first < 1) {
            const QStringList ends = part.split(dash);
            if (ends.size() != 2) return {};
            first = pageOfLabel(ends[0]);
            last = ends[1].trimmed().isEmpty() ? pageCount() : pageOfLabel(ends[1]);
            if (first < 1 || last < first) return {};
        }
        pages << first << last;
    }
    return pages;
}

void ReaderViewport::scanHeadings(int maxLevels, const QStringList& beginWith, const QList<double>& sizes, bool matchCase) {
    if (!textWorker_ || !textReady_) {
        emit headingsReady({}, 0, false);
        return;
    }
    const quint64 id = ++headingScan_;
    QMetaObject::invokeMethod(textWorker_, [worker = textWorker_, id, maxLevels, beginWith, sizes, matchCase] { worker->scanHeadings(id, maxLevels, beginWith, sizes, matchCase); },
                              Qt::QueuedConnection);
}

void ReaderViewport::cancelHeadingScan() {
    ++headingScan_; // late answers are ignored
    if (!textWorker_) return;
    QMetaObject::invokeMethod(textWorker_, [worker = textWorker_] { worker->cancelScan(); }, Qt::QueuedConnection);
}

void ReaderViewport::fitVisible() {
    if (currentPage_ >= 1) fitVisibleOf(currentPage_ - 1);
}

void ReaderViewport::fitVisibleOf(int page, std::optional<QPointF> place) {
    if (!textWorker_) return;
    contentPlace_ = place;
    const quint64 id = ++contentBoxRequest_;
    QMetaObject::invokeMethod(textWorker_, [worker = textWorker_, id, page] { worker->contentBox(id, page); },
                              Qt::QueuedConnection);
}

int ReaderViewport::pageOfLabel(const QString& label) const {
    QString wanted = label.trimmed();
    if (wanted.isEmpty()) return 0;
    // Arabic and Urdu keyboards type their own digits.
    for (QChar& c : wanted) {
        if (c.unicode() > 0x7f && c.isDigit()) c = QLatin1Char(static_cast<char>('0' + c.digitValue()));
    }
    bool numeric = false;
    const int number = wanted.toInt(&numeric);
    // A printed label wins over the physical number when both exist ("12" may be page 20).
    const QStringList labels = pageLabels();
    for (int i = 0; i < labels.size(); ++i) {
        if (labels.at(i).compare(wanted, Qt::CaseInsensitive) == 0) return i + 1;
    }
    return numeric && number >= 1 && number <= pageCount() ? number : 0;
}

bool ReaderViewport::goToLabel(const QString& label) {
    const int page = pageOfLabel(label);
    if (page > 0) goToPage(page);
    return page > 0;
}

void ReaderViewport::toggleAutoScroll() {
    if (autoScrolls_) {
        stopAutoScroll();
        return;
    }
    autoScrolls_ = true;
    autoScrollSpeed_ = std::abs(autoScrollSpeed_); // forward, however it went the last time
    autoScrollTimer_.start(16);
    emit autoScrollChanged();
}

// The middle button: the page stands until the pointer leaves the place of the click.
void ReaderViewport::steerAutoScroll(QPointF from) {
    steerFrom_ = from;
    pointer_ = from;
    toggleAutoScroll();
    setCursor(Qt::SizeAllCursor);
}

void ReaderViewport::autoScroll() {
    qreal speed = autoScrollSpeed_;
    if (steerFrom_) {
        const auto pace = [](qreal away) { return std::abs(away) < kSteerRest ? 0.0 : std::copysign(std::min((std::abs(away) - kSteerRest) / 8, 60.0), away); };
        const QPointF away = pointer_ - *steerFrom_;
        if (contentWidth() > width()) scrollSideways(pace(away.x()));
        speed = pace(away.y());
        if (speed == 0) return;
    }
    const qreal before = contentY_;
    if (singlePageMode() && atRowEnd(speed > 0 ? 1 : -1)) {
        // A page that is all in view stays for as long as scrolling over it would take.
        turnPull_ += std::abs(speed);
        if (turnPull_ < height()) return;
    }
    turnPull_ = 0.0;
    scrollBy(speed);
    if (!steerFrom_ && qFuzzyCompare(1.0 + before, 1.0 + contentY_)) stopAutoScroll(); // reached the end
}

namespace {
constexpr double kSlowest = 0.4;
constexpr double kFaster = 1.55; // from one number key to the next
}

int ReaderViewport::autoScrollStep() const {
    return std::clamp(qRound(std::log(std::abs(autoScrollSpeed_) / kSlowest) / std::log(kFaster)), 0, 9);
}

// Foxit's keys: Up and Down or 0 to 9 for the speed, minus to turn round, Left and Right
// for the page, Space to pause. Any other key does what it always does.
bool ReaderViewport::autoScrollKey(const QKeyEvent* event) {
    if (event->modifiers() & ~Qt::KeypadModifier) return false;
    const auto setSpeed = [this](double speed) {
        if (std::exchange(steerFrom_, std::nullopt)) updateToolCursor(); // the keys have it now
        autoScrollSpeed_ = std::copysign(std::clamp(speed, 0.25, 40.0), autoScrollSpeed_);
        emit autoScrollChanged();
    };
    const double speed = std::abs(autoScrollSpeed_);
    const int digit = event->text().isEmpty() ? -1 : event->text().front().digitValue(); // Arabic and Urdu digits too
    if (digit >= 0) setSpeed(kSlowest * std::pow(kFaster, digit));
    else if (event->key() == Qt::Key_Down) setSpeed(speed * 1.4);
    else if (event->key() == Qt::Key_Up) setSpeed(speed / 1.4);
    else if (event->key() == Qt::Key_Minus) {
        autoScrollSpeed_ = -autoScrollSpeed_;
        setSpeed(speed);
    }
    else if (event->key() == Qt::Key_Left || event->key() == Qt::Key_Right) {
        if ((event->key() == Qt::Key_Right) != rightToLeft()) nextPage();
        else previousPage();
    } else if (event->key() == Qt::Key_Space) {
        if (autoScrollTimer_.isActive()) autoScrollTimer_.stop();
        else autoScrollTimer_.start(16);
        emit autoScrollChanged();
    } else return false;
    return true;
}

void ReaderViewport::stopAutoScroll() {
    if (!autoScrolls_) return;
    autoScrolls_ = false;
    steerFrom_.reset();
    autoScrollTimer_.stop();
    updateToolCursor();
    emit autoScrollChanged();
}

} // namespace atlas::app
