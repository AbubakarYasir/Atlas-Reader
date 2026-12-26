#pragma once

// Text, outline, links and search for one open document (N4.5), on its own
// background thread so long searches never delay page rendering or the UI.
// Opens the same in-memory bytes the renderer already read (implicitly shared,
// never written), so the file is never reopened or locked.

#include "core/reader/TextCaret.h"

#include <QBuffer>
#include <QByteArray>
#include <QObject>
#include <QList>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <chrono>
#include <compare>
#include <map>
#include <memory>
#include <unordered_map>
#include <vector>

class QPdfDocument;
class QPdfSelection;

namespace atlas::app {

struct BookFonts;

class PdfPlaces;
struct LoadedPdf;

// The outline as the reader and the bookmark overlay see it: one entry per
// item, depth first, with key, parentKey, position, title, page, fx/fy/hasPoint,
// zoom and action (what following it does, see PdfPlaces::actionOf). Used on open
// and by safe save to re-read a written file. `path` is where the bytes came from.
[[nodiscard]] QVariantList readOutline(const QPdfDocument& document, const QByteArray& sourceBytes, const QString& password = {},
                                       std::unique_ptr<PdfPlaces>* places = nullptr, const QString& path = {},
                                       BookFonts* fonts = nullptr);

// Letters of one page: a search result, or its part on that page.
struct HitSpot final {
    int page{};
    int start{};
    int length{};

    friend auto operator<=>(const HitSpot&, const HitSpot&) = default;
};

// The two ends of a selection, and the caret at its moving end.
struct TextCaret final {
    atlas::reader::TextSpot anchor;
    atlas::reader::TextSpot head;
    QRectF line;      // in points on head's page, without width; empty when there is no caret
    double goalX{-1};
    QString passed;   // what the last key went over, for screen readers
};

class DocumentTextWorker final : public QObject {
    Q_OBJECT

public:
    // A highlight or underline: its lines in points from the top left of the page.
    struct TextMark final {
        QString id;
        int page{};
        QList<QRectF> lines;
    };

    static constexpr int kMostHits = 20000; // as in a search through several books

    explicit DocumentTextWorker(std::shared_ptr<std::atomic<quint64>> latestSearch);
    ~DocumentTextWorker() override;

public slots:
    void open(const QByteArray& bytes, const QString& password, quint64 revision, const QString& path = {});
    void close();
    // Matches with Arabic/Urdu-aware normalization (core TextSearch), a few pages at a time,
    // up to kMostHits. A newer search id ends this one.
    void search(quint64 searchId, const QString& query, const atlas::reader::SearchOptions& options, int fromPage);
    // Finding the place of one hit takes longer than finding the hit, so only those needed are
    // asked for. They come a few at a time; a newer round ends the ones before it.
    void placeHits(quint64 round, const QList<atlas::app::HitSpot>& spots);
    // From where the reader began to where the pointer is, on the same page or another, whole
    // words or lines if asked. With an anchor the selection begins there instead.
    void select(quint64 requestId, int page, QPointF from, int headPage, QPointF to, atlas::reader::TextUnit unit = atlas::reader::TextUnit::letter,
                atlas::reader::TextSpot anchor = {});
    void selectPage(quint64 requestId, int page);
    // The words inside a box, line by line, with a tab between columns.
    void selectBox(quint64 requestId, int page, const QRectF& box);
    void placeCaret(quint64 requestId, int page, QPointF at);
    // A key moves the caret, and the selection with it when `extend` is on. A caret that
    // stands nowhere yet starts on the line nearest to `at`. goalX: where Up and Down aim, or -1.
    void moveCaret(quint64 requestId, atlas::reader::TextSpot anchor, atlas::reader::TextSpot head, atlas::reader::CaretMove move, bool extend, double goalX,
                   int page, QPointF at);
    // The lines of a page, to show that everything is selected.
    void pageLines(quint64 revision, int page);
    // The text of the whole book, a few pages at a time; a newer id or 0 ends it.
    void collectText(quint64 collectId);
    void readMarks(const QList<atlas::app::DocumentTextWorker::TextMark>& marks);
    void links(int page);
    void wordCount(quint64 requestId, int page, const QString& selection); // of the book, one page and the marked words
    // Bounding box of the page's visible content as fractions (Fit Visible).
    void contentBox(quint64 requestId, int page);
    // N5.3 Auto Create Bookmarks: reads every page's text lines in short
    // slices (other text work runs in between) and suggests headings.
    // The lines of the book are kept until cancelScan(), so asking again with other words is quick.
    void scanHeadings(quint64 scanId, int maxLevels, const QStringList& beginWith = {}, const QList<double>& sizes = {}, bool matchCase = false);
    void cancelScan();

signals:
    void info(quint64 revision, const QVariantList& outline, const QStringList& pageLabels, bool hasText, const QVariantMap& openingPlace);
    void textFound(quint64 revision); // later than info(): the first pages were scans
    // hits: {page, start, length and the words around it}; nextStart and nextLength too when it
    // goes on over the page. Where they stand is asked for with placeHits().
    void searchBatch(quint64 searchId, const QVariantList& hits, int pagesDone, int pageCount, bool finished);
    void hitsPlaced(quint64 round, const QList<atlas::app::HitSpot>& spots, const QList<QVariantList>& rects);
    // pages: [{page, rects}], in the order of the book.
    void selected(quint64 requestId, const QString& text, const QVariantList& pages, const atlas::app::TextCaret& caret);
    void pageLinesReady(quint64 revision, int page, const QVariantList& rects);
    void textCollected(quint64 collectId, const QString& text);
    void markedText(const QVariantMap& texts);
    // links: what PdfPlaces::actionOf gives, with `rects`, one for each line of the link.
    void pageLinks(quint64 revision, int page, const QVariantList& links);
    // {words, characters, withSpaces, lines} of the `book`, the `page` and the `selection`, if there is one.
    void wordCountReady(quint64 requestId, int pages, const QVariantMap& counts);
    void contentBoxReady(quint64 requestId, int page, const QRectF& fraction);
    void headingsProgress(quint64 scanId, int pagesDone, int pageCount);
    // [{title, page, fx, fy, level, size}] in reading order.
    void headingsReady(quint64 scanId, const QVariantList& headings, double bodySize, bool truncated);

private:
    [[nodiscard]] bool pageHasText(int page) const;
    [[nodiscard]] int letterAt(int page, QPointF at, bool nearest);
    [[nodiscard]] QVariantList addressRects(int page, const QUrl& url, const QRectF& start) const;
    [[nodiscard]] QRectF boxOf(int page, std::size_t start, std::size_t length) const;
    [[nodiscard]] atlas::reader::TextMatch rowAt(int page, std::size_t letter);
    void readBox(int page, const QRectF& box, QStringList& lines, QVariantList& rects);
    [[nodiscard]] const std::u16string& textOf(int page); // the last page asked for is kept
    [[nodiscard]] const std::vector<QRectF>& linesOf(int page); // kept for a good many pages
    [[nodiscard]] QVariantList bandsOf(int page, const QPdfSelection& part);
    [[nodiscard]] QVariantList bandsOf(int page, std::vector<QRectF> pieces);
    [[nodiscard]] atlas::reader::TextSpot spotAt(int page, QPointF at);
    [[nodiscard]] QRectF caretAt(atlas::reader::TextSpot spot);
    [[nodiscard]] atlas::reader::TextSpot movedCaret(atlas::reader::TextSpot from, atlas::reader::CaretMove move, double& goalX);
    void emitSelection(quint64 requestId, atlas::reader::TextSpot anchor, atlas::reader::TextSpot head, double goalX = -1, const QString& passed = {});
    [[nodiscard]] static bool closing();
    void searchSlice(quint64 searchId);
    void collectSlice(int fromPage);
    void lookForText(quint64 revision, int fromPage);
    void scanSlice();

    struct Search final {
        quint64 id{};
        std::u16string needle;
        atlas::reader::SearchOptions options;
        int from{};
        int step{}; // pages done
        int room{}; // for more hits
        int ahead{-1}; // the page whose text is in `text`, read for a phrase that goes on there
        QString text;
        QVariantList batch; // not told yet
        std::chrono::steady_clock::time_point told;
    };
    std::unique_ptr<Search> search_;
    struct HeadingScan;
    std::unique_ptr<HeadingScan> scan_;
    std::unique_ptr<HeadingScan> scanned_; // the last finished one
    std::shared_ptr<std::atomic<quint64>> latestSearch_;
    std::unique_ptr<LoadedPdf> source_;
    std::unique_ptr<PdfPlaces> places_;
    int textPage_{-1};
    // Asking the engine for one place reads the whole page again, so the last answers are kept.
    mutable std::map<std::pair<std::size_t, std::size_t>, QRectF> boxes_;
    mutable int boxesPage_{-1};
    std::unordered_map<int, std::vector<QRectF>> pageLines_;
    quint64 placing_{}; // the newest round
    std::u16string pageText_;
    quint64 collectId_{};
    QStringList collected_;
    QPdfDocument* document_{}; // the one in source_
    quint64 revision_{};
};

} // namespace atlas::app
