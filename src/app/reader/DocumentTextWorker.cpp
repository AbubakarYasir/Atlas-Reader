#include "app/reader/DocumentTextWorker.h"
#include "app/reader/OutlineObjects.h"
#include "app/reader/PdfLinks.h"
#include "app/reader/SearchSnippet.h"

#include "core/bookmarks/BookmarkOverlay.h"
#include "core/bookmarks/HeadingDetector.h"
#include "core/reader/TextSearch.h"

#include <QImage>
#include "app/document/DocumentCapabilityCheck.h"
#include <QPdfBookmarkModel>
#include "app/document/QpdfJson.h"
#include "app/document/QpdfOutlineWriter.h"
#include "app/document/ReadingCopy.h"

#include <QHash>
#include <QTemporaryDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QPdfDocument>
#include <QPdfDocumentRenderOptions>
#include <QPdfSelection>
#include <QPolygonF>
#include <QRectF>
#include <QSet>
#include <QThread>
#include <QUrl>
#include <QVariantMap>

#if __has_include(<QtPdf/QPdfLinkModel>)
#include <QtPdf/QPdfLinkModel>
#define ATLAS_HAS_LINK_MODEL 1
#endif

#include <algorithm>
#include <cmath>
#include <chrono>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <utility>

namespace atlas::app {

using atlas::reader::CaretMove;
using atlas::reader::TextSpot;
using atlas::reader::TextUnit;

namespace {

std::u16string toU16(const QString& text) {
    return std::u16string{reinterpret_cast<const char16_t*>(text.utf16()), static_cast<std::size_t>(text.size())};
}

// The engine gives a box for every letter or word. Those that stand beside each other make a line;
// a gap much wider than the line is high divides two columns.
// `last` is what came last into the line.
bool goesOn(const QRectF& one, const QRectF& last, const QRectF& other) {
    const qreal low = std::min(one.height(), other.height());
    const qreal high = std::max(one.height(), other.height());
    const qreal shared = std::min(one.bottom(), other.bottom()) - std::max(one.top(), other.top());
    const qreal gap = std::max(one.left(), other.left()) - std::min(one.right(), other.right());
    if (gap >= 1.5 * high) return false;
    if (shared >= low / 2) return true;
    // A comma or a quotation mark at the end of what is there, not the first letters of the next line.
    const qreal step = std::max(last.left(), other.left()) - std::min(last.right(), other.right());
    return low < 0.6 * high && shared > -high / 4 && step < high;
}
// A vowel sign can come after the next word. It belongs to the line it stands in, and so
// does the word after it, which was compared with the sign only.
void joinLines(std::vector<QRectF>& lines) {
    for (std::size_t i = 0; i < lines.size(); ++i) {
        for (std::size_t j = i + 1; j < lines.size();) {
            const qreal shared = std::min(lines[i].bottom(), lines[j].bottom()) - std::max(lines[i].top(), lines[j].top());
            const qreal gap = std::max(lines[i].left(), lines[j].left()) - std::min(lines[i].right(), lines[j].right());
            const qreal low = std::min(lines[i].height(), lines[j].height());
            const qreal high = std::max(lines[i].height(), lines[j].height());
            if (gap < high && shared >= 0.6 * low && (lines[i] | lines[j]).height() <= 1.2 * high) {
                lines[i] |= lines[j];
                lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(j));
                j = i + 1;
            } else {
                ++j;
            }
        }
    }
}

std::vector<QRectF> piecesOf(const QPdfSelection& selection) {
    std::vector<QRectF> lines;
    QRectF last;
    qreal tallest = 0; // letter or word of the line; with signs above and below, the line is not much higher
    for (const QPolygonF& polygon : selection.bounds()) {
        const QRectF box = polygon.boundingRect();
        if (box.isEmpty()) continue;
        if (!lines.empty() && goesOn(lines.back(), last, box) && (lines.back() | box).height() <= 1.7 * std::max(tallest, box.height())) {
            lines.back() |= box;
            tallest = std::max(tallest, box.height());
        } else {
            lines.push_back(box);
            tallest = box.height();
        }
        last = box;
    }
    joinLines(lines);
    return lines;
}

// The boxes hug the letters. A line without a "g" or without a capital gets the room for them.
QRectF withRoom(QRectF line, std::u16string_view text) {
    if (std::ranges::any_of(text, [](char16_t c) { return c >= 0x370; })) return line; // other scripts reach both ways
    const auto has = [&](std::u16string_view letters) { return text.find_first_of(letters) != std::u16string_view::npos; };
    const bool high = has(u"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789bdfhklt()[]{}/|");
    if (!has(u"gjpqyQ()[]{}/|,;")) line.setBottom(line.bottom() + line.height() * (high ? 0.29 : 0.4));
    if (!high) line.setTop(line.top() - line.height() * 0.3);
    return line;
}

// Validate raw tree links before Qt constructs its eager bookmark model. Qt's
// model can loop indefinitely on a /Next cycle, before our traversal runs.
// qpdf only emits raw objects here: it is not asked to traverse outlines.
// `source` is the file the bytes came from. It is read again where it is, so that no
// second copy of a book is left on the disk; without it, or when it changed, a copy is made.
// `repaired`: a damaged file as qpdf understands it. Another reader can see other links in the
// damaged part than those looked at here, a circle too, so its bookmarks are read from this.
bool safeOutlineStructure(const QByteArray& bytes, const QString& source, const QString& password, QList<int>& rotations, QHash<QString, QVariantMap>& actions,
                          QHash<QString, bookmarks::TitleLook>& looks, QSet<QString>& unfolded,
                          std::unique_ptr<PdfPlaces>& places, QByteArray& repaired, QStringList* letterMaps) {
    const QString executable = QpdfInspector::locate();
    if (executable.isEmpty() || bytes.isEmpty()) return false;
    std::optional<QTemporaryDir> directory;
    QString path = source;
    if (path.isEmpty() || QFileInfo{path}.size() != bytes.size()) {
        directory.emplace();
        if (!directory->isValid()) return false;
        path = directory->filePath(QStringLiteral("outline-input.pdf"));
        QFile input{path};
        if (!input.open(QIODevice::WriteOnly) || input.write(bytes) != bytes.size() || !input.flush()) return false;
    }
    QProcess process;
    if (!qpdfjson::startQpdf(process, executable,
                             {QStringLiteral("--json=2"), QStringLiteral("--json-key=qpdf"), QStringLiteral("--json-key=pages")}, {path}, password))
        return false;
    OutlineObjects output;
    QElapsedTimer timer;
    timer.start();
    do {
        process.waitForFinished(25);
        output.add(process.readAllStandardOutput());
        (void)process.readAllStandardError();
        if (output.size() > 128 * 1024 * 1024 || timer.elapsed() > 60000 || QThread::currentThread()->isInterruptionRequested()) {
            process.kill();
            process.waitForFinished(2000);
            return false;
        }
    } while (process.state() != QProcess::NotRunning);
    if (process.exitStatus() != QProcess::NormalExit || (process.exitCode() != 0 && process.exitCode() != 3)) return false;
    const auto result = output.rest();
    const auto objects = output.objects();
    if (letterMaps) *letterMaps = output.letterMaps();
    if (result.isEmpty() || objects.isEmpty()) return false;
    const auto resolve = [&objects](const QJsonValue& ref) {
        return ref.isObject() ? ref.toObject() : objects.value("obj:" + ref.toString()).toObject().value("value").toObject();
    };
    const auto root = resolve(objects.value("trailer").toObject().value("value").toObject().value("/Root"));
    if (root.isEmpty()) return false;
    for (const auto& page : result.value("pages").toArray()) {
        auto dict = resolve(page.toObject().value("object"));
        QSet<QString> parents;
        for (int depth = 0; depth < 64 && !dict.contains("/Rotate"); ++depth) {
            const auto parent = dict.value("/Parent");
            if (!parent.isString() || parents.contains(parent.toString())) break;
            parents.insert(parent.toString());
            dict = resolve(parent);
        }
        const int rotate = ((dict.value("/Rotate").toInt() % 360) + 360) % 360;
        if (rotate % 90 != 0) return false;
        rotations.append(rotate);
    }
    const qpdfjson::Objects table{objects};
    places = std::make_unique<PdfPlaces>(table, root, result.value("pages").toArray());
    const auto outlineRef = root.value("/Outlines");
    if (outlineRef.isNull() || outlineRef.isUndefined()) return true;
    const auto outline = resolve(outlineRef);
    if (outline.isEmpty()) return true; // nothing in it: no bookmarks
    struct Link { QJsonValue ref; int depth; QString parent; int row; };
    constexpr int maxDepth = static_cast<int>(bookmarks::OverlayLimits::maxDepth);
    QList<Link> pending{{outline.value("/First"), 0, {}, 0}};
    QSet<QString> visited;
    while (!pending.isEmpty()) {
        const auto link = pending.takeLast();
        if (link.ref.isNull() || link.ref.isUndefined()) continue;
        if (!link.ref.isString() || link.depth >= maxDepth || visited.size() >= bookmarks::OverlayLimits::maxNodesPerDocument || visited.contains(link.ref.toString())) return false;
        visited.insert(link.ref.toString());
        const auto node = resolve(link.ref);
        if (node.isEmpty()) return false;
        const QString key = link.parent.isEmpty() ? QString::number(link.row) : link.parent + u'/' + QString::number(link.row);
        if (const auto action = places->actionOf(node); !action.isEmpty()) actions.insert(key, action);
        if (const auto look = titleLookOf(table, node); look != bookmarks::TitleLook{}) looks.insert(key, look);
        if (table.resolve(node.value("/Count")).toInt() > 0) unfolded.insert(key);
        pending.append({node.value("/Next"), link.depth, link.parent, link.row + 1});
        pending.append({node.value("/First"), link.depth + 1, key, 0});
    }
    if (process.exitCode() == 3 && !visited.isEmpty()) {
        auto whole = qpdfjson::runQpdfForBytes(executable, {QStringLiteral("--stream-data=preserve"), QStringLiteral("--object-streams=disable")},
                                               {path, QStringLiteral("-")}, password);
        if (!whole.readable() || whole.output.isEmpty()) return false;
        repaired = std::move(whole.output);
    }
    return true;
}

// Qt reports destination points before the target page's inherent /Rotate.
// QPdfDocument's size already includes that rotation; apply it exactly once.
QPointF rotatedDestination(const QPdfDocument& document, int page, QPointF point, const QList<int>& rotations) {
    if (page < 0 || page >= rotations.size()) return point;
    const QSizeF size = document.pagePointSize(page);
    switch (rotations[page]) {
    case 90: return {size.width() - point.y(), point.x()};
    case 180: return {size.width() - point.x(), size.height() - point.y()};
    case 270: return {point.y(), size.height() - point.x()};
    default: return point;
    }
}

// N5.3 also records, for the bookmark overlay: `key` (the entry's place in the
// outline tree, "0/3/1"), `position` among its siblings, and the destination
// as fractions of the unrotated page (`fx`, `fy`, `hasPoint`) plus `zoom`.
void collectOutline(const QPdfDocument& document, const QPdfBookmarkModel& model, const QModelIndex& parent,
                    int depth, const QString& parentKey, QVariantList& out, const QList<int>& rotations,
                    const QHash<QString, QVariantMap>& actions, const QHash<QString, bookmarks::TitleLook>& looks,
                    const QSet<QString>& unfolded) {
    const int rows = model.rowCount(parent);
    for (int row = 0; row < rows; ++row) {
        const QModelIndex index = model.index(row, 0, parent);
        const QString key = parentKey.isEmpty() ? QString::number(row) : parentKey + u'/' + QString::number(row);
        // Qt gives a page for a bookmark into another PDF too, as if it were in this one.
        const QVariantMap action = actions.value(key);
        const bool inBook = action.contains(QStringLiteral("fx"));
        const int page = !action.isEmpty() && !inBook ? -1 : model.data(index, static_cast<int>(QPdfBookmarkModel::Role::Page)).toInt();
        const QPointF location = rotatedDestination(document, page,
            model.data(index, static_cast<int>(QPdfBookmarkModel::Role::Location)).toPointF(), rotations);
        QVariantMap entry;
        entry.insert(QStringLiteral("title"), model.data(index, static_cast<int>(QPdfBookmarkModel::Role::Title)));
        entry.insert(QStringLiteral("level"), depth);
        entry.insert(QStringLiteral("page"), page);
        entry.insert(QStringLiteral("location"), location);
        entry.insert(QStringLiteral("children"), model.rowCount(index));
        entry.insert(QStringLiteral("key"), key);
        entry.insert(QStringLiteral("open"), unfolded.contains(key));
        entry.insert(QStringLiteral("parentKey"), parentKey);
        entry.insert(QStringLiteral("position"), row);
        entry.insert(QStringLiteral("zoom"), model.data(index, static_cast<int>(QPdfBookmarkModel::Role::Zoom)));
        // Only a point that lies on the page is a usable destination.
        const QSizeF size = page >= 0 && page < document.pageCount() ? document.pagePointSize(page) : QSizeF{};
        const bool hasPoint = size.width() > 0 && size.height() > 0 && std::isfinite(location.x()) &&
                              std::isfinite(location.y()) && location.x() >= 0 && location.y() > 0 &&
                              location.x() <= size.width() && location.y() <= size.height();
        // Qt drops a point of which only the height is written, as in a target that fits the width.
        const bool height = !hasPoint && inBook && action.value(QStringLiteral("page")).toInt() == page && action.value(QStringLiteral("hasTop")).toBool();
        entry.insert(QStringLiteral("hasPoint"), hasPoint || height);
        entry.insert(QStringLiteral("fx"), hasPoint ? location.x() / size.width() : height ? action.value(QStringLiteral("fx")).toDouble() : 0.0);
        entry.insert(QStringLiteral("fy"), hasPoint ? location.y() / size.height() : height ? action.value(QStringLiteral("fy")).toDouble() : 0.0);
        if (!action.isEmpty()) entry.insert(QStringLiteral("action"), action);
        if (const auto look = looks.find(key); look != looks.end()) {
            entry.insert(QStringLiteral("color"), look->color);
            entry.insert(QStringLiteral("bold"), look->bold);
            entry.insert(QStringLiteral("italic"), look->italic);
        }
        out.push_back(entry);
        if (depth < static_cast<int>(bookmarks::OverlayLimits::maxDepth)) collectOutline(document, model, index, depth + 1, key, out, rotations, actions, looks, unfolded); // flat, depth-first
    }
}

// One page's text lines with their boxes (points, y down). Fast path: the
// page's text boxes, grouped into rows, line up one-to-one with its non-empty
// text lines; otherwise each line is measured on its own.
void collectLines(QPdfDocument& document, int page, std::vector<atlas::bookmarks::TextLine>& out) {
    const QSizeF size = document.pagePointSize(page);
    if (size.isEmpty()) return;
    const QPdfSelection all = document.getAllText(page);
    const QString text = all.text();
    struct Span final { int start; int length; };
    std::vector<Span> spans;
    for (int i = 0, start = 0; i <= text.size(); ++i) {
        if (i == text.size() || text[i] == u'\n' || text[i] == u'\r') {
            const QString piece = text.mid(start, i - start);
            if (!piece.trimmed().isEmpty()) spans.push_back({start, i - start});
            start = i + 1;
        }
    }
    if (spans.empty()) return;
    std::vector<QRectF> rows;
    for (const QPolygonF& polygon : all.bounds()) {
        const QRectF r = polygon.boundingRect();
        if (r.isEmpty()) continue;
        if (!rows.empty()) {
            QRectF& last = rows.back();
            const double overlap = std::min(last.bottom(), r.bottom()) - std::max(last.top(), r.top());
            if (overlap > 0.5 * std::min(last.height(), r.height())) {
                last = last.united(r);
                continue;
            }
        }
        rows.push_back(r);
    }
    const bool aligned = rows.size() == spans.size();
    for (std::size_t i = 0; i < spans.size(); ++i) {
        QRectF box;
        if (aligned) {
            box = rows[i];
        } else {
            for (const QPolygonF& polygon : document.getSelectionAtIndex(page, spans[i].start, spans[i].length).bounds())
                box = box.united(polygon.boundingRect());
        }
        if (box.isEmpty()) continue;
        const QString line = displayText(text.mid(spans[i].start, spans[i].length));
        if (line.isEmpty()) continue;
        atlas::bookmarks::TextLine entry;
        entry.page = page;
        entry.text = line.toStdString();
        entry.top = box.top();
        entry.left = box.left();
        entry.width = box.width();
        entry.height = box.height();
        entry.pageWidth = size.width();
        entry.pageHeight = size.height();
        out.push_back(std::move(entry));
    }
}

} // namespace

struct DocumentTextWorker::HeadingScan final {
    quint64 id{};
    int maxLevels{3};
    std::vector<std::string> beginWith;
    std::vector<double> sizes;
    bool matchCase{};
    int nextPage{};
    std::vector<atlas::bookmarks::TextLine> lines;
    std::chrono::steady_clock::time_point lastProgress{};
};

void DocumentTextWorker::scanHeadings(quint64 scanId, int maxLevels, const QStringList& beginWith, const QList<double>& sizes, bool matchCase) {
    if (!document_) {
        emit headingsReady(scanId, {}, 0, false);
        return;
    }
    // What was read before goes on from where it was.
    if (!scan_) scan_ = scanned_ ? std::move(scanned_) : std::make_unique<HeadingScan>();
    scanned_.reset();
    scan_->id = scanId;
    scan_->beginWith.clear();
    scan_->sizes.assign(sizes.cbegin(), sizes.cend());
    scan_->maxLevels = maxLevels;
    scan_->matchCase = matchCase;
    for (const QString& word : beginWith) scan_->beginWith.push_back(word.toStdString());
    scanSlice();
}

void DocumentTextWorker::cancelScan() {
    scan_.reset();
    scanned_.reset();
}

// The title with nothing but its letters, numbers and spaces.
static QString plainTitle(const QString& title) {
    QString out;
    for (const char32_t c : title.toStdU32String()) {
        if (QChar::isLetterOrNumber(c) || QChar::isMark(c) || QChar::isSpace(c)) out += QString::fromUcs4(&c, 1);
        else out += u' ';
    }
    out = out.simplified();
    return out.isEmpty() ? title : out;
}

void DocumentTextWorker::scanSlice() {
    if (!scan_ || !document_) return;
    const int count = document_->pageCount();
    const auto sliceStart = std::chrono::steady_clock::now();
    while (scan_->nextPage < count && std::chrono::steady_clock::now() - sliceStart < std::chrono::milliseconds{40}) {
        collectLines(*document_, scan_->nextPage++, scan_->lines);
    }
    const auto now = std::chrono::steady_clock::now();
    if (scan_->nextPage < count) {
        if (now - scan_->lastProgress > std::chrono::milliseconds{100}) {
            scan_->lastProgress = now;
            emit headingsProgress(scan_->id, scan_->nextPage, count);
        }
        // Let queued selection, link and search requests run, then go on.
        QMetaObject::invokeMethod(this, &DocumentTextWorker::scanSlice, Qt::QueuedConnection);
        return;
    }
    atlas::bookmarks::HeadingOptions options;
    options.maxLevels = scan_->maxLevels;
    options.beginWith = scan_->beginWith;
    options.matchCase = scan_->matchCase;
    options.sizes = scan_->sizes;
    const auto result = atlas::bookmarks::detectHeadings(scan_->lines, options);
    QVariantList headings;
    headings.reserve(static_cast<qsizetype>(result.headings.size()));
    for (const auto& heading : result.headings) {
        QVariantMap entry;
        const QString title = QString::fromStdString(heading.title);
        entry.insert(QStringLiteral("title"), title);
        entry.insert(QStringLiteral("plain"), plainTitle(title));
        entry.insert(QStringLiteral("page"), heading.page);
        entry.insert(QStringLiteral("fx"), heading.fx);
        entry.insert(QStringLiteral("fy"), heading.fy);
        entry.insert(QStringLiteral("level"), heading.level);
        entry.insert(QStringLiteral("size"), heading.size);
        headings.push_back(entry);
    }
    const auto id = scan_->id;
    scanned_ = std::move(scan_);
    emit headingsProgress(id, count, count);
    emit headingsReady(id, headings, result.bodySize, result.truncated);
}

QVariantList readOutline(const QPdfDocument& document, const QByteArray& sourceBytes, const QString& password, std::unique_ptr<PdfPlaces>* placesOut,
                         const QString& path, QStringList* letterMaps) {
    QList<int> rotations;
    QHash<QString, QVariantMap> actions;
    QHash<QString, bookmarks::TitleLook> looks;
    QSet<QString> unfolded; // bookmarks the file shows with what is under them
    std::unique_ptr<PdfPlaces> places;
    QByteArray repaired;
    const bool safe = safeOutlineStructure(sourceBytes, path, password, rotations, actions, looks, unfolded, places, repaired, letterMaps);
    if (placesOut) *placesOut = std::move(places);
    if (!safe || rotations.size() != document.pageCount())
        return {QVariantMap{{QStringLiteral("outlineUnsupported"), true}}};
    QVariantList outline;
    QBuffer bytes{&repaired};
    QPdfDocument whole;
    if (!repaired.isEmpty()) {
        whole.setPassword(password);
        if (bytes.open(QIODevice::ReadOnly)) whole.load(&bytes);
        if (whole.status() != QPdfDocument::Status::Ready || whole.pageCount() != document.pageCount())
            return {QVariantMap{{QStringLiteral("outlineUnsupported"), true}}};
    }
    QPdfBookmarkModel model;
    model.setDocument(repaired.isEmpty() ? const_cast<QPdfDocument*>(&document) : &whole);
    collectOutline(document, model, {}, 0, {}, outline, rotations, actions, looks, unfolded);
    return outline;
}

DocumentTextWorker::DocumentTextWorker(std::shared_ptr<std::atomic<quint64>> latestSearch)
    : latestSearch_{std::move(latestSearch)} {}

DocumentTextWorker::~DocumentTextWorker() { close(); }

void DocumentTextWorker::close() {
    cancelScan();
    document_ = nullptr;
    source_.reset();
    places_.reset();
    textPage_ = -1;
    boxesPage_ = -1;
    pageLines_.clear();
    pageText_.clear();
    collectId_ = 0;
    collected_.clear();
}

void DocumentTextWorker::open(const QByteArray& bytes, const QString& password, quint64 revision, const QString& path) {
    close();
    revision_ = revision;
    source_ = loadPdf(bytes, password); // shared with the renderer; read-only
    if (!source_) {
        // The pages may still be shown: whoever waits for the text and the bookmarks is told there are none.
        emit info(revision, {QVariantMap{{QStringLiteral("outlineUnsupported"), true}}}, {}, false, {});
        return;
    }

    document_ = &source_->document;
    QStringList maps;
    const QVariantList outline = readOutline(*document_, bytes, password, &places_, path, &maps);
    const int count = document_->pageCount();
    QStringList labels;
    labels.reserve(count);
    // Newer Qt returns an empty label when the PDF defines none; use the page number then.
    for (int page = 0; page < count; ++page) {
        const QString label = document_->pageLabel(page).trimmed();
        labels.push_back(label.isEmpty() ? QString::number(page + 1) : label);
    }
    // Scanned front pages say nothing about the rest: the first pages answer at
    // once for most books, and only when they have no text are the others read,
    // a few at a time so other text work is not held up.
    bool hasText = false;
    const int first = std::min(count, 12);
    for (int page = 0; page < first && !hasText; ++page) hasText = pageHasText(page);
    emit info(revision_, outline, labels, hasText, places_ ? places_->openingPlace() : QVariantMap{});
    // The bookmarks did not have to wait for this; selecting and searching do.
    constexpr qsizetype mostToCopy = 256 * 1024 * 1024;
    if (bytes.size() <= mostToCopy && QFileInfo{path}.size() == bytes.size()) {
        if (auto copy = readingCopy(*document_, path, password, maps)) {
            document_ = &copy->document;
            source_ = std::move(copy);
        }
    }
    if (!hasText && first < count) lookForText(revision_, first);
}

bool DocumentTextWorker::pageHasText(int page) const {
    return !document_->getAllText(page).text().trimmed().isEmpty();
}

void DocumentTextWorker::lookForText(quint64 revision, int fromPage) {
    if (!document_ || revision != revision_) return;
    const int stop = std::min(document_->pageCount(), fromPage + 8);
    for (int page = fromPage; page < stop; ++page) {
        if (closing()) return;
        if (!pageHasText(page)) continue;
        emit textFound(revision);
        return;
    }
    if (stop < document_->pageCount())
        QMetaObject::invokeMethod(this, [this, revision, stop] { lookForText(revision, stop); }, Qt::QueuedConnection);
}

void DocumentTextWorker::search(quint64 searchId, const QString& query, const atlas::reader::SearchOptions& options, int fromPage) {
    if (!document_ || query.trimmed().isEmpty()) {
        emit searchBatch(searchId, {}, 0, document_ ? document_->pageCount() : 0, true);
        return;
    }
    search_ = std::make_unique<Search>(Search{searchId, toU16(query.trimmed()), options, std::max(0, fromPage), 0, kMostHits, -1, {}, {}, std::chrono::steady_clock::now()});
    searchSlice(searchId);
}

void DocumentTextWorker::searchSlice(quint64 searchId) {
    if (!search_ || search_->id != searchId) return;
    if (!document_) {
        search_.reset();
        emit searchBatch(searchId, {}, 0, 0, true);
        return;
    }
    const int count = document_->pageCount();
    const auto started = std::chrono::steady_clock::now();
    while (search_->step < count && search_->room > 0 && std::chrono::steady_clock::now() - started < std::chrono::milliseconds{40}) {
        const int page = (std::min(search_->from, count - 1) + search_->step) % count;
        const QString text = search_->ahead == page ? std::exchange(search_->text, {}) : document_->getAllText(page).text();
        const std::u16string words = toU16(text);
        for (const auto& match : atlas::reader::findMatches(words, search_->needle, search_->options)) {
            if (latestSearch_->load() != searchId || closing()) { // superseded
                search_.reset();
                return;
            }
            QVariantMap entry = snippetMap(text, static_cast<qsizetype>(match.start), static_cast<qsizetype>(match.length));
            entry.insert(QStringLiteral("page"), page);
            entry.insert(QStringLiteral("start"), static_cast<int>(match.start));
            entry.insert(QStringLiteral("length"), static_cast<int>(match.length));
            search_->batch.push_back(entry);
            if (--search_->room == 0) break;
        }
        if (page + 1 < count && search_->room > 0) {
            search_->ahead = page + 1;
            search_->text = document_->getAllText(page + 1).text();
            for (const auto& over : atlas::reader::findOverPages(words, toU16(search_->text), search_->needle, search_->options)) {
                QVariantMap entry = snippetOver(text, over.onFirst, search_->text, over.onNext);
                entry.insert(QStringLiteral("page"), page);
                entry.insert(QStringLiteral("start"), static_cast<int>(over.onFirst.start));
                entry.insert(QStringLiteral("length"), static_cast<int>(over.onFirst.length));
                entry.insert(QStringLiteral("nextStart"), static_cast<int>(over.onNext.start));
                entry.insert(QStringLiteral("nextLength"), static_cast<int>(over.onNext.length));
                search_->batch.push_back(entry);
                if (--search_->room == 0) break;
            }
        }
        ++search_->step;
    }
    if (latestSearch_->load() != searchId) {
        search_.reset();
        return;
    }
    if (search_->step >= count || search_->room == 0) {
        const QVariantList last = std::exchange(search_->batch, {});
        search_.reset();
        emit searchBatch(searchId, last, count, count, true);
        return;
    }
    if (const auto now = std::chrono::steady_clock::now(); now - search_->told > std::chrono::milliseconds{120} || search_->batch.size() > 200) {
        search_->told = now;
        emit searchBatch(searchId, std::exchange(search_->batch, {}), search_->step, count, false);
    }
    // Links, selection and the page's text asked for meanwhile go first.
    QMetaObject::invokeMethod(this, [this, searchId] { searchSlice(searchId); }, Qt::QueuedConnection);
}

void DocumentTextWorker::placeHits(quint64 round, const QList<HitSpot>& spots) {
    if (round < placing_ || closing()) return;
    placing_ = round;
    if (spots.isEmpty()) return;
    QList<QVariantList> rects;
    const auto started = std::chrono::steady_clock::now();
    while (rects.size() < spots.size() && (rects.isEmpty() || std::chrono::steady_clock::now() - started < std::chrono::milliseconds{40})) {
        const HitSpot& spot = spots.at(rects.size());
        rects << (document_ && spot.page < document_->pageCount() ? bandsOf(spot.page, document_->getSelectionAtIndex(spot.page, spot.start, spot.length))
                                                                  : QVariantList{});
    }
    emit hitsPlaced(round, spots.first(rects.size()), rects);
    if (const auto left = spots.sliced(rects.size()); !left.isEmpty())
        QMetaObject::invokeMethod(this, [this, round, left] { placeHits(round, left); }, Qt::QueuedConnection);
}

// The tab is closing: what is under way is of no use any more.
bool DocumentTextWorker::closing() { return QThread::currentThread()->isInterruptionRequested(); }

// The letter at a point, or with `nearest` the one closest to it; -1 when there is none.
int DocumentTextWorker::letterAt(int page, QPointF at, bool nearest) {
    const auto closest = [&](QPointF point, int first, int last) {
        int letter = -1;
        qreal least = std::numeric_limits<qreal>::max();
        for (int i = first; i <= last; ++i) {
            const QRectF box = boxOf(page, static_cast<std::size_t>(i), 1);
            if (box.isEmpty()) continue;
            const qreal away = std::max({box.left() - point.x(), point.x() - box.right(), 0.0});
            if (away < least) { least = away; letter = i; }
        }
        return letter;
    };
    // The engine finds letters only for two points on different ones: look to both sides, then to one.
    const auto quick = [&](QPointF point) {
        for (const qreal reach : {2.0, 6.0, 12.0, 24.0}) {
            for (const auto& [left, right] : {std::pair{reach, reach}, std::pair{0.0, reach}, std::pair{reach, 0.0}}) {
                const QPdfSelection found = document_->getSelection(page, point - QPointF{left, 0}, point + QPointF{right, 0});
                if (!found.isValid() || found.text().isEmpty()) continue;
                if (const int letter = closest(point, found.startIndex(), found.endIndex()); letter >= 0) return letter;
            }
        }
        return -1;
    };
    if (const int letter = quick(at); letter >= 0) return letter;
    std::optional<QPointF> place;
    qreal least = std::numeric_limits<qreal>::max();
    for (const QPolygonF& line : document_->getAllText(page).bounds()) {
        const QRectF box = line.boundingRect();
        if (box.width() < 0.5 || box.height() < 2) continue;
        const qreal in = std::min(1.0, box.width() / 2);
        const QPointF inside{std::clamp(at.x(), box.left() + in, box.right() - in), std::clamp(at.y(), box.top() + 1, box.bottom() - 1)};
        const qreal away = std::hypot(inside.x() - at.x(), inside.y() - at.y());
        if (away < least) { least = away; place = inside; }
    }
    if (!place || (!nearest && least > 1.5)) return -1;
    if (const int letter = quick(*place); letter >= 0) return letter;
    // A line of one letter, such as a page number.
    const auto& text = textOf(page);
    for (std::size_t start = 0; start < text.size();) {
        const auto line = atlas::reader::lineAt(text, start);
        if (line.length > 0 && boxOf(page, line.start, line.length).adjusted(-1, -1, 1, 1).contains(*place))
            return closest(*place, static_cast<int>(line.start), static_cast<int>(line.start + line.length) - 1);
        start = line.start + line.length + 1;
    }
    return -1;
}

const std::u16string& DocumentTextWorker::textOf(int page) {
    if (page != textPage_) {
        pageText_ = toU16(document_->getAllText(page).text());
        textPage_ = page;
    }
    return pageText_;
}

const std::vector<QRectF>& DocumentTextWorker::linesOf(int page) {
    if (const auto known = pageLines_.find(page); known != pageLines_.end()) return known->second;
    if (pageLines_.size() >= 64) pageLines_.clear();
    std::vector<QRectF>& lines = pageLines_[page];
    const std::u16string& text = textOf(page);
    std::vector<atlas::reader::TextMatch> rows;
    for (std::size_t next = 0; next < text.size();) {
        const auto row = atlas::reader::lineAt(text, next);
        next = std::max(next, row.start + row.length) + 1;
        if (std::ranges::any_of(std::u16string_view{text}.substr(row.start, row.length), [](char16_t c) { return !QChar::isSpace(c); })) rows.push_back({row.start, row.length});
    }
    const auto wordsOf = [&](const atlas::reader::TextMatch& row) { return std::u16string_view{text}.substr(row.start, row.length); };
    // All of them at once, which is quick. Which words a piece holds is plain when each row of
    // text is one piece; else only the low ones are asked for theirs.
    lines = piecesOf(document_->getAllText(page));
    if (lines.size() == rows.size()) {
        for (std::size_t i = 0; i < rows.size(); ++i) lines[i] = withRoom(lines[i], wordsOf(rows[i]));
        return lines;
    }
    if (rows.size() > 12) {
        std::vector<qreal> heights;
        for (const QRectF& line : lines) heights.push_back(line.height());
        const auto middle = heights.begin() + static_cast<std::ptrdiff_t>(heights.size() / 2);
        std::ranges::nth_element(heights, middle);
        for (QRectF& line : lines) {
            if (line.height() > 0.9 * *middle) continue;
            const qreal in = std::min(line.width(), line.height()) / 4;
            const QPdfSelection words = document_->getSelection(page, {line.left() + in, line.center().y()}, {line.right() - in, line.center().y()});
            if (words.isValid()) line = withRoom(line, toU16(words.text()));
        }
        return lines;
    }
    lines.clear();
    for (const auto& row : rows)
        for (const QRectF& piece : piecesOf(document_->getSelectionAtIndex(page, static_cast<int>(row.start), static_cast<int>(row.length))))
            lines.push_back(withRoom(piece, wordsOf(row)));
    joinLines(lines);
    return lines;
}

// What is chosen, found or marked covers its lines from top to bottom, whatever letters are in it.
QVariantList DocumentTextWorker::bandsOf(int page, const QPdfSelection& part) { return bandsOf(page, piecesOf(part)); }

QVariantList DocumentTextWorker::bandsOf(int page, std::vector<QRectF> pieces) {
    const std::vector<QRectF>& lines = linesOf(page);
    std::vector<qreal> heights;
    for (const QRectF& line : lines) heights.push_back(line.height());
    const auto middle = heights.begin() + static_cast<std::ptrdiff_t>(heights.size() / 2);
    if (!heights.empty()) std::ranges::nth_element(heights, middle);
    const qreal usual = heights.empty() ? 0 : *middle;
    QVariantList bands;
    for (QRectF piece : pieces) {
        const QRectF* around = nullptr;
        qreal most = piece.height() / 2;
        for (const QRectF& line : lines) {
            const qreal shared = std::min(line.bottom(), piece.bottom()) - std::max(line.top(), piece.top());
            if (shared < most || line.right() <= piece.left() || line.left() >= piece.right()) continue;
            most = shared;
            around = &line;
        }
        // Not when a letter much larger than the rest stands in the line.
        if (around != nullptr && (around->height() <= 2.2 * piece.height() || around->height() <= 1.6 * usual)) {
            piece.setTop(around->top());
            piece.setBottom(around->bottom());
        }
        bands << piece;
    }
    return bands;
}

QRectF DocumentTextWorker::boxOf(int page, std::size_t start, std::size_t length) const {
    if (page != boxesPage_ || boxes_.size() > 4096) boxes_.clear();
    boxesPage_ = page;
    const auto [known, asked] = boxes_.try_emplace({start, length});
    if (asked) known->second = document_->getSelectionAtIndex(page, static_cast<int>(start), static_cast<int>(length)).boundingRectangle();
    return known->second;
}

// The line as the eye sees it: in some books the text breaks off in the middle of one.
atlas::reader::TextMatch DocumentTextWorker::rowAt(int page, std::size_t letter) {
    const auto& text = textOf(page);
    const auto row = atlas::reader::lineAt(text, letter);
    const QRectF own = boxOf(page, row.start, row.length);
    if (own.isEmpty()) return row;
    // The line on the page it is in. One with many vowel signs can be made of several.
    const auto together = [](const QRectF& one, const QRectF& two) {
        const qreal shared = std::min(one.bottom(), two.bottom()) - std::max(one.top(), two.top());
        const qreal gap = std::max(one.left(), two.left()) - std::min(one.right(), two.right());
        return shared >= std::min(one.height(), two.height()) / 2 && gap < std::max(one.height(), two.height());
    };
    std::vector<QRectF> lines = linesOf(page);
    QRectF line = own;
    qreal most = 0;
    for (const QRectF& one : lines) {
        const QRectF shared = one & own;
        if (shared.width() * shared.height() <= most) continue;
        most = shared.width() * shared.height();
        line = one;
    }
    const QRectF first = line;
    for (bool grown = true; grown;) {
        const auto more = std::erase_if(lines, [&](const QRectF& one) {
            if (!together(first, QRectF{line.left(), one.top(), line.width(), one.height()}) || !together(line, one)) return false;
            line.setLeft(std::min(line.left(), one.left()));
            line.setRight(std::max(line.right(), one.right()));
            return true;
        });
        grown = more > 0;
    }
    // The pieces of text in it, on both sides. A sign of another line may stand between them.
    const qreal reach = line.height() / 10;
    const QRectF around = line.adjusted(-reach, -reach, reach, reach);
    int passed = 0;
    const auto lineBreak = [&](std::size_t at) { return text[at] == u'\n' || text[at] == u'\r'; };
    const auto goesOn = [&](const atlas::reader::TextMatch& piece, bool& within) {
        const QRectF box = boxOf(page, piece.start, piece.length);
        // The letters of a scan can have boxes that reach into the next line.
        const qreal shared = std::min(box.bottom(), line.bottom()) - std::max(box.top(), line.top());
        const bool sign = box.height() < line.height() / 2;
        within = !box.isEmpty() && around.contains(box.center()) && (sign || shared >= std::max(box.height(), line.height()) / 2);
        passed = within ? 0 : passed + 1;
        return within || (passed <= 2 && sign);
    };
    bool within = false;
    std::size_t start = row.start;
    for (std::size_t at = start; at > 0;) {
        while (at > 0 && lineBreak(at - 1)) --at;
        if (at == 0) break;
        const auto next = atlas::reader::lineAt(text, at - 1);
        if (!goesOn(next, within)) break;
        at = next.start;
        if (within) start = at;
    }
    passed = 0;
    std::size_t stop = row.start + row.length;
    for (std::size_t at = stop; at < text.size();) {
        while (at < text.size() && lineBreak(at)) ++at;
        if (at >= text.size()) break;
        const auto next = atlas::reader::lineAt(text, at);
        if (!goesOn(next, within)) break;
        at = next.start + next.length;
        if (within) stop = at;
    }
    return {start, stop - start};
}

// The place between two letters nearest to a point. Not valid on a page without text.
TextSpot DocumentTextWorker::spotAt(int page, QPointF at) {
    const int found = letterAt(page, at, true);
    if (found < 0) return {};
    const auto& text = textOf(page);
    const auto letter = static_cast<std::size_t>(found);
    const bool past = (at.x() > boxOf(page, letter, 1).center().x()) != atlas::reader::rightToLeftAt(text, letter);
    return {page, static_cast<int>(past ? atlas::reader::nextLetter(text, letter) : letter)};
}

// A thin line before the letter; behind the last one at the end of a line.
QRectF DocumentTextWorker::caretAt(TextSpot spot) {
    if (!spot.valid() || spot.page >= document_->pageCount()) return {};
    const auto& text = textOf(spot.page);
    const auto at = static_cast<std::size_t>(spot.letter);
    const auto line = atlas::reader::lineAt(text, at);
    if (line.length == 0) return {};
    const auto place = [&](std::size_t letter, bool after) -> QRectF {
        const QRectF box = boxOf(spot.page, letter, 1);
        if (box.isEmpty()) return {};
        const bool right = after != atlas::reader::rightToLeftAt(text, letter);
        const QRectF whole = bandsOf(spot.page, std::vector{box}).value(0, box).toRectF();
        return {right ? box.right() : box.left(), whole.top(), 0, whole.height()};
    };
    QRectF caret;
    if (at < line.start + line.length) caret = place(at, false);
    // Blanks have no box of their own in some PDFs: stand behind the letter before.
    for (std::size_t back = at; caret.height() <= 0 && back > line.start;) {
        back = atlas::reader::previousLetter(text, back);
        caret = place(back, true);
    }
    return caret;
}

void DocumentTextWorker::emitSelection(quint64 requestId, TextSpot anchor, TextSpot head, double goalX, const QString& passed) {
    const auto [first, last] = std::minmax(anchor, head);
    QStringList text;
    QVariantList pages;
    for (int on = first.page; on <= last.page && on >= 0; ++on) {
        if (closing()) return;
        const int from = on == first.page ? first.letter : 0;
        const int to = on == last.page ? last.letter : static_cast<int>(textOf(on).size());
        if (to <= from) continue;
        const QPdfSelection part = document_->getSelectionAtIndex(on, from, to - from);
        if (!part.isValid() || part.text().isEmpty()) continue;
        text.push_back(part.text());
        pages.push_back(QVariantMap{{QStringLiteral("page"), on}, {QStringLiteral("rects"), bandsOf(on, part)}, {QStringLiteral("text"), part.text()}});
    }
    emit selected(requestId, text.join(u'\n'), pages, {anchor, head, caretAt(head), goalX, passed});
}

void DocumentTextWorker::select(quint64 requestId, int page, QPointF from, int headPage, QPointF to, TextUnit unit, TextSpot anchor) {
    const auto on = [this](int p) { return document_ && p >= 0 && p < document_->pageCount(); };
    if (!on(headPage) || (anchor.valid() ? !on(anchor.page) : !on(page))) {
        emit selected(requestId, {}, {}, {});
        return;
    }
    if (unit == TextUnit::letter && !anchor.valid() && page == headPage) {
        // The engine's own answer for two points. When it has none, the nearest letters will do.
        const QPdfSelection part = document_->getSelection(page, from, to);
        if (part.isValid() && !part.text().isEmpty()) {
            const auto rects = part.bounds();
            const double height = rects.isEmpty() ? 0 : rects.first().boundingRect().height();
            const TextSpot first{page, part.startIndex()};
            const TextSpot last{page, part.startIndex() + static_cast<int>(part.text().size())};
            const bool leftwards = atlas::reader::rightToLeftAt(textOf(page), static_cast<std::size_t>(first.letter));
            const bool back = std::abs(to.y() - from.y()) > height / 2 ? to.y() < from.y() : (to.x() < from.x()) != leftwards;
            const TextSpot head = back ? first : last;
            emit selected(requestId, part.text(), {QVariantMap{{QStringLiteral("page"), page}, {QStringLiteral("rects"), bandsOf(page, part)}, {QStringLiteral("text"), part.text()}}},
                          {back ? last : first, head, caretAt(head), -1, {}});
            return;
        }
        if (std::hypot(to.x() - from.x(), to.y() - from.y()) <= 8) {
            emit selected(requestId, {}, {}, {});
            return;
        }
    }
    TextSpot begin = anchor.valid() ? anchor : spotAt(page, from);
    TextSpot head = spotAt(headPage, to);
    // A page without text on the way: the selection reaches to its near end.
    if (!head.valid() && begin.valid()) head = {headPage, 0};
    if (!begin.valid() && head.valid()) begin = {page, 0};
    if (unit != TextUnit::letter && begin.valid()) {
        const auto around = [&](int p, QPointF point) -> std::pair<TextSpot, TextSpot> {
            const int letter = letterAt(p, point, page != headPage || begin != head);
            if (letter < 0) return {};
            const auto& text = textOf(p);
            const auto whole = unit == TextUnit::word ? atlas::reader::wordAt(text, static_cast<std::size_t>(letter)) : rowAt(p, static_cast<std::size_t>(letter));
            const int start = whole.length == 0 ? letter : static_cast<int>(whole.start);
            return {TextSpot{p, start}, TextSpot{p, start + static_cast<int>(whole.length)}};
        };
        const auto one = around(page, from);
        const auto two = page == headPage && from == to ? one : around(headPage, to);
        if (!one.first.valid() || !two.first.valid()) {
            emit selected(requestId, {}, {}, {});
            return;
        }
        const bool back = two.first < one.first;
        begin = back ? one.second : one.first;
        head = back ? two.first : two.second;
    }
    if (!begin.valid() || !head.valid()) emit selected(requestId, {}, {}, {});
    else emitSelection(requestId, begin, head);
}

void DocumentTextWorker::selectPage(quint64 requestId, int page) {
    if (!document_ || page < 0 || page >= document_->pageCount()) {
        emit selected(requestId, {}, {}, {});
        return;
    }
    emitSelection(requestId, {page, 0}, {page, static_cast<int>(textOf(page).size())});
}

void DocumentTextWorker::placeCaret(quint64 requestId, int page, QPointF at) {
    const TextSpot spot = document_ && page >= 0 && page < document_->pageCount() ? spotAt(page, at) : TextSpot{};
    if (spot.valid()) emitSelection(requestId, spot, spot);
    else emit selected(requestId, {}, {}, {});
}

void DocumentTextWorker::selectBox(quint64 requestId, int page, const QRectF& box) {
    QStringList lines;
    QVariantList rects;
    if (document_ && page >= 0 && page < document_->pageCount() && !box.isEmpty()) readBox(page, box, lines, rects);
    if (closing()) return;
    emit selected(requestId, lines.join(u'\n'), rects.isEmpty() ? QVariantList{} : QVariantList{QVariantMap{{QStringLiteral("page"), page}, {QStringLiteral("rects"), rects}}}, {});
}

void DocumentTextWorker::readBox(int page, const QRectF& box, QStringList& lines, QVariantList& rects) {
    struct Piece final { QRectF place; QString text; bool leftwards; };
    std::vector<Piece> pieces;
    const std::u16string text = textOf(page);
    const auto take = [&](int from, int to) {
        const QPdfSelection part = document_->getSelectionAtIndex(page, from, to - from);
        if (part.isValid() && !part.text().trimmed().isEmpty())
            pieces.push_back({part.boundingRectangle(), part.text().simplified(), atlas::reader::rightToLeftAt(text, static_cast<std::size_t>(from))});
    };
    // Columns of a table are often one line of text: a gap wider than the line is high divides them.
    const auto takeColumns = [&](int from, int to, qreal wide) {
        std::vector<QRectF> rects;
        for (const QPolygonF& polygon : document_->getSelectionAtIndex(page, from, to - from).bounds()) rects.push_back(polygon.boundingRect());
        std::ranges::sort(rects, {}, [](const QRectF& r) { return r.left(); });
        bool gaps = false;
        for (std::size_t i = 1; i < rects.size(); ++i) gaps = gaps || rects[i].left() - rects[i - 1].right() > wide;
        int begin = from;
        for (int i = from + 1; gaps && i + 1 < to; ++i) {
            if (text[static_cast<std::size_t>(i)] != u' ') continue;
            const QRectF before = boxOf(page, atlas::reader::previousLetter(text, static_cast<std::size_t>(i)), 1);
            const QRectF after = boxOf(page, static_cast<std::size_t>(i) + 1, 1);
            if (before.isEmpty() || after.isEmpty() || std::max(after.left() - before.right(), before.left() - after.right()) <= wide) continue;
            take(begin, i);
            begin = i + 1;
        }
        take(begin, to);
    };
    for (std::size_t next = 0; next < text.size();) {
        if (closing()) return;
        const auto row = atlas::reader::lineAt(text, next);
        next = row.start + row.length + 1;
        const QRectF line = row.length > 0 ? boxOf(page, row.start, row.length) : QRectF{};
        const QRectF inside = line.intersected(box);
        const double y = line.center().y();
        if (line.height() <= 0 || inside.width() < 1 || y < box.top() || y > box.bottom()) continue;
        const auto within = [&](int letter) {
            if (letter < static_cast<int>(row.start) || letter >= static_cast<int>(row.start + row.length)) return false;
            const double x = boxOf(page, static_cast<std::size_t>(letter), 1).center().x();
            return x >= inside.left() - 0.5 && x <= inside.right() + 0.5;
        };
        // From each side inwards to the first letter that stands in the box.
        const double step = std::max(1.0, line.height() / 4);
        int one = -1;
        int two = -1;
        for (double x = inside.left(); one < 0 && x <= inside.right(); x += step) if (const int l = letterAt(page, {x, y}, false); within(l)) one = l;
        for (double x = inside.right(); two < 0 && x >= inside.left(); x -= step) if (const int l = letterAt(page, {x, y}, false); within(l)) two = l;
        if (one < 0 || two < 0) continue;
        const int from = std::min(one, two);
        const int to = static_cast<int>(atlas::reader::nextLetter(text, static_cast<std::size_t>(std::max(one, two))));
        const QRectF covered = boxOf(page, static_cast<std::size_t>(from), static_cast<std::size_t>(to - from));
        if (covered.left() >= inside.left() - line.height() && covered.right() <= inside.right() + line.height()) {
            takeColumns(from, to, line.height());
            continue;
        }
        // The text goes out of the box and back, as in a line with both directions: letter by letter.
        int begin = -1;
        for (int letter = from; letter < to; letter = static_cast<int>(atlas::reader::nextLetter(text, static_cast<std::size_t>(letter)))) {
            const bool in = within(letter);
            if (in && begin < 0) begin = letter;
            if (!in && begin >= 0) takeColumns(std::exchange(begin, -1), letter, line.height());
        }
        if (begin >= 0) takeColumns(begin, to, line.height());
    }
    std::stable_sort(pieces.begin(), pieces.end(), [](const Piece& a, const Piece& b) { return a.place.center().y() < b.place.center().y(); });
    for (std::size_t i = 0; i < pieces.size();) {
        std::size_t end = i + 1;
        while (end < pieces.size() && pieces[end].place.center().y() < pieces[i].place.bottom()) ++end;
        const auto row = std::span{pieces}.subspan(i, end - i);
        const bool leftwards = std::ranges::count_if(row, &Piece::leftwards) * 2 > static_cast<std::ptrdiff_t>(row.size());
        std::ranges::stable_sort(row, [leftwards](const Piece& a, const Piece& b) { return leftwards ? a.place.right() > b.place.right() : a.place.left() < b.place.left(); });
        QStringList cells;
        for (const Piece& piece : row) {
            cells << piece.text;
            rects << piece.place;
        }
        lines << cells.join(u'\t');
        i = end;
    }
}

TextSpot DocumentTextWorker::movedCaret(TextSpot from, CaretMove move, double& goalX) {
    const auto& text = textOf(from.page);
    const auto at = static_cast<std::size_t>(std::max(0, from.letter));
    const int pages = document_->pageCount();
    const bool sideways = move == CaretMove::left || move == CaretMove::right || move == CaretMove::wordLeft || move == CaretMove::wordRight;
    if (move != CaretMove::up && move != CaretMove::down) goalX = -1;
    const auto endOf = [this](int page) { return TextSpot{page, static_cast<int>(textOf(page).size())}; };
    if (sideways) {
        // The arrow follows the eye: in Arabic the left arrow goes on.
        const bool leftwards = atlas::reader::rightToLeftLine(text, at);
        const bool on = (move == CaretMove::right || move == CaretMove::wordRight) != leftwards;
        const bool word = move == CaretMove::wordLeft || move == CaretMove::wordRight;
        if (on && at >= text.size()) return from.page + 1 < pages ? TextSpot{from.page + 1, 0} : from;
        if (!on && at == 0) return from.page > 0 ? endOf(from.page - 1) : from;
        const auto to = on ? (word ? atlas::reader::nextWord(text, at) : atlas::reader::nextLetter(text, at))
                           : (word ? atlas::reader::previousWord(text, at) : atlas::reader::previousLetter(text, at));
        return {from.page, static_cast<int>(to)};
    }
    const auto line = rowAt(from.page, at);
    switch (move) {
    case CaretMove::lineStart: return {from.page, static_cast<int>(line.start)};
    case CaretMove::lineEnd: return {from.page, static_cast<int>(line.start + line.length)};
    case CaretMove::bookStart: return {0, 0};
    case CaretMove::bookEnd: return endOf(pages - 1);
    default: break;
    }
    if (goalX < 0) goalX = caretAt(from).x();
    const auto on = [&](int page, std::size_t place) -> TextSpot {
        const auto target = rowAt(page, place);
        const QRectF box = boxOf(page, target.start, target.length);
        if (box.isEmpty()) return {page, static_cast<int>(target.start)};
        const TextSpot spot = spotAt(page, {std::clamp(goalX, box.left() + 0.5, std::max(box.left() + 0.5, box.right() - 0.5)), box.center().y()});
        if (!spot.valid()) return {page, static_cast<int>(target.start)};
        return {page, std::clamp(spot.letter, static_cast<int>(target.start), static_cast<int>(target.start + target.length))};
    };
    if (move == CaretMove::up) {
        std::size_t before = line.start;
        while (before > 0 && (text[before - 1] == u'\n' || text[before - 1] == u'\r')) --before;
        if (before > 0) return on(from.page, before);
        for (int page = from.page - 1; page >= 0; --page) if (const auto length = textOf(page).size(); length > 0) return on(page, length);
        return {from.page, static_cast<int>(line.start)};
    }
    std::size_t after = line.start + line.length;
    while (after < text.size() && (text[after] == u'\n' || text[after] == u'\r')) ++after;
    if (after < text.size()) return on(from.page, after);
    for (int page = from.page + 1; page < pages; ++page) if (!textOf(page).empty()) return on(page, 0);
    return {from.page, static_cast<int>(line.start + line.length)};
}

void DocumentTextWorker::moveCaret(quint64 requestId, TextSpot anchor, TextSpot head, CaretMove move, bool extend, double goalX, int page, QPointF at) {
    if (!document_ || page < 0 || page >= document_->pageCount()) {
        emit selected(requestId, {}, {}, {});
        return;
    }
    if (!head.valid() || head.page >= document_->pageCount()) {
        const TextSpot beside = spotAt(page, at);
        if (!beside.valid()) {
            emit selected(requestId, {}, {}, {});
            return;
        }
        head = {page, static_cast<int>(rowAt(page, static_cast<std::size_t>(beside.letter)).start)};
        anchor = head;
        if (!extend) { // the first key only shows where the caret is
            emitSelection(requestId, head, head);
            return;
        }
    }
    const TextSpot before = head;
    const bool sideways = move == CaretMove::left || move == CaretMove::right;
    // As everywhere, an arrow without Shift goes to that end of what was selected.
    if (!extend && anchor != head && sideways) {
        const auto [first, last] = std::minmax(anchor, head);
        const bool on = (move == CaretMove::right) != atlas::reader::rightToLeftLine(textOf(head.page), static_cast<std::size_t>(head.letter));
        head = on ? last : first;
    } else {
        head = movedCaret(head, move, goalX);
    }
    QString passed;
    if (head.page == before.page) {
        const auto& text = textOf(head.page);
        const auto heard = move == CaretMove::up || move == CaretMove::down ? rowAt(head.page, static_cast<std::size_t>(head.letter))
                         : move == CaretMove::wordLeft || move == CaretMove::wordRight ? atlas::reader::wordAt(text, static_cast<std::size_t>(head.letter))
                         : atlas::reader::TextMatch{static_cast<std::size_t>(head.letter), atlas::reader::nextLetter(text, static_cast<std::size_t>(head.letter)) - static_cast<std::size_t>(head.letter)};
        passed = QString::fromUtf16(text.data() + heard.start, static_cast<qsizetype>(heard.length)).simplified();
    }
    emitSelection(requestId, extend ? anchor : head, head, goalX, passed);
}

void DocumentTextWorker::pageLines(quint64 revision, int page) {
    if (!document_ || revision != revision_ || page < 0 || page >= document_->pageCount()) return;
    const std::vector<QRectF>& lines = linesOf(page);
    emit pageLinesReady(revision, page, {lines.begin(), lines.end()});
}

void DocumentTextWorker::collectText(quint64 collectId) {
    collectId_ = collectId;
    collected_.clear();
    if (document_ && collectId != 0) collectSlice(0);
}

void DocumentTextWorker::collectSlice(int fromPage) {
    if (!document_ || collectId_ == 0) return;
    const auto started = std::chrono::steady_clock::now();
    int page = fromPage;
    while (page < document_->pageCount() && std::chrono::steady_clock::now() - started < std::chrono::milliseconds{40}) collected_ << document_->getAllText(page++).text();
    if (page < document_->pageCount()) {
        // Links, search and selection asked for meanwhile go first.
        QMetaObject::invokeMethod(this, [this, page, id = collectId_] { if (id == collectId_) collectSlice(page); }, Qt::QueuedConnection);
        return;
    }
    emit textCollected(std::exchange(collectId_, 0), collected_.join(u'\n'));
    collected_.clear();
}

void DocumentTextWorker::readMarks(const QList<TextMark>& marks) {
    QVariantMap texts;
    if (!document_) {
        emit markedText(texts);
        return;
    }
    for (const TextMark& mark : marks) {
        if (closing()) return;
        if (mark.page < 0 || mark.page >= document_->pageCount()) continue;
        QStringList lines;
        constexpr double tallestLine = 24; // points: a taller mark may be a box over several lines
        if (mark.lines.size() == 1 && mark.lines.front().height() > tallestLine) {
            QVariantList rects;
            readBox(mark.page, mark.lines.front(), lines, rects);
            for (QString& line : lines) line = line.simplified();
        } else for (const QRectF& line : mark.lines) {
            // Along the middle of the line; a hair inside, or the neighbours come too.
            const double inset = std::min(1.0, line.width() / 4);
            const QString text = document_->getSelection(mark.page, {line.left() + inset, line.center().y()},
                                                         {line.right() - inset, line.center().y()}).text().simplified();
            if (!text.isEmpty()) lines << text;
        }
        texts.insert(mark.id, lines.join(u' ').normalized(QString::NormalizationForm_KC));
    }
    emit markedText(texts);
}

// Qt gives an address in the text the place of its first letters only.
QVariantList DocumentTextWorker::addressRects(int page, const QUrl& url, const QRectF& start) const {
    static const QRegularExpression scheme{QStringLiteral("^(https?://|mailto:)"), QRegularExpression::CaseInsensitiveOption};
    const QString text = url.isEmpty() ? QString{} : document_->getAllText(page).text();
    for (const QString& whole : {url.toString(), QString::fromUtf8(url.toEncoded())}) {
        for (const QString& address : {whole, QString{whole}.remove(scheme)}) {
            if (address.isEmpty()) continue;
            for (qsizetype at = text.indexOf(address, 0, Qt::CaseInsensitive); at >= 0; at = text.indexOf(address, at + 1, Qt::CaseInsensitive)) {
                QList<QRectF> lines; // the pieces of one line as one, without gaps between the letters
                for (const QPolygonF& piece : document_->getSelectionAtIndex(page, static_cast<int>(at), static_cast<int>(address.size())).bounds()) {
                    const QRectF box = piece.boundingRect();
                    if (!lines.isEmpty() && box.center().y() > lines.back().top() && box.center().y() < lines.back().bottom()) lines.back() = lines.back().united(box);
                    else lines.push_back(box);
                }
                if (std::ranges::any_of(lines, [&start](const QRectF& line) { return line.intersects(start); })) return {lines.cbegin(), lines.cend()};
            }
        }
    }
    return {start};
}

// The book's own links as written in it. Qt adds the web addresses printed as plain
// words, and all it knows when the PDF's objects could not be read.
void DocumentTextWorker::links(int page) {
    if (!document_ || page < 0 || page >= document_->pageCount()) return;
    QVariantList out;
    QList<QRectF> taken;
    const bool own = places_ && places_->pageCount() == document_->pageCount();
    if (own) {
        for (const PdfLink& link : places_->linksOn(page)) {
            QVariantMap entry = link.action;
            QVariantList rects;
            for (const QRectF& piece : link.pieces) rects.push_back(piece);
            taken += link.pieces;
            entry.insert(QStringLiteral("rects"), rects);
            out.push_back(entry);
        }
    }
#ifdef ATLAS_HAS_LINK_MODEL
    QPdfLinkModel model;
    model.setDocument(document_);
    model.setPage(page);
    for (int row = 0; row < model.rowCount({}); ++row) {
        const QModelIndex index = model.index(row, 0);
        const QRectF rect = model.data(index, static_cast<int>(QPdfLinkModel::Role::Rectangle)).toRectF();
        const QUrl url = model.data(index, static_cast<int>(QPdfLinkModel::Role::Url)).toUrl();
        const int target = model.data(index, static_cast<int>(QPdfLinkModel::Role::Page)).toInt();
        if (own && url.isEmpty()) continue;
        if (std::ranges::any_of(taken, [&rect](const QRectF& piece) { return piece.contains(rect.center()) || rect.contains(piece.center()); })) continue;
        taken << rect; // Qt can report the same link twice
        QVariantMap link{{QStringLiteral("rects"), addressRects(page, url, rect)}};
        if (own) link.insert(QStringLiteral("printed"), true); // an address in the text, not a link of the book
        if (!url.isEmpty()) {
            link.insert(QStringLiteral("kind"), QStringLiteral("uri"));
            link.insert(QStringLiteral("target"), url.toString());
        } else {
            link.insert(QStringLiteral("page"), target);
            link.insert(QStringLiteral("fx"), 0.0);
            link.insert(QStringLiteral("fy"), 0.0);
        }
        out.push_back(link);
    }
#endif
    emit pageLinks(revision_, page, out);
}

void DocumentTextWorker::wordCount(quint64 requestId, int wanted, const QString& selection) {
    if (!document_) return;
    const auto told = [](const atlas::reader::TextCount& count) {
        return QVariantMap{{QStringLiteral("words"), static_cast<int>(count.words)}, {QStringLiteral("characters"), static_cast<int>(count.characters)},
                           {QStringLiteral("withSpaces"), static_cast<int>(count.withSpaces)}, {QStringLiteral("lines"), static_cast<int>(count.lines)}};
    };
    atlas::reader::TextCount book;
    QVariantMap counts;
    if (!selection.isEmpty()) counts.insert(QStringLiteral("selection"), told(atlas::reader::countText(toU16(selection))));
    const int count = document_->pageCount();
    for (int page = 0; page < count; ++page) {
        if (closing()) return;
        const auto here = atlas::reader::countText(toU16(document_->getAllText(page).text()));
        book.words += here.words;
        book.characters += here.characters;
        book.withSpaces += here.withSpaces;
        book.lines += here.lines;
        if (page == wanted) counts.insert(QStringLiteral("page"), told(here));
    }
    counts.insert(QStringLiteral("book"), told(book));
    emit wordCountReady(requestId, count, counts);
}

void DocumentTextWorker::contentBox(quint64 requestId, int page) {
    if (!document_ || page < 0 || page >= document_->pageCount()) return;
    const QSizeF points = document_->pagePointSize(page);
    if (points.isEmpty()) return;
    const QSize size{400, std::max(1, static_cast<int>(400 * points.height() / points.width()))};
    QImage image = document_->render(page, size, {});
    image = image.convertToFormat(QImage::Format_ARGB32);
    int left = size.width(), right = -1, top = size.height(), bottom = -1;
    for (int y = 0; y < image.height(); ++y) {
        const auto* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const QRgb px = line[x];
            if (qAlpha(px) > 16 && (qRed(px) < 235 || qGreen(px) < 235 || qBlue(px) < 235)) {
                left = std::min(left, x);
                right = std::max(right, x);
                top = std::min(top, y);
                bottom = std::max(bottom, y);
            }
        }
    }
    QRectF fraction{0, 0, 1, 1};
    if (right >= left && bottom >= top) {
        const double pad = 4.0;
        fraction = QRectF{std::max(0.0, (left - pad) / size.width()), std::max(0.0, (top - pad) / size.height()),
                          std::min(1.0, (right - left + 2 * pad) / size.width()),
                          std::min(1.0, (bottom - top + 2 * pad) / size.height())};
    }
    emit contentBoxReady(requestId, page, fraction);
}

} // namespace atlas::app
