#include "app/reader/DocumentTextWorker.h"
#include "app/reader/SearchSnippet.h"

#include "core/bookmarks/BookmarkOverlay.h"
#include "core/bookmarks/HeadingDetector.h"
#include "core/reader/TextSearch.h"

#include <QEventLoop>
#include <QImage>
#include "app/document/DocumentCapabilityCheck.h"
#include <QPdfBookmarkModel>
#include "app/document/QpdfJson.h"

#include <QHash>
#include <QTemporaryDir>
#include <QFile>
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

namespace atlas::app {

namespace {

std::u16string toU16(const QString& text) {
    return std::u16string{reinterpret_cast<const char16_t*>(text.utf16()), static_cast<std::size_t>(text.size())};
}

QVariantList rectsOf(const QPdfSelection& selection) {
    QVariantList rects;
    for (const QPolygonF& polygon : selection.bounds()) rects.push_back(polygon.boundingRect());
    return rects;
}

// qpdf's list of a book's objects can be many times the size of the PDF (157 MB
// for a tagged book of 6 MB). This keeps only the objects pages and bookmarks are
// made of, as the text arrives. qpdf writes each object from a line of its own.
class OutlineObjects final {
public:
    void add(const QByteArray& piece) {
        pending_ += piece;
        qsizetype start = 0;
        for (qsizetype end; (end = pending_.indexOf('\n', start)) >= 0; start = end + 1)
            line(QByteArrayView{pending_}.sliced(start, end + 1 - start));
        pending_.remove(0, start);
    }
    [[nodiscard]] qsizetype size() const { return rest_.size() + kept_.size() + entry_.size() + pending_.size(); }
    // The document without its objects, and the objects kept.
    [[nodiscard]] QJsonObject rest() const { return QJsonDocument::fromJson(qpdfjson::validUtf8(rest_ + pending_)).object(); }
    [[nodiscard]] QJsonObject objects() const { return QJsonDocument::fromJson("{" + kept_ + "}").object(); }

private:
    void line(QByteArrayView text) {
        if (entry_.isEmpty()) {
            if (text.startsWith("      \"obj:") || text.startsWith("      \"trailer\"")) entry_ = text.toByteArray();
            else rest_ += text;
            return;
        }
        entry_ += text;
        if (!text.startsWith("      }")) return;
        static constexpr const char* wanted[] = {"/Parent\"", "/Kids\"", "/First\"", "/Next\"", "/Title\"", "/Pages\"",
                                                 "/S\": \"/", "/F\"", "/UF\"", "\"trailer\""};
        if (std::ranges::any_of(wanted, [this](const char* key) { return entry_.contains(key); }) &&
            !entry_.contains("\"/StructElem\"")) {
            entry_.truncate(entry_.lastIndexOf('}') + 1);
            if (!kept_.isEmpty()) kept_ += ',';
            kept_ += entry_;
        }
        entry_.clear();
    }
    QByteArray pending_, entry_, rest_, kept_;
};

// What a bookmark without a page does: {kind: "uri" | "named" | "file" | "other", target}.
QVariantMap bookmarkAction(const QJsonObject& action, const std::function<QJsonObject(const QJsonValue&)>& resolve) {
    const auto text = [](const QJsonValue& value) {
        const QString raw = value.toString();
        if (raw.startsWith(QStringLiteral("u:"))) return raw.mid(2);
        return raw.startsWith(QStringLiteral("b:")) ? QString::fromLatin1(QByteArray::fromHex(raw.mid(2).toLatin1())) : QString{};
    };
    const auto made = [](const char* kind, const QString& target) {
        return QVariantMap{{QStringLiteral("kind"), QString::fromLatin1(kind)}, {QStringLiteral("target"), target}};
    };
    const QString type = action.value(QStringLiteral("/S")).toString();
    if (type == QStringLiteral("/GoTo")) return {};
    if (type == QStringLiteral("/URI")) return made("uri", text(action.value(QStringLiteral("/URI"))));
    if (type == QStringLiteral("/Named")) return made("named", action.value(QStringLiteral("/N")).toString().mid(1));
    if (type == QStringLiteral("/GoToR") || type == QStringLiteral("/Launch")) {
        QString name = text(action.value(QStringLiteral("/F")));
        if (name.isEmpty()) {
            const QJsonObject file = resolve(action.value(QStringLiteral("/F")));
            name = text(file.value(QStringLiteral("/UF")));
            if (name.isEmpty()) name = text(file.value(QStringLiteral("/F")));
        }
        if (name.isEmpty()) name = text(resolve(action.value(QStringLiteral("/Win"))).value(QStringLiteral("/F")));
        QVariantMap open = made("file", name);
        const auto place = action.value(QStringLiteral("/D")).toArray().at(0); // a page number in that file, from 0
        if (place.isDouble()) open.insert(QStringLiteral("page"), place.toInt());
        return open;
    }
    return made("other", {});
}

// Validate raw tree links before Qt constructs its eager bookmark model. Qt's
// model can loop indefinitely on a /Next cycle, before our traversal runs.
// qpdf only emits raw objects here: it is not asked to traverse outlines.
bool safeOutlineStructure(const QByteArray& bytes, const QString& password, QList<int>& rotations, QHash<QString, QVariantMap>& actions) {
    const QString executable = QpdfInspector::locate();
    if (executable.isEmpty() || bytes.isEmpty()) return false;
    QTemporaryDir directory;
    if (!directory.isValid()) return false;
    const QString path = directory.filePath(QStringLiteral("outline-input.pdf"));
    QFile input{path};
    if (!input.open(QIODevice::WriteOnly) || input.write(bytes) != bytes.size() || !input.flush()) return false;
    input.close();
    QStringList args{QStringLiteral("--json=2"), QStringLiteral("--json-key=qpdf"), QStringLiteral("--json-key=pages")};
    if (!password.isEmpty()) args << QStringLiteral("--password-file=-");
    args << QStringLiteral("--") << path;
    QProcess process;
    process.start(executable, args);
    if (!process.waitForStarted(5000)) return false;
    if (!password.isEmpty()) process.write(password.toUtf8() + '\n');
    process.closeWriteChannel();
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
        if (!node.contains("/Dest") && node.contains("/A")) {
            if (const auto action = bookmarkAction(resolve(node.value("/A")), resolve); !action.isEmpty()) actions.insert(key, action);
        }
        pending.append({node.value("/Next"), link.depth, link.parent, link.row + 1});
        pending.append({node.value("/First"), link.depth + 1, key, 0});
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
                    const QHash<QString, QVariantMap>& actions) {
    const int rows = model.rowCount(parent);
    for (int row = 0; row < rows; ++row) {
        const QModelIndex index = model.index(row, 0, parent);
        const QString key = parentKey.isEmpty() ? QString::number(row) : parentKey + u'/' + QString::number(row);
        // Qt gives a page for a bookmark into another PDF too, as if it were in this one.
        const auto action = actions.find(key);
        const int page = action != actions.end() ? -1 : model.data(index, static_cast<int>(QPdfBookmarkModel::Role::Page)).toInt();
        const QPointF location = rotatedDestination(document, page,
            model.data(index, static_cast<int>(QPdfBookmarkModel::Role::Location)).toPointF(), rotations);
        QVariantMap entry;
        entry.insert(QStringLiteral("title"), model.data(index, static_cast<int>(QPdfBookmarkModel::Role::Title)));
        entry.insert(QStringLiteral("level"), depth);
        entry.insert(QStringLiteral("page"), page);
        entry.insert(QStringLiteral("location"), location);
        entry.insert(QStringLiteral("children"), model.rowCount(index));
        entry.insert(QStringLiteral("key"), key);
        entry.insert(QStringLiteral("parentKey"), parentKey);
        entry.insert(QStringLiteral("position"), row);
        entry.insert(QStringLiteral("zoom"), model.data(index, static_cast<int>(QPdfBookmarkModel::Role::Zoom)));
        // Only a point that lies on the page is a usable destination.
        const QSizeF size = page >= 0 && page < document.pageCount() ? document.pagePointSize(page) : QSizeF{};
        const bool hasPoint = size.width() > 0 && size.height() > 0 && std::isfinite(location.x()) &&
                              std::isfinite(location.y()) && location.x() >= 0 && location.y() > 0 &&
                              location.x() <= size.width() && location.y() <= size.height();
        entry.insert(QStringLiteral("hasPoint"), hasPoint);
        entry.insert(QStringLiteral("fx"), hasPoint ? location.x() / size.width() : 0.0);
        entry.insert(QStringLiteral("fy"), hasPoint ? location.y() / size.height() : 0.0);
        if (action != actions.end()) entry.insert(QStringLiteral("action"), action.value());
        out.push_back(entry);
        if (depth < static_cast<int>(bookmarks::OverlayLimits::maxDepth)) collectOutline(document, model, index, depth + 1, key, out, rotations, actions); // flat, depth-first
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
    int nextPage{};
    std::vector<atlas::bookmarks::TextLine> lines;
    std::chrono::steady_clock::time_point lastProgress{};
};

void DocumentTextWorker::scanHeadings(quint64 scanId, int maxLevels) {
    if (!document_) {
        emit headingsReady(scanId, {}, 0, false);
        return;
    }
    scan_ = std::make_unique<HeadingScan>();
    scan_->id = scanId;
    scan_->maxLevels = maxLevels;
    scanSlice();
}

void DocumentTextWorker::cancelScan() { scan_.reset(); }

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
    const auto result = atlas::bookmarks::detectHeadings(scan_->lines, options);
    QVariantList headings;
    headings.reserve(static_cast<qsizetype>(result.headings.size()));
    for (const auto& heading : result.headings) {
        QVariantMap entry;
        entry.insert(QStringLiteral("title"), QString::fromStdString(heading.title));
        entry.insert(QStringLiteral("page"), heading.page);
        entry.insert(QStringLiteral("fx"), heading.fx);
        entry.insert(QStringLiteral("fy"), heading.fy);
        entry.insert(QStringLiteral("level"), heading.level);
        entry.insert(QStringLiteral("size"), heading.size);
        headings.push_back(entry);
    }
    const auto id = scan_->id;
    scan_.reset();
    emit headingsProgress(id, count, count);
    emit headingsReady(id, headings, result.bodySize, result.truncated);
}

QVariantList readOutline(const QPdfDocument& document, const QByteArray& sourceBytes, const QString& password, QList<int>* pageRotations) {
    QList<int> rotations;
    QHash<QString, QVariantMap> actions;
    const bool safe = safeOutlineStructure(sourceBytes, password, rotations, actions);
    if (pageRotations) *pageRotations = rotations;
    if (!safe || rotations.size() != document.pageCount())
        return {QVariantMap{{QStringLiteral("outlineUnsupported"), true}}};
    QVariantList outline;
    QPdfBookmarkModel model;
    model.setDocument(const_cast<QPdfDocument*>(&document));
    collectOutline(document, model, {}, 0, {}, outline, rotations, actions);
    return outline;
}

DocumentTextWorker::DocumentTextWorker(std::shared_ptr<std::atomic<quint64>> latestSearch)
    : latestSearch_{std::move(latestSearch)} {}

DocumentTextWorker::~DocumentTextWorker() { close(); }

void DocumentTextWorker::close() {
    scan_.reset();
    delete document_;
    document_ = nullptr;
    buffer_.close();
    bytes_.clear();
    pageRotations_.clear();
}

void DocumentTextWorker::open(const QByteArray& bytes, const QString& password, quint64 revision) {
    close();
    revision_ = revision;
    bytes_ = bytes; // shared with the renderer; read-only
    buffer_.setData(bytes_);
    if (!buffer_.open(QIODevice::ReadOnly)) return;
    document_ = new QPdfDocument{this};
    if (!password.isEmpty()) document_->setPassword(password);
    document_->load(&buffer_);
    if (document_->status() == QPdfDocument::Status::Loading) {
        QEventLoop loop;
        connect(document_, &QPdfDocument::statusChanged, &loop, [&loop](QPdfDocument::Status status) {
            if (status != QPdfDocument::Status::Loading) loop.quit();
        });
        if (document_->status() == QPdfDocument::Status::Loading) loop.exec();
    }
    if (document_->status() != QPdfDocument::Status::Ready) {
        close();
        return;
    }

    const QVariantList outline = readOutline(*document_, bytes_, password, &pageRotations_);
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
    emit info(revision_, outline, labels, hasText);
    if (!hasText && first < count) lookForText(revision_, first);
}

bool DocumentTextWorker::pageHasText(int page) const {
    return !document_->getAllText(page).text().trimmed().isEmpty();
}

void DocumentTextWorker::lookForText(quint64 revision, int fromPage) {
    if (!document_ || revision != revision_) return;
    const int stop = std::min(document_->pageCount(), fromPage + 8);
    for (int page = fromPage; page < stop; ++page) {
        if (!pageHasText(page)) continue;
        emit textFound(revision);
        return;
    }
    if (stop < document_->pageCount())
        QMetaObject::invokeMethod(this, [this, revision, stop] { lookForText(revision, stop); }, Qt::QueuedConnection);
}

void DocumentTextWorker::search(quint64 searchId, const QString& query, bool matchCase, bool wholeWords,
                                int fromPage) {
    if (!document_ || query.trimmed().isEmpty()) {
        emit searchBatch(searchId, {}, 0, document_ ? document_->pageCount() : 0, true);
        return;
    }
    const atlas::reader::SearchOptions options{matchCase, wholeWords};
    const std::u16string needle = toU16(query.trimmed());
    const int count = document_->pageCount();
    QVariantList batch;
    auto lastEmit = std::chrono::steady_clock::now();
    for (int step = 0; step < count; ++step) {
        if (latestSearch_->load() != searchId) return; // superseded
        const int page = (std::clamp(fromPage, 0, std::max(0, count - 1)) + step) % count;
        const QString text = document_->getAllText(page).text();
        const std::u16string haystack = toU16(text);
        for (const auto& match : atlas::reader::findMatches(haystack, needle, options)) {
            const QPdfSelection hit = document_->getSelectionAtIndex(
                page, static_cast<int>(match.start), static_cast<int>(match.length));
            QVariantMap entry;
            entry.insert(QStringLiteral("page"), page);
            entry.insert(QStringLiteral("rects"), rectsOf(hit));
            const SearchSnippet snippet = searchSnippet(text, static_cast<qsizetype>(match.start),
                                                        static_cast<qsizetype>(match.length));
            entry.insert(QStringLiteral("before"), snippet.before);
            entry.insert(QStringLiteral("match"), snippet.match);
            entry.insert(QStringLiteral("after"), snippet.after);
            entry.insert(QStringLiteral("joinsBefore"), snippet.joinsBefore);
            entry.insert(QStringLiteral("joinsAfter"), snippet.joinsAfter);
            batch.push_back(entry);
        }
        const auto now = std::chrono::steady_clock::now();
        if (now - lastEmit > std::chrono::milliseconds{120} || batch.size() > 200) {
            emit searchBatch(searchId, batch, step + 1, count, false);
            batch.clear();
            lastEmit = now;
        }
    }
    emit searchBatch(searchId, batch, count, count, true);
}

// The letter at a place. Beside the lines it can be the nearest one; -1 when there is none.
int DocumentTextWorker::letterAt(int page, QPointF at, bool nearest) const {
    // Two ends inside one letter select nothing in Qt, so wide letters need a wider reach.
    for (const qreal reach : {2.0, 6.0, 12.0, 24.0}) {
        const QPdfSelection found = document_->getSelection(page, at - QPointF{reach, 0}, at + QPointF{reach, 0});
        if (!found.isValid() || found.text().isEmpty()) continue;
        int letter = found.startIndex();
        qreal least = std::numeric_limits<qreal>::max();
        for (int i = found.startIndex(); i <= found.endIndex(); ++i) {
            const QRectF box = document_->getSelectionAtIndex(page, i, 1).boundingRectangle();
            if (box.isEmpty()) continue;
            const qreal away = std::max({box.left() - at.x(), at.x() - box.right(), 0.0});
            if (away < least) { least = away; letter = i; }
        }
        return std::max(0, letter);
    }
    if (!nearest) return -1;
    std::optional<QPointF> place;
    qreal least = std::numeric_limits<qreal>::max();
    for (const QPolygonF& line : document_->getAllText(page).bounds()) {
        const QRectF box = line.boundingRect();
        if (box.width() < 2 || box.height() < 2) continue;
        const QPointF inside{std::clamp(at.x(), box.left() + 1, box.right() - 1), std::clamp(at.y(), box.top() + 1, box.bottom() - 1)};
        const qreal away = std::hypot(inside.x() - at.x(), inside.y() - at.y());
        if (away < least) { least = away; place = inside; }
    }
    return place ? letterAt(page, *place, false) : -1;
}

void DocumentTextWorker::select(quint64 requestId, int page, QPointF start, int lastPage, QPointF end) {
    if (!document_ || page < 0 || lastPage < page || lastPage >= document_->pageCount()) {
        emit selected(requestId, {}, {});
        return;
    }
    QStringList text;
    QVariantList pages;
    const auto take = [&](int on, const QPdfSelection& part) {
        if (!part.isValid() || part.text().isEmpty()) return;
        text.push_back(part.text());
        pages.push_back(QVariantMap{{QStringLiteral("page"), on}, {QStringLiteral("rects"), rectsOf(part)}});
    };
    if (page == lastPage) take(page, document_->getSelection(page, start, end));
    if (pages.isEmpty() && (page != lastPage || std::hypot(end.x() - start.x(), end.y() - start.y()) > 8)) {
        for (int on = page; on <= lastPage; ++on) {
            const int last = static_cast<int>(document_->getAllText(on).text().size()) - 1;
            int from = on == page ? letterAt(on, start, true) : 0;
            int to = on == lastPage ? letterAt(on, end, true) : last;
            if (last < 0 || from < 0 || to < 0) continue;
            if (from > to) std::swap(from, to);
            take(on, document_->getSelectionAtIndex(on, from, std::min(to, last) - from + 1));
        }
    }
    emit selected(requestId, text.join(u'\n'), pages);
}

// The word at a place: a double click.
void DocumentTextWorker::selectWord(quint64 requestId, int page, QPointF at) {
    const int letter = document_ && page >= 0 && page < document_->pageCount() ? letterAt(page, at, false) : -1;
    const auto word = letter < 0 ? atlas::reader::TextMatch{}
                                 : atlas::reader::wordAt(toU16(document_->getAllText(page).text()), static_cast<std::size_t>(letter));
    if (word.length == 0) {
        emit selected(requestId, {}, {});
        return;
    }
    const QPdfSelection whole = document_->getSelectionAtIndex(page, static_cast<int>(word.start), static_cast<int>(word.length));
    emit selected(requestId, whole.text(), {QVariantMap{{QStringLiteral("page"), page}, {QStringLiteral("rects"), rectsOf(whole)}}});
}

void DocumentTextWorker::readMarks(const QList<TextMark>& marks) {
    QVariantMap texts;
    if (!document_) {
        emit markedText(texts);
        return;
    }
    for (const TextMark& mark : marks) {
        if (mark.page < 0 || mark.page >= document_->pageCount()) continue;
        QStringList lines;
        for (const QRectF& line : mark.lines) {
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

void DocumentTextWorker::selectPage(quint64 requestId, int page) {
    if (!document_ || page < 0 || page >= document_->pageCount()) return;
    const QPdfSelection selection = document_->getAllText(page);
    emit selected(requestId, selection.text(), {QVariantMap{{QStringLiteral("page"), page}, {QStringLiteral("rects"), rectsOf(selection)}}});
}

void DocumentTextWorker::links(int page) {
    if (!document_ || page < 0 || page >= document_->pageCount()) return;
    QVariantList out;
#ifdef ATLAS_HAS_LINK_MODEL
    QPdfLinkModel model;
    model.setDocument(document_);
    model.setPage(page);
    QSet<QString> seen; // Qt PDF can report the same link twice (N2 finding)
    for (int row = 0; row < model.rowCount({}); ++row) {
        const QModelIndex index = model.index(row, 0);
        const QRectF rect = model.data(index, static_cast<int>(QPdfLinkModel::Role::Rectangle)).toRectF();
        const QUrl url = model.data(index, static_cast<int>(QPdfLinkModel::Role::Url)).toUrl();
        const int target = model.data(index, static_cast<int>(QPdfLinkModel::Role::Page)).toInt();
        const QPointF location = rotatedDestination(*document_, target,
            model.data(index, static_cast<int>(QPdfLinkModel::Role::Location)).toPointF(), pageRotations_);
        const QString key = QStringLiteral("%1,%2,%3,%4|%5|%6")
                                .arg(rect.x()).arg(rect.y()).arg(rect.width()).arg(rect.height())
                                .arg(url.toString()).arg(target);
        if (seen.contains(key)) continue;
        seen.insert(key);
        QVariantMap link;
        link.insert(QStringLiteral("rect"), rect);
        link.insert(QStringLiteral("url"), url.toString());
        link.insert(QStringLiteral("page"), url.isValid() && !url.isEmpty() ? -1 : target);
        link.insert(QStringLiteral("location"), location);
        out.push_back(link);
    }
#endif
    emit pageLinks(revision_, page, out);
}

void DocumentTextWorker::wordCount(quint64 requestId) {
    if (!document_) return;
    int words = 0;
    int characters = 0;
    const int count = document_->pageCount();
    for (int page = 0; page < count; ++page) {
        if (QThread::currentThread()->isInterruptionRequested()) return;
        const QString text = document_->getAllText(page).text();
        words += static_cast<int>(atlas::reader::countWords(toU16(text)));
        for (const QChar c : text) {
            if (!c.isSpace()) ++characters;
        }
    }
    emit wordCountReady(requestId, words, characters, count);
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
