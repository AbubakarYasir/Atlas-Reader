#pragma once

// Atlas-owned virtualized page viewport (N4.2).
//
// The pure-C++ model (`ViewportLayout`, `planRenders`, `RenderScheduler`,
// `PageTextureCache`) decides geometry, render order, cancellation and memory;
// this item only executes those decisions with Qt PDF on a worker thread and
// draws the resulting textures in the Qt Quick scene graph. No PDF work runs on
// the GUI or render thread.

#include "app/annotations/AnnotationDocument.h"
#include "app/annotations/AnnotationPainter.h"
#include "app/reader/DocumentTextWorker.h"
#include "core/annotations/PagePaint.h"
#include "core/reader/RenderPlanner.h"
#include "core/reader/ViewHistory.h"
#include "core/reader/ViewportLayout.h"

#include <QColor>
#include <QElapsedTimer>
#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QQuickTextDocument>
#include <QSizeF>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QStringList>

#include <atomic>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class QSGTexture;

namespace atlas::app {

// Page images are repainted in square parts of this many pixels.
inline constexpr int inkTileSize = 256;
[[nodiscard]] inline int inkTileColumns(QSize pixels) { return (pixels.width() + inkTileSize - 1) / inkTileSize; }
[[nodiscard]] QRect inkTileRect(int tile, QSize pixels);

class DocumentTextWorker;
class PdfRenderWorker;
class ReaderController;
class RenderCancellation;

class ReaderViewport : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(atlas::app::ReaderController* controller READ controller WRITE setController NOTIFY
                   controllerChanged)
    Q_PROPERTY(qulonglong sessionId READ sessionId WRITE setSessionId NOTIFY sessionIdChanged)
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(qreal contentX READ contentX WRITE setContentX NOTIFY scrollChanged)
    Q_PROPERTY(qreal contentY READ contentY WRITE setContentY NOTIFY scrollChanged)
    Q_PROPERTY(qreal contentWidth READ contentWidth NOTIFY layoutChanged)
    Q_PROPERTY(qreal contentHeight READ contentHeight NOTIFY layoutChanged)
    Q_PROPERTY(qreal zoom READ zoom WRITE setZoom NOTIFY zoomChanged)
    Q_PROPERTY(FitMode fitMode READ fitMode WRITE setFitMode NOTIFY fitModeChanged)
    Q_PROPERTY(int currentPage READ currentPage NOTIFY currentPageChanged)
    // Another page or spread before or after the one shown.
    Q_PROPERTY(bool hasPreviousPage READ hasPreviousPage NOTIFY rowChanged)
    Q_PROPERTY(bool hasNextPage READ hasNextPage NOTIFY rowChanged)
    Q_PROPERTY(int pageCount READ pageCount NOTIFY layoutChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QString errorKey READ errorKey NOTIFY loadingChanged)
    Q_PROPERTY(qreal pageGap READ pageGap WRITE setPageGap NOTIFY pageDisplayChanged) // between pages, in logical pixels
    Q_PROPERTY(QVariantList ownColors READ ownColors WRITE setOwnColors NOTIFY ownColorsChanged) // [paper, ink] of reading colours 5
    Q_PROPERTY(int readingColors READ readingColors WRITE setReadingColors NOTIFY readingColorsChanged)
    Q_PROPERTY(int rotation READ rotation NOTIFY rotationChanged)
    Q_PROPERTY(int pageDisplay READ pageDisplay WRITE setPageDisplay NOTIFY pageDisplayChanged)
    Q_PROPERTY(bool coverPage READ coverPage WRITE setCoverPage NOTIFY pageDisplayChanged)
    Q_PROPERTY(bool rightToLeft READ rightToLeft WRITE setRightToLeft NOTIFY pageDisplayChanged)
    // N4.5: text, outline, search, selection, links and tools.
    Q_PROPERTY(QVariantList outline READ outline NOTIFY textInfoChanged)
    Q_PROPERTY(qulonglong documentRevision READ documentRevision NOTIFY documentRevisionChanged)
    Q_PROPERTY(bool currentPageFailed READ currentPageFailed NOTIFY currentPageFailedChanged)
    Q_PROPERTY(QStringList pageLabels READ pageLabels NOTIFY textInfoChanged)
    Q_PROPERTY(bool printedNumbers MEMBER printedNumbers_ WRITE setPrintedNumbers NOTIFY textInfoChanged) // off: pages are counted from 1
    Q_PROPERTY(QVariantMap openingPlace MEMBER openingPlace_ NOTIFY textInfoChanged) // where the book asks to be opened, or empty
    Q_PROPERTY(bool webAddresses MEMBER webAddresses_ NOTIFY webAddressesChanged) // addresses printed in the text are links
    Q_PROPERTY(bool hasText READ hasText NOTIFY hasTextChanged)
    Q_PROPERTY(bool textReady READ textReady NOTIFY textInfoChanged)
    Q_PROPERTY(int searchFlags READ searchFlags NOTIFY searchChanged)
    Q_PROPERTY(bool highlightAllHits MEMBER highlightAllHits_ WRITE setHighlightAllHits NOTIFY highlightAllHitsChanged)
    Q_PROPERTY(QVariantList searchHits READ searchHits NOTIFY searchChanged)
    // Found outside the page text (bookmarks, comments), and all of it for one list, these first.
    Q_PROPERTY(QVariantList searchExtras MEMBER searchExtras_ NOTIFY searchChanged)
    Q_PROPERTY(QVariantList searchResults READ searchResults NOTIFY searchChanged)
    Q_PROPERTY(bool searchFull READ searchFull NOTIFY searchChanged) // it ended at the most it takes
    Q_PROPERTY(QRectF covered MEMBER covered_) // by the Find bar: a result is not shown under it
    Q_PROPERTY(int searchIndex READ searchIndex NOTIFY searchChanged) // in searchHits
    Q_PROPERTY(bool searching READ searching NOTIFY searchChanged)
    Q_PROPERTY(qreal searchProgress READ searchProgress NOTIFY searchChanged)
    Q_PROPERTY(bool markingHits READ markingHits NOTIFY searchChanged)
    Q_PROPERTY(QString searchQuery READ searchQuery NOTIFY searchChanged)
    // The PDF allows copying text and pictures out of it (its own permission).
    Q_PROPERTY(bool glides MEMBER glides_) // the page moves on after a quick pull of the Hand
    // The Hand over words chooses them, as the Select tool does; beside them it pulls the page.
    // The picture of a tool that marks words. It stands beside the pointer, or all of them would look alike.
    Q_PROPERTY(QUrl toolPicture READ toolPicture WRITE setToolPicture NOTIFY toolPictureChanged)
    Q_PROPERTY(bool handSelectsText MEMBER handSelectsText_ WRITE setHandSelectsText NOTIFY handSelectsTextChanged)
    // Scroll lock: the wheel, the Hand, a finger and the keys leave the page where it is in that direction.
    Q_PROPERTY(bool lockSideways MEMBER lockSideways_ NOTIFY scrollLockChanged)
    Q_PROPERTY(bool lockUpDown MEMBER lockUpDown_ NOTIFY scrollLockChanged)
    Q_PROPERTY(bool copyAllowed MEMBER copyAllowed_ NOTIFY copyAllowedChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)
    // Text cursor: the arrow keys go through the text instead of moving the page (F7).
    Q_PROPERTY(bool caretMode READ caretMode WRITE setCaretMode NOTIFY caretModeChanged)
    Q_PROPERTY(int snapshotDpi MEMBER snapshotDpi_ NOTIFY snapshotDpiChanged)
    Q_PROPERTY(bool keepZoom MEMBER keepZoom_ NOTIFY keepZoomChanged) // following links and bookmarks leaves the zoom alone
    Q_PROPERTY(QString selectedText READ selectedText NOTIFY selectionChanged)
    Q_PROPERTY(int tool READ tool WRITE setTool NOTIFY toolChanged)
    // N6: this book's annotations, and how the drawing tools draw.
    Q_PROPERTY(atlas::app::AnnotationDocument* annotations READ annotations WRITE setAnnotations NOTIFY annotationsChanged)
    Q_PROPERTY(QColor inkColor MEMBER inkColor_ WRITE setInkColor NOTIFY inkStyleChanged)
    Q_PROPERTY(qreal inkWidth MEMBER inkWidth_ WRITE setInkWidth NOTIFY inkStyleChanged) // points
    // The rest of the tool's look: the keys of AnnotationStyle.h, as far as the tool has them.
    Q_PROPERTY(QVariantMap inkStyle MEMBER inkStyle_ NOTIFY inkStyleChanged)
    Q_PROPERTY(qreal inkOpacity MEMBER inkOpacity_ NOTIFY inkStyleChanged)
    Q_PROPERTY(qreal eraserSize MEMBER eraserSize_ WRITE setEraserSize NOTIFY inkStyleChanged) // points across
    Q_PROPERTY(bool eraserPartial MEMBER eraserPartial_ NOTIFY inkStyleChanged)
    Q_PROPERTY(int penButton MEMBER penButton_ NOTIFY inkStyleChanged)
    Q_PROPERTY(bool penPressure MEMBER penPressureOn_ NOTIFY inkStyleChanged)
    Q_PROPERTY(int pressureResponse MEMBER pressureResponse_ NOTIFY inkStyleChanged) // 0 soft, 1 medium, 2 hard
    Q_PROPERTY(bool steadyPen MEMBER steadyPen_ NOTIFY inkStyleChanged) // evens out a shaking hand
    Q_PROPERTY(int joinStrokesMs MEMBER joinStrokesMs_ NOTIFY inkStyleChanged)
    Q_PROPERTY(bool tidyShapes MEMBER tidyShapes_ NOTIFY inkStyleChanged) // the pencil held still makes a rough shape tidy
    Q_PROPERTY(bool keepTool MEMBER keepTool_ NOTIFY inkStyleChanged)
    Q_PROPERTY(bool wordsInNote MEMBER wordsInNote_ NOTIFY inkStyleChanged) // a new mark's note has the marked words
    Q_PROPERTY(bool inkChooses MEMBER inkChooses_ NOTIFY inkStyleChanged) // a click with the pencil on a drawing chooses it
    Q_PROPERTY(bool noteSigns MEMBER noteSigns_ WRITE setNoteSigns NOTIFY inkStyleChanged) // at marks and shapes with a note
    // The selected annotations' frame in item coordinates; empty when none is in view.
    Q_PROPERTY(QRectF selectionFrame READ selectionFrame NOTIFY selectionFrameChanged)
    Q_PROPERTY(bool selectionResizable READ selectionResizable NOTIFY selectionFrameChanged)
    Q_PROPERTY(bool selectionTurnable READ selectionTurnable NOTIFY selectionFrameChanged)
    Q_PROPERTY(qreal selectionTurn READ selectionTurn NOTIFY selectionFrameChanged) // degrees, of the only one selected
    Q_PROPERTY(bool selectionSizable READ selectionSizable NOTIFY selectionFrameChanged) // by numbers: a line too
    // The size on the page in points, and the one the others are lined up with, when there are several.
    Q_PROPERTY(QSizeF selectionSize READ selectionSize NOTIFY selectionFrameChanged)
    Q_PROPERTY(QRectF selectionLead READ selectionLead NOTIFY selectionFrameChanged)
    Q_PROPERTY(bool turning READ turning NOTIFY selectionFrameChanged) // the round handle is being dragged
    Q_PROPERTY(int turnedTo READ turnedTo NOTIFY selectionFrameChanged) // and how far, in degrees
    Q_PROPERTY(QVariantList selectionOutlines READ selectionOutlines NOTIFY selectionFrameChanged) // rectangles in the view
    Q_PROPERTY(QVariantList selectionGrips READ selectionGrips NOTIFY selectionFrameChanged) // points in the view
    Q_PROPERTY(QRectF textSelectionFrame READ textSelectionFrame NOTIFY selectionFrameChanged) // the selected text
    Q_PROPERTY(bool selectingText READ selectingText NOTIFY drawingChanged) // the text drag is still going on
    Q_PROPERTY(bool drawing READ drawing NOTIFY drawingChanged) // a pen, eraser or drag is down
    Q_PROPERTY(bool cornersDropped READ cornersDropped NOTIFY drawingChanged) // a shape was given up and can come back
    Q_PROPERTY(bool autoScrolling READ autoScrolling NOTIFY autoScrollChanged)
    Q_PROPERTY(bool autoScrollPaused READ autoScrollPaused NOTIFY autoScrollChanged)
    Q_PROPERTY(int autoScrollStep READ autoScrollStep NOTIFY autoScrollChanged) // 0 to 9, the key for this speed
    // Begun with the middle button: the page goes to where the pointer is from this place, faster further away.
    Q_PROPERTY(bool autoScrollSteered READ autoScrollSteered NOTIFY autoScrollChanged)
    Q_PROPERTY(QPointF autoScrollOrigin READ autoScrollOrigin NOTIFY autoScrollChanged)
    Q_PROPERTY(QString hoveredAnnotation READ hoveredAnnotation NOTIFY hoveredAnnotationChanged) // its ID, or ""
    Q_PROPERTY(QString focusedAnnotation MEMBER focusedAnnotation_ NOTIFY focusedAnnotationChanged) // the one Tab has reached, or ""
    // What the link does (PdfPlaces::actionOf); empty when there is none.
    Q_PROPERTY(QVariantMap hoveredLink READ hoveredLink NOTIFY hoveredLinkChanged)
    Q_PROPERTY(QRectF hoveredLinkPlace READ hoveredLinkPlace NOTIFY hoveredLinkChanged)
    // The link Tab has reached: an address, or "#12" for a page of this book.
    Q_PROPERTY(QVariantMap focusedLink READ focusedLink NOTIFY focusedLinkChanged)
    Q_PROPERTY(QRectF focusedLinkPlace READ focusedLinkPlace NOTIFY focusedLinkChanged)
    // Text of the current page for screen readers (C04); empty for image-only pages.
    Q_PROPERTY(QString pageText READ pageText NOTIFY pageTextChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY historyChanged)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY historyChanged)
    Q_PROPERTY(QColor pageColor READ pageColor WRITE setPageColor NOTIFY pageColorChanged)
    Q_PROPERTY(QColor pageShadowColor READ pageShadowColor WRITE setPageShadowColor NOTIFY
                   pageColorChanged)

public:
    enum class FitMode { None, Width, Page, Height };
    Q_ENUM(FitMode)

    explicit ReaderViewport(QQuickItem* parent = nullptr);
    ~ReaderViewport() override;

    [[nodiscard]] ReaderController* controller() const { return controller_; }
    void setController(ReaderController* controller);
    [[nodiscard]] qulonglong sessionId() const { return sessionId_; }
    void setSessionId(qulonglong sessionId);
    [[nodiscard]] bool active() const { return active_; }
    void setActive(bool active);

    [[nodiscard]] qreal contentX() const { return contentX_; }
    void setContentX(qreal value);
    [[nodiscard]] qreal contentY() const { return contentY_; }
    void setContentY(qreal value);
    [[nodiscard]] qreal contentWidth() const;
    [[nodiscard]] qreal contentHeight() const;
    [[nodiscard]] bool hasPreviousPage() const { return rowPlace_.first; }
    [[nodiscard]] bool hasNextPage() const { return rowPlace_.second; }
    [[nodiscard]] qreal zoom() const { return layout_.settings().zoom; }
    void setZoom(qreal zoom);
    [[nodiscard]] FitMode fitMode() const { return fitMode_; }
    void setFitMode(FitMode mode);
    [[nodiscard]] int currentPage() const { return currentPage_; }
    [[nodiscard]] int pageCount() const { return static_cast<int>(layout_.pageCount()); }
    [[nodiscard]] bool loading() const { return loading_; }
    [[nodiscard]] QString errorKey() const { return errorKey_; }
    [[nodiscard]] QColor pageColor() const { return pageColor_; }
    void setPageColor(const QColor& color);
    [[nodiscard]] QColor pageShadowColor() const { return pageShadowColor_; }
    void setPageShadowColor(const QColor& color);

    Q_INVOKABLE void goToPage(int oneBasedPage);
    // Where a book opens: nothing to go back to. `down` and `across` say which part, 0..1.
    Q_INVOKABLE void showPage(int oneBasedPage, qreal down = 0.0, qreal across = 0.0);
    Q_INVOKABLE QVariantMap placeInPage() const; // down, across: the same for the current page
    // The part of a page that is in view, in fractions of the page as shown; empty when none is.
    [[nodiscard]] Q_INVOKABLE QRectF partInView(int oneBasedPage) const;
    // Moves the view so that this point of the page is in its middle.
    Q_INVOKABLE void centreOn(int oneBasedPage, qreal across, qreal down);
    Q_INVOKABLE void zoomStep(int direction); // to the next of kZoomLevels
    // Two fingers: zoom around the point between them, then move with them.
    Q_INVOKABLE void pinch(qreal factor, qreal x, qreal y, qreal dx, qreal dy);
    Q_INVOKABLE void resetZoom();
    Q_INVOKABLE void scrollByPages(qreal screens);
    Q_INVOKABLE void reload();
    Q_INVOKABLE void nextPage();
    Q_INVOKABLE void previousPage();
    Q_INVOKABLE void firstPage();
    Q_INVOKABLE void lastPage();
    Q_INVOKABLE void actualSize();
    Q_INVOKABLE void rotateView(int quarterTurns);
    // Foxit Previous View / Next View (Alt+Left / Alt+Right).
    // Foxit Page Display: 0 Single Page, 1 Continuous, 2 Facing, 3 Continuous Facing.
    [[nodiscard]] int pageDisplay() const { return static_cast<int>(layout_.settings().display); }
    void setPageDisplay(int display);
    [[nodiscard]] bool coverPage() const { return layout_.settings().coverPage; }
    void setCoverPage(bool cover);
    // Reverse View: spreads read right to left (independent of the interface language).
    [[nodiscard]] bool rightToLeft() const { return layout_.settings().rightToLeft; }
    void setRightToLeft(bool rightToLeft);
    enum Tool {
        HandTool = 0,
        SelectTool = 1,
        SnapshotTool = 2,
        MarqueeTool = 3,
        SelectAnnotationTool = 4, // a frame around annotations
        LassoTool = 5,
        PencilTool = 6,
        MarkerTool = 7, // free-hand highlighter
        EraserTool = 8,
        HighlightTool = 9, // the four that follow the text
        UnderlineTool = 10,
        StrikeoutTool = 11,
        SquigglyTool = 12,
        AreaHighlightTool = 13,
        LineTool = 14,
        ArrowTool = 15,
        RectangleTool = 16,
        EllipseTool = 17,
        NoteTool = 18,
        TypewriterTool = 19,
        TextboxTool = 20,
        PolygonTool = 21, // these three: one click for every corner
        PolylineTool = 22,
        CloudTool = 23,
        CalloutTool = 24, // from what it points at to where the words go
        ArcTool = 25,     // a quarter of an oval
        ReplaceTextTool = 26, // words struck out, with a mark and a note for the new ones
        InsertTextTool = 27,  // the mark alone, where a click puts it
    };
    Q_ENUM(Tool)

    [[nodiscard]] QVariantList outline() const { return outline_; }
    [[nodiscard]] qulonglong documentRevision() const { return documentRevision_; }
    [[nodiscard]] bool currentPageFailed() const { return currentPage_ > 0 && failedPages_.contains(currentPage_ - 1); }
    [[nodiscard]] QStringList pageLabels() const { return printedNumbers_ ? pageLabels_ : QStringList{}; }
    void setPrintedNumbers(bool on);
    [[nodiscard]] bool hasText() const { return hasText_; }
    [[nodiscard]] bool textReady() const { return textReady_; }
    [[nodiscard]] int searchFlags() const { return searchFlags_; }
    void setHighlightAllHits(bool all);
    [[nodiscard]] QVariantList searchHits() const { return searchHits_; }
    [[nodiscard]] bool searchFull() const { return searchHits_.size() >= DocumentTextWorker::kMostHits; }
    [[nodiscard]] bool markingHits() const { return !markSpots_.empty(); }
    [[nodiscard]] QVariantList searchResults() const { return searchExtras_ + searchHits_; }
    [[nodiscard]] int searchIndex() const { return searchIndex_; }
    [[nodiscard]] bool searching() const { return searching_; }
    [[nodiscard]] qreal searchProgress() const { return searchProgress_; }
    [[nodiscard]] QString searchQuery() const { return searchQuery_; }
    [[nodiscard]] QString selectedText() const { return selectedText_; } // empty when the whole book is selected
    [[nodiscard]] bool hasSelection() const { return selectedAll_ || !selectedText_.isEmpty(); }
    [[nodiscard]] bool caretMode() const { return caretMode_; }
    void setCaretMode(bool on);
    [[nodiscard]] int tool() const { return tool_; }
    void setTool(int tool);
    [[nodiscard]] AnnotationDocument* annotations() const { return annotations_; }
    void setAnnotations(AnnotationDocument* annotations);
    void setInkColor(const QColor& color);
    void setInkWidth(qreal width);
    void setEraserSize(qreal size);
    void setNoteSigns(bool show);
    [[nodiscard]] QRectF selectionFrame() const;
    [[nodiscard]] bool selectionResizable() const;
    [[nodiscard]] bool selectionTurnable() const;
    [[nodiscard]] qreal selectionTurn() const;
    [[nodiscard]] bool selectionSizable() const;
    [[nodiscard]] QSizeF selectionSize() const;
    [[nodiscard]] QRectF selectionLead() const;
    [[nodiscard]] bool turning() const { return gesture_ == Gesture::turn && dragged_; }
    [[nodiscard]] int turnedTo() const { return turnedTo_; }
    // Gives words being typed the line spacing and the direction they will have on the page.
    Q_INVOKABLE void layTyped(QQuickTextDocument* typed, const QVariantMap& style) const;
    Q_INVOKABLE bool turnSelection(qreal degrees); // clockwise
    Q_INVOKABLE bool sizeSelection(qreal width, qreal height); // in points; its top left corner stays, if the page has room
    // What is drawn round the selected ones: each line of a mark on words, each one of several.
    [[nodiscard]] QVariantList selectionOutlines() const;
    // The points of the one selected that can be moved by themselves: a line's ends, a
    // polygon's corners, a callout's tip, the ends of a mark on words.
    [[nodiscard]] QVariantList selectionGrips() const;
    [[nodiscard]] QRectF textSelectionFrame() const;
    [[nodiscard]] bool selectingText() const { return selectingText_; }
    // Where an annotation is in the view, whether it is selected or not; empty when its page is not shown.
    Q_INVOKABLE QRectF frameOf(const QString& id) const;
    // A page's own frame in the view (zero-based).
    Q_INVOKABLE QRectF pageFrame(int page) const;
    // Search & Highlight: marks every match found so far, as one step. Returns how many.
    // leftOut: places in searchHits. Answered by searchHitsMarked, for many results after a while.
    Q_INVOKABLE void markSearchHits(const QVariantList& leftOut = {});
    [[nodiscard]] bool drawing() const { return gesture_ != Gesture::none; }
    // Marks the selected text; kind is a Tool from HighlightTool to SquigglyTool, or ReplaceTextTool.
    Q_INVOKABLE bool markSelection(int tool);
    // Where pasted words go: at this place, else under the pointer, else near the top of what
    // is shown. {page, fx, fy}.
    Q_INVOKABLE QVariantMap pasteSpot() const;
    Q_INVOKABLE QVariantMap pasteSpot(qreal x, qreal y) const;
    // Typed text at a place on a page, sized to fit what was typed.
    Q_INVOKABLE void addNote(int page, qreal fx, qreal fy); // a place on the page, 0 to 1
    Q_INVOKABLE QString addText(int page, qreal fx, qreal fy, const QString& text, qreal fontSize);
    // Words inside a box drawn with the tool's line. The box grows down when they need more room.
    Q_INVOKABLE QString addTextbox(int page, const QRectF& box, const QString& text, qreal fontSize);
    // The same with a pointer to `tip` (page fractions).
    Q_INVOKABLE QString addCallout(int page, const QRectF& box, const QPointF& tip, const QString& text, qreal fontSize);
    // New words for typed text, with its box made to fit again.
    Q_INVOKABLE bool retype(const QString& id, const QString& text, const QVariantMap& look = {});
    // fontSize, family, bold, italic, underline, strikeout, align of all selected typed text; one step.
    Q_INVOKABLE bool styleText(const QVariantMap& changes);
    Q_INVOKABLE bool undoCorner(); // takes back the last corner clicked; false when none is being drawn
    [[nodiscard]] Q_INVOKABLE bool cornersMakeShape() const; // there are enough of them
    Q_INVOKABLE void endCorners(bool keep);
    [[nodiscard]] bool cornersDropped() const { return !dropped_.empty(); }
    Q_INVOKABLE bool bringBackCorners(); // of the shape given up last; false when there is none
    Q_INVOKABLE bool pasteAt(qreal x, qreal y); // comments, with their middle at a place in the view
    // Where a point of a page (fractions) is in the view, and the size of a page point there.
    Q_INVOKABLE QRectF placeOf(int page, const QRectF& box) const; // of a part of the page, as shown now
    // The words under text marks, by annotation ID; answered once by markedTextReady.
    Q_INVOKABLE void requestMarkedText(const QStringList& ids);
    Q_INVOKABLE void selectAnnotation(const QString& id, bool show); // show: bring it into view
    // For the small picture of a page: 0 when the PDF already looks as it should, else a
    // number for what Atlas draws there. pagePictureChanged() says when to ask again.
    Q_INVOKABLE quint64 pagePicture(int page);
    Q_INVOKABLE QString annotationAt(qreal x, qreal y) const;
    [[nodiscard]] bool autoScrolling() const { return autoScrolls_; }
    [[nodiscard]] bool autoScrollPaused() const { return autoScrolls_ && !autoScrollTimer_.isActive(); }
    [[nodiscard]] int autoScrollStep() const;
    [[nodiscard]] bool autoScrollSteered() const { return steerFrom_.has_value(); }
    [[nodiscard]] QPointF autoScrollOrigin() const { return steerFrom_.value_or(QPointF{}); }
    void setHandSelectsText(bool on);
    [[nodiscard]] const QUrl& toolPicture() const { return toolPicture_; }
    void setToolPicture(const QUrl& picture);
    [[nodiscard]] QString hoveredAnnotation() const { return hoveredAnnotation_; }
    [[nodiscard]] QVariantMap hoveredLink() const { return hoveredLink_ ? hoveredLink_->link : QVariantMap{}; }
    [[nodiscard]] QRectF hoveredLinkPlace() const { return hoveredLink_ ? linkPlace(*hoveredLink_) : QRectF{}; }
    [[nodiscard]] QRectF focusedLinkPlace() const { return linkFocus_ ? linkPlace(*linkFocus_) : QRectF{}; }
    [[nodiscard]] QVariantMap focusedLink() const { return linkFocus_ ? linkFocus_->link : QVariantMap{}; }
    [[nodiscard]] QString pageText() const { return pageText_; }

    Q_INVOKABLE void find(const QString& query, int flags); // reader::searchOptions
    // While the words are still being typed: from the same page each time, and one step in the view history.
    Q_INVOKABLE void findTyped(const QString& query, int flags);
    // The nth result on a page, as chosen in the results of several books.
    Q_INVOKABLE void findAt(const QString& query, int flags, int page, int nth);
    Q_INVOKABLE void findNext();
    Q_INVOKABLE void findPrevious();
    Q_INVOKABLE void showSearchHit(int index);
    // Ends a search and keeps what it found.
    Q_INVOKABLE void stopSearch();
    // Where the result in turn is in this item; empty when it cannot be seen.
    Q_INVOKABLE [[nodiscard]] QRectF searchHitPlace() const;
    Q_INVOKABLE void clearSearch();
    // joined: the lines of a paragraph as one, words divided at a line's end as one.
    // Right after a drag the words may still be on their way: copying waits for them.
    Q_INVOKABLE void copySelection(bool joined = false);
    Q_INVOKABLE bool selecting() const; // then selectionSettled() follows
    Q_INVOKABLE void selectAll(); // the whole book; copying reads it in the background
    Q_INVOKABLE void selectAllOnPage();
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE bool escape();
    Q_INVOKABLE int pageNumberAt(qreal x, qreal y) const; // from 1; the current page beside the pages
    Q_INVOKABLE void requestWordCount();
    // N5.3 Auto Create Bookmarks: suggests headings from the whole book in the
    // background (headingsProgress, then headingsReady). A new scan or
    // cancelHeadingScan stops the previous one.
    // beginWith: words that begin a heading in this book, beside the ones Atlas knows.
    Q_INVOKABLE void scanHeadings(int maxLevels, const QStringList& beginWith = {}, const QList<double>& sizes = {}, bool matchCase = false);
    [[nodiscard]] Q_INVOKABLE double selectedTypeSize() const; // of the first selected line, in points; 0 without one
    // "1, 5-9, 12" as [first, last, first, last ...], pages counted from 1; empty when it cannot be read.
    [[nodiscard]] Q_INVOKABLE QList<int> pagesIn(const QString& range) const;
    [[nodiscard]] Q_INVOKABLE QList<int> visiblePages() const; // the first and the last, from 1
    Q_INVOKABLE void cancelHeadingScan();
    Q_INVOKABLE void fitVisible();
    void fitVisibleOf(int page, std::optional<QPointF> place = std::nullopt);
    Q_INVOKABLE bool goToLabel(const QString& label);
    Q_INVOKABLE void askForMenu(qreal x, qreal y); // of the comment there, or the page
    Q_INVOKABLE bool pageHasHits(int page) const { return hitsOn_.contains(page); } // zero-based
    Q_INVOKABLE int pageOfLabel(const QString& label) const; // from 1; 0 for none
    // A link's or bookmark's place: {page, fx, fy, hasTop, fit, zoom, box}. It sets the zoom too, unless keepZoom.
    Q_INVOKABLE void goToPlace(const QVariantMap& place);
    Q_INVOKABLE void openAt(const QVariantMap& place); // the same as the book opens: nothing to go back to
    // Where the reader is now, for "add a bookmark here": {page (zero-based),
    // fx, fy, zoom}. Empty when no document is shown.
    Q_INVOKABLE QVariantMap viewLocation() const;
    Q_INVOKABLE void toggleAutoScroll();
    Q_INVOKABLE void stopAutoScroll();
    Q_INVOKABLE void goBack();
    Q_INVOKABLE void goForward();
    // Page size in points with /Rotate and the view rotation applied; for thumbnails.
    Q_INVOKABLE void followLinkAt(qreal x, qreal y); // item coordinates; nothing when no link is there
    Q_INVOKABLE QSizeF pageSizePoints(int oneBasedPage) const;
    [[nodiscard]] bool canGoBack() const { return history_.canGoBack(); }
    [[nodiscard]] bool canGoForward() const { return history_.canGoForward(); }

    // 0 Paper, 1 Sepia, 2 Night, 3 High contrast. Rendering only; never written to the PDF.
    [[nodiscard]] qreal pageGap() const { return layout_.settings().pageGap; }
    void setPageGap(qreal gap);
    [[nodiscard]] QVariantList ownColors() const { return ownColors_; }
    void setOwnColors(const QVariantList& colors);
    [[nodiscard]] int readingColors() const { return readingColors_; }
    void setReadingColors(int colors);
    // As the page shows it in these reading colours.
    Q_INVOKABLE QColor shownColor(const QColor& color, int colors) const;
    [[nodiscard]] int rotation() const { return static_cast<int>(layout_.settings().viewRotation) * 90; }

signals:
    void documentRevisionChanged();
    void controllerChanged();
    void sessionIdChanged();
    void activeChanged();
    void scrollChanged();
    void layoutChanged();
    void zoomChanged();
    void fitModeChanged();
    void currentPageChanged();
    void loadingChanged();
    void pageColorChanged();
    void ownColorsChanged();
    void readingColorsChanged();
    void rotationChanged();
    void currentPageFailedChanged();
    void historyChanged();
    void pageDisplayChanged();
    void textInfoChanged();
    void hasTextChanged(); // also later than the rest, when the text begins far into the book
    void searchChanged();
    void selectionChanged();
    void selectionSettled();
    void toolChanged();
    void autoScrollChanged();
    void handSelectsTextChanged();
    void toolPictureChanged();
    void webAddressesChanged();
    void scrollLockChanged();
    void hoveredLinkChanged();
    void focusedLinkChanged();
    void pagePictureChanged(int page);
    void hoveredAnnotationChanged();
    void focusedAnnotationChanged();
    void pageTextChanged();
    // An external link was clicked; QML asks the reader before anything opens.
    void linkRequested(const QVariantMap& action); // a link that leads elsewhere than to a page
    void wordCountReady(int pages, const QVariantMap& counts);
    void headingsProgress(int pagesDone, int pageCount);
    void headingsReady(const QVariantList& headings, double bodySize, bool truncated);
    void snapshotCopied();
    void snapshotFailed();
    void snapshotDpiChanged();
    void copyRefused();
    void rowChanged();
    void copyAllowedChanged();
    void keepZoomChanged();
    void caretModeChanged();
    void highlightAllHitsChanged();
    void caretPassed(const QString& text); // what a key went over
    void bookCopying(int pages);
    void bookCopied(int pages);
    void searchHitsMarked(int count);
    void contextMenuRequested(qreal x, qreal y);
    void annotationsChanged();
    void inkStyleChanged();
    void selectionFrameChanged();
    void drawingChanged();
    // The reader wants to write in it: a new note, or a double-click.
    void noteRequested(const QString& id, bool again = false); // again: by a double click, which also closes an open one
    void commentMade(const QString& id); // drawn or marked by the reader just now
    void searchWrapped(bool toStart);
    void markedTextReady(const QVariantMap& texts);
    void typingRequested(int page, qreal fx, qreal fy, qreal x, qreal y);
    void textboxRequested(int page, const QRectF& box); // page fractions
    void calloutRequested(int page, const QRectF& box, const QPointF& tip);
    void annotationMenuRequested(const QString& id, qreal x, qreal y);
    void cornersMenuRequested(qreal x, qreal y); // a right click while a shape is clicked together

protected:
    QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;
    void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void hoverMoveEvent(QHoverEvent* event) override;
    void hoverLeaveEvent(QHoverEvent* event) override;
    void updatePolish() override;
    void mouseUngrabEvent() override;
    bool eventFilter(QObject* watched, QEvent* event) override; // pen pressure and eraser end
    void releaseResources() override;
    void itemChange(ItemChange change, const ItemChangeData& value) override;

private:
    enum class Gesture : std::uint8_t { none, stroke, erase, lasso, frame, shape, corners, move, resize, turn, grip, remark, pan };
    struct InkRaster final {
        QSize pixels;
        QImage base;                                               // the page under Atlas's drawing
        std::shared_ptr<const atlas::annotations::PagePaint> paint; // what its texture and tiles show
        bool stale{};                                              // the page under it changed: render again
        std::unordered_map<int, QImage> settled;                   // tiles without the stroke being drawn
        std::unordered_set<int> dirty;                             // tiles to paint before the next frame
    };
    [[nodiscard]] atlas::annotations::PageSize pageSize(std::size_t page) const;
    [[nodiscard]] PageRaster rasterFor(const atlas::reader::TextureKey& key, QSize pixels) const;
    [[nodiscard]] std::shared_ptr<const atlas::annotations::PagePaint> paintFor(int page);
    [[nodiscard]] atlas::annotations::Point toFraction(std::size_t page, QPointF itemPos) const;
    [[nodiscard]] QRectF toItem(std::size_t page, const atlas::annotations::Rect& area) const;
    void onAnnotationPages(const QSet<int>& pages);
    void redrawAnnotations();
    void markTiles(const atlas::reader::TextureKey& key, InkRaster& raster, const atlas::annotations::Rect& area, bool settledToo);
    void markDifference(const atlas::reader::TextureKey& key, InkRaster& raster,
                        const atlas::annotations::PagePaint& before, const atlas::annotations::PagePaint& after);
    void setLive(std::optional<atlas::annotations::Annotation> live);
    void markLive(const atlas::annotations::Rect& area);
    void dropRaster(const atlas::reader::TextureKey& key);
    [[nodiscard]] bool annotationPress(QMouseEvent* event);
    void annotationMove(QMouseEvent* event);
    void annotationRelease(QMouseEvent* event);
    void endGesture(bool keep);
    void setGesture(Gesture gesture);
    void tidyStroke();
    void addPoint(QPointF itemPos, qreal pressure, bool lifting = false);
    [[nodiscard]] atlas::annotations::Rect boxFor(std::size_t page, atlas::annotations::Rect box, const QString& text, double fontSize,
                                                  double inset, const atlas::annotations::TextLook& look) const;
    [[nodiscard]] atlas::annotations::Rect textBox(std::size_t page, atlas::annotations::Point corner, const QString& text,
                                                   double fontSize, const atlas::annotations::TextLook& look) const;
    void finishStroke();
    void finishShape();
    void finishSelecting(bool byLasso);
    void rubOver(QPointF itemPos);
    void updateShape(QPointF itemPos, Qt::KeyboardModifiers modifiers);
    void addCorner(QPointF itemPos, Qt::KeyboardModifiers modifiers);
    void updateCorners(QPointF itemPos, Qt::KeyboardModifiers modifiers); // the next corner follows the pointer
    void finishCorners();
    [[nodiscard]] atlas::annotations::Point cornerFor(QPointF itemPos, Qt::KeyboardModifiers modifiers) const;
    [[nodiscard]] QPointF itemPoint(std::size_t page, atlas::annotations::Point at) const;
    [[nodiscard]] const atlas::annotations::Annotation* onlySelected() const;
    [[nodiscard]] int gripAt(QPointF itemPos) const;
    [[nodiscard]] bool holdsWithTool() const;
    bool chooseWithTool(QPointF itemPos);
    [[nodiscard]] std::string ownKindAt(QPointF itemPos) const; // what a click with this drawing tool chooses, or ""
    [[nodiscard]] QRectF signPlace(const atlas::annotations::Annotation& annotation) const;
    [[nodiscard]] std::vector<std::pair<std::string, QRectF>> signs(std::size_t page) const; // topmost last
    [[nodiscard]] QString signAt(QPointF itemPos) const;
    void setFocusedAnnotation(const QString& id);
    void letGoOfSpace();
    void remarkTo(QPointF itemPos);
    void remarkWhenSelected();
    [[nodiscard]] atlas::annotations::TextEdit fitted(const atlas::annotations::Annotation& typed, const QString& text, double fontSize,
                                                      const atlas::annotations::TextLook& look) const;
    [[nodiscard]] atlas::annotations::Annotation styled(atlas::annotations::Kind kind, std::size_t page) const;
    [[nodiscard]] std::optional<atlas::annotations::Rect> selectionBounds(int* page = nullptr) const;
    [[nodiscard]] int handleAt(QPointF itemPos) const; // 0-7 clockwise from the top left, 8 turns, or -1
    [[nodiscard]] QPointF upright(QPointF itemPos, QPointF middle) const; // seen from a turned selection
    [[nodiscard]] int activeTool() const {
        if (spaceHeld_) return HandTool;
        if (penErasing_ || (penHeld_ && penButton_ == 1)) return EraserTool;
        return penHeld_ ? static_cast<int>(LassoTool) : tool_;
    }
    void updateToolCursor();
    void toolDone();
    void selectTo(QPointF itemPos);
    void beginSearch(const QString& query, int flags, int fromPage);
    bool showWantedHit();
    struct PageLink final {
        int page{};
        QVariantMap link;
        bool operator==(const PageLink&) const = default;
    };
    void followLink(const QVariantMap& link);
    bool focusNext(int step);
    void dropLinkFocus();
    [[nodiscard]] QRectF linkPlace(const PageLink& link) const;
    [[nodiscard]] bool works(const QVariantMap& link) const { return webAddresses_ || !link.contains(QStringLiteral("printed")); }
    static void appendPageShadow(QSGNode* root, const QRectF& page, const QColor& color);
    void askSelection(std::function<void(quint64)> ask);
    void selectUnit(std::size_t page, QPointF at, atlas::reader::TextUnit unit);
    void openMenuByKey();
    void markWhenSelected();
    void insertTextAt(QPointF itemPos);
    void insertWhenPlaced();
    void nudge(QPointF pixels);
    [[nodiscard]] bool needsRender(const atlas::reader::TextureKey& key) const;
    [[nodiscard]] std::vector<QSGTexture*> takeTextures(); // render thread, or none is running
    void ensureWorker();
    void stopWorker();
    static void letGo(std::unique_ptr<QThread> thread);
    void openDocument();
    void refreshDocument(quint64 revision);
    void onOpened(quint64 revision, int error, const QList<QSizeF>& pageSizes);
    void onRendered(quint64 ticket, quint64 revision, int page, const QImage& image, const QImage& base);
    void onRenderFailed(quint64 ticket, quint64 revision, int page);
    void dispatch(const atlas::reader::SchedulerActions& actions);
    void scheduleRender();
    void runSchedule();
    void sharpen(const atlas::reader::RenderPlan& plan);
    void applyFit();
    void fitPageFor(std::size_t page);               // Fit Page follows the page it shows
    void applyContentY(qreal value);
    void showRow(std::size_t row, qreal value);      // single-page modes: that row, scrolled inside its range
    void placeContentY(qreal value); // as setContentY, and the page asked for stays the current one
    void dragPage(qreal target, QPointF at);
    [[nodiscard]] bool atRowEnd(int direction) const;
    [[nodiscard]] double currentPageLine() const;
    void scrollToPage(std::size_t page, qreal value); // that page's row in single-page modes
    void revealPoint(std::size_t page, QPointF points);
    [[nodiscard]] qreal maxContentY() const;
    [[nodiscard]] QSizeF uprightPageSize(std::size_t page) const; // points, before the view rotation
    void relayout();
    void zoomAround(double zoom, QPointF anchor);
    void clampScroll();
    void updateCurrentPage();
    void jumpToIndex(std::size_t index);
    void showAcross(std::size_t index);
    [[nodiscard]] atlas::reader::ViewPosition currentPosition() const;
    void showPosition(const atlas::reader::ViewPosition& position);
    void recordJump();
    void ensureTextWorker();
    void stopTextWorker();
    void onTextInfo(quint64 revision, const QVariantList& outline, const QStringList& labels, bool hasText, const QVariantMap& openingPlace);
    void onSearchBatch(quint64 searchId, const QVariantList& hits, int pagesDone, int pageCount, bool finished);
    void onSelected(quint64 requestId, const QString& text, const QVariantList& pages, const atlas::app::TextCaret& caret);
    [[nodiscard]] bool caretKey(QKeyEvent* event);
    void moveCaret(atlas::reader::CaretMove move, bool extend);
    void runCaretMoves();
    void revealCaret();
    [[nodiscard]] QRectF caretPlace() const; // item coordinates; empty when none is shown
    void restartCaretBlink();
    void requestLines();
    [[nodiscard]] bool wordsAt(QPointF itemPos) const;
    // For the text tools, which take a page for words until its lines are known.
    [[nodiscard]] bool mayBeWords(QPointF itemPos) const;
    void updateHover(QPointF at, bool rested);
    void onPageLinks(quint64 revision, int page, const QVariantList& links);
    void requestVisibleLinks();
    void requestPageText();
    // Mapping between page points (with /Rotate) and content coordinates.
    [[nodiscard]] QRectF pointsToContent(std::size_t page, const QRectF& points) const;
    [[nodiscard]] QPointF contentToPoints(std::size_t page, QPointF content) const;
    [[nodiscard]] std::optional<std::size_t> pageAtContent(QPointF content) const;
    [[nodiscard]] QPointF toContent(QPointF itemPos) const;
    [[nodiscard]] std::optional<PageLink> linkAt(QPointF itemPos) const;
    void setHoveredLink(std::optional<PageLink> link);
    [[nodiscard]] std::vector<QRectF> linkPieces(const PageLink& link) const;
    void copyPicture(QRectF content);
    void finishMarquee(const QRectF& itemRect);
    void showArea(std::size_t page, const QRectF& points); // as large as the view takes
    void changeLayout(const std::function<void(atlas::reader::LayoutSettings&)>& edit);
    void scrollBy(qreal delta);  // user scrolling; turns the page in single-page modes
    void scrollSideways(qreal delta);
    void autoScroll();
    void steerAutoScroll(QPointF from);
    [[nodiscard]] bool singlePageMode() const;
    [[nodiscard]] std::optional<reader::PageRange> pagesShown() const;
    void startGlide();
    void glide();
    [[nodiscard]] std::pair<qreal, qreal> rowScrollRange(std::size_t row) const;
    void dropAllTextures();
    void dropParts();
    void queueTextureRelease(const std::vector<atlas::reader::TextureKey>& keys);
    [[nodiscard]] double devicePixelRatio() const;
    [[nodiscard]] double horizontalInset() const;

    QPointer<ReaderController> controller_;
    qulonglong sessionId_{};
    bool active_{};
    bool loading_{};
    QString errorKey_;
    QColor pageColor_{Qt::white};
    QVariantList ownColors_;
    int readingColors_{};
    QColor pageShadowColor_{0, 0, 0, 38};

    atlas::reader::ViewportLayout layout_;
    atlas::reader::ViewHistory history_;
    std::pair<bool, bool> rowPlace_{}; // a row before, a row after
    std::size_t singleRow_{}; // current row in single-page modes

    std::unique_ptr<QThread> textThread_;
    DocumentTextWorker* textWorker_{};
    std::shared_ptr<std::atomic<quint64>> latestSearch_;
    QVariantList outline_;
    QStringList pageLabels_;
    bool printedNumbers_{true};
    QVariantMap openingPlace_;
    bool hasText_{true};
    bool textReady_{};
    QString searchQuery_;
    int searchFlags_{};
    int typedFrom_{-1};                 // the page a search while typing began on
    std::pair<int, int> wantedHit_{-1, 0}; // page, nth
    bool highlightAllHits_{true};
    QVariantList searchHits_;
    QRectF covered_;
    void sortHits();
    std::unordered_map<int, std::vector<int>> hitsOn_; // page to places in searchHits_
    // A phrase can go on over the end of a page: then it has a second part there.
    [[nodiscard]] static HitSpot spotOf(const QVariantMap& hit, bool next = false);
    [[nodiscard]] QVariantList placeOf(const HitSpot& spot) const;
    std::map<HitSpot, QVariantList> hitPlaces_; // worked out for the pages in view, the hit in turn and those to mark
    std::set<HitSpot> hitsAsked_;
    quint64 hitRound_{};
    bool hitWaits_{}; // the hit in turn is brought into view when its place is known
    std::vector<HitSpot> markSpots_; // to highlight, when all their places are known
    atlas::annotations::Annotation markLook_;
    void forgetHits();
    void askHits(const std::vector<HitSpot>& spots);
    void requestHits();
    void onHitsPlaced(quint64 round, const QList<HitSpot>& spots, const QList<QVariantList>& rects);
    void bringHitIntoView();
    void finishMarking();
    QVariantList searchExtras_;
    int searchIndex_{-1};
    bool searching_{};
    qreal searchProgress_{};
    bool searchWantsFirstHit_{};
    int searchFromPage_{}; // zero-based page the search started on
    quint64 selectionRequest_{};
    quint64 sentSelection_{};       // the one the worker has; clearing makes it unwanted
    std::optional<bool> copyWaits_; // Copy was asked before the words came: joined or not
    struct SelectedLines final {
        int page{};
        QVariantList rects; // page points
        QString text;
    };
    std::vector<SelectedLines> selection_; // of the text, in the order of the book
    bool selectionBusy_{};                 // one request at a time; a fast drag keeps only its last
    std::function<void(quint64)> nextSelection_;
    QPointF pressPoints_;                  // where the drag began, on pressPage_
    QPointF dragPos_;
    QTimer edgeTimer_;                     // the page goes on while words are drawn past the edge
    // The page asked for by number, link or click. It stays the current page while
    // it is in view, also where the book has no more room to bring it to the top.
    std::optional<std::size_t> askedPage_;
    std::unordered_set<int> failedPages_; // zero-based: the PDF engine could not draw them
    qreal turnPull_{};            // how far a small wheel, touchpad or AutoScroll pushed past the page's end
    bool turnedNow_{};            // this drag or touchpad stroke has turned its page
    QElapsedTimer lastFineWheel_;
    QString selectedText_;
    TextCaret caret_;                   // its ends, and where the next key starts from
    bool caretMode_{};
    bool caretOn_{true};                // blinks
    QTimer caretTimer_;
    std::deque<std::pair<atlas::reader::CaretMove, bool>> caretMoves_; // keys still to do
    bool caretByKey_{};
    atlas::reader::TextUnit dragUnit_{atlas::reader::TextUnit::letter}; // after a double click whole words
    bool dragFromCaret_{};              // Shift was held: the old start stays
    bool boxSelecting_{};               // begun off the words, or with Alt
    int clicks_{};
    QElapsedTimer lastClick_;
    quint64 lastClickStamp_{}; // when Windows says it was
    bool selectedAll_{};
    std::unordered_map<int, std::vector<QRectF>> textAreas_; // lines of the text on the pages seen, in page points
    std::unordered_set<int> linesAsked_;
    quint64 collecting_{}; // the copy of the whole book being made, or 0
    quint64 copyRequest_{};
    bool copyJoined_{}; // how the whole book is copied
    bool copyAllowed_{true};
    bool handSelectsText_{};
    bool byHand_{};              // this press of the Hand chooses words
    QUrl toolPicture_;
    bool hovering_{};
    QTimer restTimer_; // the pointer has not moved for a moment, or the page under it has
    bool lockSideways_{};
    bool lockUpDown_{};
    bool glides_{true};
    QTimer glideTimer_;
    QPointF glide_;       // pixels in a millisecond
    QPointF glideAt_;     // where it left the page; elsewhere, something else moved it
    QElapsedTimer pullClock_;
    std::deque<std::pair<qint64, QPointF>> pull_; // the last places of the Hand
    bool keepZoom_{};
    int snapshotDpi_{300};
    quint64 pictureRequest_{};
    std::unordered_map<int, QVariantList> links_;
    std::unordered_map<int, bool> linksRequested_;
    bool webAddresses_{true};
    std::optional<PageLink> hoveredLink_;
    std::optional<PageLink> linkFocus_; // reached with Tab
    QString focusedAnnotation_;         // the same for a comment; it is chosen too
    int tool_{HandTool};
    bool pressed_{};
    bool dragged_{};
    int hoverKind_{-1}; // 0-7 a handle, 8 the one that turns, 9 an annotation, 10 a grip, 11 one the tool chooses, 12 a sign, 13 words to choose, 14 a chosen annotation that moves, -1 none of them
    bool spaceHeld_{};  // the Hand for as long as Space is down
    bool spaceUsed_{};  // and it has moved the page
    QPointF pressPos_;
    QPointF pressScroll_;
    std::optional<std::size_t> pressPage_;
    QRectF rubberBand_; // item coordinates, snapshot/marquee
    std::optional<std::pair<std::size_t, QRectF>> taken_; // the last snapshot, in points of this page, until the next click
    bool dropsTaken_{};                                   // this click only took its frame away
    QTimer autoScrollTimer_;
    QTimer pageTextTimer_;
    quint64 pageTextRequest_{};
    QString pageText_;
    qreal autoScrollSpeed_{1.5}; // logical px per tick (16 ms); below zero it goes back
    bool autoScrolls_{};         // also while it is paused
    std::optional<QPointF> steerFrom_;
    QPointF pointer_;            // where it was last seen over the page
    [[nodiscard]] bool autoScrollKey(const QKeyEvent* event);
    quint64 wordCountRequest_{};
    quint64 headingScan_{};
    quint64 contentBoxRequest_{};
    std::optional<QPointF> contentPlace_; // points on the page to show once it fits, from goToPlace
    FitMode fitMode_{FitMode::Width};
    qreal contentX_{};
    qreal contentY_{};
    int currentPage_{};
    quint64 documentRevision_{};
    quint64 opening_{};          // the opening documentRevision_ belongs to
    quint64 previousRevision_{}; // its pages stay on screen until the saved file's are drawn
    bool refreshing_{false};     // the saved file is being read
    bool awaitComments_{false};  // and its comments
    bool documentReady_{};
    bool scheduleQueued_{};
    QElapsedTimer lastZoom_;
    // What is seen of a page that is too large for one picture.
    struct PagePart final {
        quint64 ticket{};
        quint64 revision{};
        QSize whole; // the page, in pixels of the screen
        QRect area;  // of it
        int colors{};
        std::shared_ptr<const atlas::annotations::PagePaint> paint;
        QImage image; // until it is on the graphics card
        bool failed{}; // noted, or it would be asked for without end
    };
    std::unordered_map<int, PagePart> parts_;
    std::unordered_map<int, PagePart> partsAsked_;
    std::unordered_map<int, QSGTexture*> partTextures_; // like textures_
    quint64 partTicket_{1ULL << 63}; // apart from the tickets of whole pages
    QTimer zoomPause_;

    atlas::reader::RenderScheduler scheduler_{2};
    atlas::reader::PageTextureCache cache_;
    std::unordered_map<quint64, atlas::reader::TextureKey> ticketKeys_;

    // GUI thread -> render thread hand-off, touched only while the GUI thread
    // is blocked in the scene-graph sync phase (updatePaintNode).
    std::unordered_map<atlas::reader::TextureKey, QImage, atlas::reader::TextureKeyHash> uploads_;
    std::vector<atlas::reader::TextureKey> releases_;
    bool releaseAll_{};
    std::unordered_map<atlas::reader::TextureKey, QSGTexture*, atlas::reader::TextureKeyHash>
        textures_; // render thread only

    // N6 drawing. GUI thread, except the last three (hand-over like uploads_).
    QPointer<AnnotationDocument> annotations_;
    std::unordered_map<atlas::reader::TextureKey, InkRaster, atlas::reader::TextureKeyHash> rasters_;
    std::unordered_map<int, std::shared_ptr<const atlas::annotations::PagePaint>> paints_;
    std::unordered_map<int, std::pair<std::shared_ptr<const atlas::annotations::PagePaint>, quint64>> pictures_; // see pagePicture
    std::unordered_map<quint64, std::shared_ptr<const atlas::annotations::PagePaint>> ticketPaints_;
    std::optional<atlas::annotations::Annotation> live_; // being drawn, not in the document yet
    Gesture gesture_{Gesture::none};
    QColor inkColor_{229, 72, 77};
    qreal inkWidth_{1.5};
    QVariantMap inkStyle_;
    qreal inkOpacity_{1.0};
    qreal eraserSize_{12.0};
    bool eraserPartial_{true};
    int penButton_{};  // 0 right-click, 1 eraser, 2 lasso
    bool penHeld_{};   // that button is down, and it is not a right-click
    bool byFinger_{};  // the gesture going on was begun by a finger
    bool penPressureOn_{true};
    int pressureResponse_{1};
    bool steadyPen_{false};
    int joinStrokesMs_{2000};
    bool selectingText_{false};
    QString hoveredAnnotation_;
    bool keepTool_{false};
    bool wordsInNote_{false};
    bool inkChooses_{false};
    bool noteSigns_{true};
    bool tidyShapes_{false};
    bool tidied_{false};    // the stroke being drawn has become a shape
    QTimer holdTimer_;      // the pencil has not moved for a while
    QPointF heldAt_;
    std::size_t gesturePage_{};
    atlas::annotations::Point gestureStart_{};
    atlas::annotations::Rect gestureFrom_{};
    int gestureHandle_{-1};
    QPointF turnMiddle_;    // of the selection when a drag began
    qreal turnStart_{};     // where the pointer was round it, in degrees
    qreal turnBefore_{};    // how far the selection was turned
    int turnedTo_{};
    std::vector<atlas::annotations::Point> lasso_;
    std::vector<atlas::annotations::Point> corners_; // of the shape being clicked together
    std::vector<atlas::annotations::Point> dropped_; // of the one given up last, on gesturePage_
    void forgetCorners();
    std::string remarking_;  // the mark whose words are being chosen anew
    std::optional<std::size_t> straightFrom_; // Shift: the stroke is straight from this point on
    bool remarkPending_{};   // the drag is over and waits for the text under it
    std::string lastDrawing_; // the next stroke may join it
    QElapsedTimer sinceStroke_;
    qreal pen_{-1};           // pressure of the pen that is down, or -1
    bool penErasing_{};       // its eraser end, or its button
    QElapsedTimer sincePen_;  // for resting hands
    int markupPending_{-1};   // a markup tool waits for the text under the drag
    struct InsertSpot final {
        std::size_t page{};
        QPointF at; // in points
        bool words{false};
    };
    std::optional<InsertSpot> insertAt_; // Insert Text waits for the place between two letters
    bool selectionArrived_{};
    bool clickLetsGo_{}; // the press fell beside a selection
    std::string clicked_; // chosen by a click with a drawing tool in hand
    bool passedOver_{};   // the eraser went over something it does not rub out
    bool strokeJoins_{}; // begun soon enough after the last one
    QPointer<QQuickWindow> filtered_;
    std::unordered_map<atlas::reader::TextureKey, std::unordered_map<int, QImage>, atlas::reader::TextureKeyHash> tileUploads_;
    std::vector<atlas::reader::TextureKey> tileReleases_;
    std::unordered_map<atlas::reader::TextureKey, std::unordered_map<int, QSGTexture*>, atlas::reader::TextureKeyHash>
        tileTextures_; // render thread only

    QMetaObject::Connection invalidatedConnection_;
    std::unique_ptr<QThread> workerThread_;
    PdfRenderWorker* worker_{};
    std::shared_ptr<RenderCancellation> cancellation_;
};

} // namespace atlas::app
