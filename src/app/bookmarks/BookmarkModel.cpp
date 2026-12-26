#include "app/bookmarks/BookmarkModel.h"

#include "app/document/QpdfAnnotationReader.h"
#include "app/document/DocumentCapabilityCheck.h"
#include "app/reader/PdfLinks.h"
#include "app/reader/NoteSearch.h"
#include "app/reader/SearchSnippet.h"
#include "core/bookmarks/OutlineSavePlan.h"

#include <QDesktopServices>
#include <QDir>
#include <QUrl>
#include <QColor>
#include <QCoreApplication>
#include <QRegularExpression>
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QRectF>
#include <QSaveFile>
#include <QSet>

#include "core/bookmarks/LocationEnvelope.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <unordered_map>

namespace atlas::app {

namespace {

using bookmarks::BookmarkNode;
using bookmarks::StorageState;

[[nodiscard]] std::string toUtf8(const QString& text) {
    const QByteArray bytes = text.toUtf8();
    return {bytes.constData(), static_cast<std::size_t>(bytes.size())};
}

[[nodiscard]] QString fromUtf8(const std::string& text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

struct Destination final {
    int page{-1};
    double top{};
};

[[nodiscard]] Destination destinationOf(const std::string& location) {
    const auto place = bookmarks::placeOf(location);
    if (!place) return {};
    return {static_cast<int>(place->pageIndex), place->top.value_or(0.0)};
}

// A web or mail address as typed, made whole; empty for one that Atlas would not open.
[[nodiscard]] QString wholeAddress(const QString& typed) {
    QString text = typed.trimmed();
    static const QRegularExpression scheme{QStringLiteral("^[A-Za-z][A-Za-z0-9+.-]*:")};
    static const QRegularExpression mail{QStringLiteral("^[^\\s@/:]+@[^\\s@/:]+\\.[^\\s@/:]+$")};
    static const QRegularExpression port{QStringLiteral("^[^:/]+:\\d+(/|$)")};
    if (mail.match(text).hasMatch()) text.prepend(QStringLiteral("mailto:"));
    else if (!scheme.match(text).hasMatch() || port.match(text).hasMatch()) text.prepend(QStringLiteral("https://"));
    const QUrl url{text, QUrl::TolerantMode};
    const QString kind = url.scheme().toLower();
    const bool web = (kind == QStringLiteral("http") || kind == QStringLiteral("https")) && !url.host().isEmpty();
    if (!url.isValid() || !(web || (kind == QStringLiteral("mailto") && !url.path().isEmpty()))) return {};
    return QString::fromLatin1(url.toEncoded());
}

// {page, fx, fy} from the viewport → an XYZ envelope that keeps the reader's zoom. `fit` ("page",
// "width") and `setZoom` give one; {uri} is a web or mail address, {nothing} a heading.
[[nodiscard]] std::optional<std::string> locationFrom(const QVariantMap& location) {
    if (location.value(QStringLiteral("nothing")).toBool()) return std::string{};
    if (location.contains(QStringLiteral("uri"))) {
        const auto uri = bookmarks::encodeUri(toUtf8(wholeAddress(location.value(QStringLiteral("uri")).toString())));
        return uri.empty() ? std::nullopt : std::optional{uri};
    }
    if (!location.contains(QStringLiteral("page"))) return std::nullopt;
    const int page = location.value(QStringLiteral("page")).toInt();
    if (page < 0) return std::nullopt;
    bookmarks::LocationEnvelope envelope;
    envelope.pdf.pageIndex = static_cast<std::uint32_t>(page);
    envelope.pdf.kind = bookmarks::DestinationKind::xyz;
    const double fx = location.value(QStringLiteral("fx")).toDouble();
    const double fy = location.value(QStringLiteral("fy")).toDouble();
    envelope.pdf.left = std::isfinite(fx) ? std::clamp(fx, 0.0, 1.0) : 0.0;
    envelope.pdf.top = std::isfinite(fy) ? std::clamp(fy, 0.0, 1.0) : 0.0;
    const QString fit = location.value(QStringLiteral("fit")).toString();
    const double zoom = location.value(QStringLiteral("setZoom")).toDouble();
    if (fit == QStringLiteral("page")) {
        envelope.pdf.kind = bookmarks::DestinationKind::fit;
        envelope.pdf.left.reset();
        envelope.pdf.top.reset();
    } else if (fit == QStringLiteral("width")) {
        envelope.pdf.kind = bookmarks::DestinationKind::fitH;
        envelope.pdf.left.reset();
    } else if (fit == QStringLiteral("visible")) {
        envelope.pdf.kind = bookmarks::DestinationKind::fitBH;
        envelope.pdf.left.reset();
    } else if (fit == QStringLiteral("height")) {
        envelope.pdf.kind = bookmarks::DestinationKind::fitV;
        envelope.pdf.top.reset();
    } else if (const QRectF box = location.value(QStringLiteral("box")).toRectF(); fit == QStringLiteral("box") && !box.isEmpty()) {
        const auto inside = [](double value) { return std::clamp(value, 0.0, 1.0); };
        envelope.pdf.kind = bookmarks::DestinationKind::fitR;
        envelope.pdf.left = inside(box.left());
        envelope.pdf.top = inside(box.top());
        envelope.pdf.right = inside(box.right());
        envelope.pdf.bottom = inside(box.bottom());
    } else if (std::isfinite(zoom) && zoom > 0.0 && zoom <= 64.0) {
        envelope.pdf.zoom = zoom;
    }
    if (!bookmarks::validate(envelope.pdf).empty()) return std::nullopt;
    return bookmarks::encodeLocation(envelope);
}

// By bookmark: the view the PDF itself asks for (fit the width, one part of the page), where the
// reader has not given another place. The bookmark kept for editing knows the point alone.
using ExactPlaces = std::unordered_map<std::string, std::string>;
[[nodiscard]] ExactPlaces exactPlaces(const bookmarks::BookmarkEditor& editor, const QVariantList& outline) {
    std::unordered_map<std::string, std::string> byKey;
    for (const auto& item : outline) {
        const QVariantMap entry = item.toMap();
        const QVariantMap action = entry.value(QStringLiteral("action")).toMap();
        if (action.value(QStringLiteral("fit")).toString().isEmpty() || action.value(QStringLiteral("page")) != entry.value(QStringLiteral("page"))) continue;
        if (auto place = locationFrom(action)) byKey.emplace(toUtf8(entry.value(QStringLiteral("key")).toString()), std::move(*place));
    }
    ExactPlaces out;
    if (byKey.empty()) return out;
    for (const auto* node : editor.inOrder()) {
        if (!node->baseKey) continue;
        const auto found = byKey.find(*node->baseKey);
        const auto* source = editor.source(*node);
        if (found != byKey.end() && source != nullptr && source->location == node->location) out.emplace(node->id, found->second);
    }
    return out;
}

[[nodiscard]] QString editKindText(std::optional<bookmarks::EditKind> kind) {
    if (!kind) return {};
    const auto name = bookmarks::editKindName(*kind);
    return QString::fromLatin1(name.data(), static_cast<qsizetype>(name.size()));
}

QString writeBookmarks(const bookmarks::BookmarkEditor& editor, const QVariantList& outline, const std::vector<std::string>& chosen, const QString& format, const QString& scope,
                       const QString& book, const QString& password, const QUrl& target, const QVariantMap& hints, const std::atomic_bool* cancelled) {
    const ExportScope which = scope == QStringLiteral("subtree") ? ExportScope::subtree
                              : scope == QStringLiteral("local") ? ExportScope::localOnly : ExportScope::all;
    const DocumentHints document{hints.value(QStringLiteral("title")).toString(), QFileInfo{book}.fileName(), hints.value(QStringLiteral("pageCount")).toInt()};
    std::vector<annotations::PageFrame> frames; // Foxit writes places as points on the page
    if (format == QStringLiteral("foxit")) frames = QpdfAnnotationReader::read(QpdfInspector::locate(), book, password).frames;
    auto selection = exportSelection(editor.inOrder(), which, chosen);
    const auto exact = exactPlaces(editor, outline);
    std::deque<BookmarkNode> told; // stays where it is while it grows
    for (auto& item : selection) {
        const auto found = exact.find(item->id);
        if (found == exact.end()) continue;
        told.push_back(*item.node);
        told.back().location = found->second;
        item.node = &told.back();
    }
    return writeExport(selection, format, which, document, hints.value(QStringLiteral("pageLabels")).toStringList(), book,
                       target.isLocalFile() ? target.toLocalFile() : target.toString(), cancelled, frames);
}

bookmarks::EditResult prepareImport(bookmarks::BookmarkEditor& editor,
                                    const QVariantList& outline, const std::vector<ImportedBookmark>& pending, const QString& mode,
                                    const std::optional<std::string>& under) {
    std::vector<bookmarks::NewBookmark> items;
    items.reserve(pending.size());
    if (mode == QStringLiteral("merge")) {
        // Skip bookmarks already here (same titles along the path and the same
        // destination); new ones under an existing bookmark go under it.
        struct Here final {
            std::string location, id;
            std::optional<bookmarks::PdfDestination> place;
        };
        std::unordered_map<std::string, std::vector<Here>> existing; // by the titles along the path
        const auto exact = exactPlaces(editor, outline); // a file may tell either
        for (const auto* node : editor.inOrder()) {
            std::string key;
            for (const auto& title : editor.breadcrumb(node->id)) key += title + '\x1f';
            auto& here = existing[key];
            here.push_back({node->location, node->id, bookmarks::placeOf(node->location)});
            if (const auto found = exact.find(node->id); found != exact.end()) here.push_back({found->second, node->id, bookmarks::placeOf(found->second)});
        }
        std::vector<std::string> pathTitles;
        std::vector<std::optional<std::string>> matchedAt; // per level: existing id when duplicate
        std::vector<int> keptLevel;                        // per level: new level when kept, -1 when duplicate
        for (const auto& item : pending) {
            pathTitles.resize(item.level);
            matchedAt.resize(item.level);
            keptLevel.resize(item.level);
            std::string key;
            for (const auto& title : pathTitles) key += title + '\x1f';
            key += item.title + '\x1f';
            const auto& here = existing[key];
            auto found = std::ranges::find(here, item.location, &Here::location);
            if (found == here.end()) {
                if (const auto place = bookmarks::placeOf(item.location))
                    found = std::ranges::find_if(here, [&](const Here& one) { return one.place && bookmarks::samePlace(*one.place, *place); });
            }
            pathTitles.push_back(item.title);
            if (found != here.end()) {
                matchedAt.emplace_back(found->id);
                keptLevel.push_back(-1);
                continue;
            }
            bookmarks::NewBookmark next{item.title, item.location, 0, item.description, item.tags, std::nullopt, item.look};
            if (item.level > 0 && keptLevel.back() >= 0) {
                next.level = static_cast<std::uint32_t>(keptLevel.back() + 1);
            } else if (item.level > 0) {
                next.attachTo = matchedAt.back(); // under the matching bookmark already here
            }
            matchedAt.emplace_back(std::nullopt);
            keptLevel.push_back(static_cast<int>(next.level));
            items.push_back(std::move(next));
        }
        if (items.empty()) {
            return {false, "nothingNew", {}, {}};
        }
    } else {
        for (const auto& item : pending)
            items.push_back({item.title, item.location, item.level, item.description, item.tags, std::nullopt, item.look});
    }
    const auto placement = mode == QStringLiteral("replace") ? bookmarks::BatchPlacement::replace
                                                             : bookmarks::BatchPlacement::after;
    return editor.createBatch(std::move(items), placement, under);
}

} // namespace

BookmarkModel::BookmarkModel(QObject* parent) : QAbstractListModel(parent) {
    retry_.setSingleShot(true);
    retry_.setInterval(5000);
    connect(&retry_, &QTimer::timeout, this, &BookmarkModel::writeNext);
}

BookmarkModel::~BookmarkModel() { cancelExchange(); flushWrites(); }

int BookmarkModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(rows_.size());
}

QHash<int, QByteArray> BookmarkModel::roleNames() const {
    return {
        {NodeIdRole, "nodeId"},         {TitleRole, "title"},   {DepthRole, "depth"},
        {HasChildrenRole, "hasChildren"}, {ExpandedRole, "expanded"}, {StorageRole, "storage"},
        {PageRole, "page"},             {FxRole, "fx"},         {FyRole, "fy"},
        {BreadcrumbRole, "breadcrumb"}, {MatchRole, "match"}, {FoundRole, "found"},   {NotesRole, "notes"},
        {TagsRole, "tags"},             {FromPdfRole, "fromPdf"},
        {ColorRole, "titleColor"},      {BoldRole, "bold"},     {ItalicRole, "italic"},
        {ChosenRole, "chosen"},         {CutRole, "cut"},
    };
}

const BookmarkNode* BookmarkModel::nodeAt(int row) const {
    if (!editor_ || row < 0 || row >= static_cast<int>(rows_.size())) return nullptr;
    return editor_->find(rows_[static_cast<std::size_t>(row)].id);
}

QVariant BookmarkModel::data(const QModelIndex& index, int role) const {
    const auto* node = nodeAt(index.row());
    if (node == nullptr) return {};
    switch (role) {
    case NodeIdRole: return fromUtf8(node->id);
    case TitleRole: return fromUtf8(node->title);
    case DepthRole: return rows_[static_cast<std::size_t>(index.row())].depth;
    case HasChildrenRole: {
        if (!filter_.isEmpty()) return false;
        for (const auto& child : editor_->children(node->id)) {
            const auto* kid = editor_->find(child);
            if (kid != nullptr && isVisibleNode(*kid)) return true;
        }
        return false;
    }
    case ExpandedRole: return filter_.isEmpty() && expanded_.contains(fromUtf8(node->id));
    case StorageRole: {
        const auto name = bookmarks::stateName(node->state);
        return QString::fromLatin1(name.data(), static_cast<qsizetype>(name.size()));
    }
    case PageRole: {
        const auto found = spotOf_.find(node->id);
        return found == spotOf_.end() ? -1 : found->second.page;
    }
    case FxRole:
    case FyRole: {
        const auto place = bookmarks::placeOf(node->location);
        if (!place) return 0.0;
        return (role == FxRole ? place->left : place->top).value_or(0.0);
    }
    case BreadcrumbRole: {
        if (filter_.isEmpty()) return QString{};
        auto titles = editor_->breadcrumb(node->id);
        if (!titles.empty()) titles.pop_back();
        QStringList parts;
        for (const auto& title : titles) parts.push_back(fromUtf8(title));
        return parts;
    }
    case FoundRole: return filter_.isEmpty() ? QVariantMap{} : findInText(fromUtf8(node->title), filter_, {}, true);
    case MatchRole: {
        for (const auto& hit : hits_) {
            if (hit.id != node->id) continue;
            switch (hit.field) {
            case bookmarks::BookmarkField::title: return QStringLiteral("title");
            case bookmarks::BookmarkField::notes: return QStringLiteral("notes");
            case bookmarks::BookmarkField::tag: return QStringLiteral("tag");
            }
        }
        return QString{};
    }
    case NotesRole: return fromUtf8(node->description);
    case TagsRole: {
        QStringList tags;
        for (const auto& tag : node->tags) tags.push_back(fromUtf8(tag));
        return tags;
    }
    case FromPdfRole: return node->baseKey.has_value();
    case ColorRole: return node->look.color == 0 ? QString{} : QColor::fromRgb(node->look.color).name();
    case BoldRole: return node->look.bold;
    case ItalicRole: return node->look.italic;
    case ChosenRole: return chosen_.contains(node->id);
    case CutRole: return cut_.contains(node->id);
    default: return {};
    }
}

void BookmarkModel::setService(BookmarkService* service) {
    if (service_ == service) return;
    service_ = service;
    emit serviceChanged();
}

bool BookmarkModel::busy() const { return writing_ || saving_ || exchanging_ || !writes_.empty(); }

int BookmarkModel::unsavedCount() const {
    if (!editor_ || status_ != QStringLiteral("editable")) return 0;
    int count = 0;
    for (const auto* node : editor_->inOrder()) {
        if (node->state == bookmarks::StorageState::localOnly || node->state == bookmarks::StorageState::pendingEmbed ||
            node->state == bookmarks::StorageState::localOverride)
            ++count;
    }
    return count;
}

QString BookmarkModel::hiddenKey() const {
    if (!editor_ || hiddenCount_ == 0) return {};
    QCryptographicHash hash{QCryptographicHash::Sha256};
    for (const auto* node : editor_->inOrder()) {
        if (node->state == StorageState::locallyHidden) hash.addData(QByteArray::fromStdString(node->id) + '\n');
    }
    return QString::fromLatin1(hash.result().toHex());
}

QVariantMap BookmarkModel::savePreview(bool removeHidden) const {
    if (!editor_) return {{QStringLiteral("refusal"), QStringLiteral("readOnly")}};
    const auto plan = bookmarks::planOutlineSave(editor_->inOrder(), editor_->base(), {removeHidden});
    return {{QStringLiteral("added"), static_cast<int>(plan.added)},
            {QStringLiteral("changed"), static_cast<int>(plan.changed)},
            {QStringLiteral("kept"), static_cast<int>(plan.kept)},
            {QStringLiteral("removed"), static_cast<int>(plan.removed)},
            {QStringLiteral("refusal"), !plan.refusal.empty() ? QString::fromStdString(plan.refusal)
                                        : plan.hasChanges()   ? QString{}
                                                              : QStringLiteral("nothingToSave")}};
}

QString BookmarkModel::exportTo(const QUrl& target, const QString& format, const QString& scope, int row,
                                const QVariantMap& hints) {
    if (!editor_) return QStringLiteral("nothing");
    const auto chosen = affected(row);
    if (scope == QStringLiteral("subtree") && chosen.empty()) return QStringLiteral("noSelection");
    return writeBookmarks(*editor_, lastOutline_, chosen, format, scope, path_, service_ ? service_->passwordFor(path_) : QString{}, target, hints, nullptr);
}

void BookmarkModel::cancelExchange() {
    if (exchangeCancelled_) exchangeCancelled_->store(true);
    ++exchangeGeneration_;
    pendingImport_.clear();
    exchanging_ = false;
    emit statusChanged();
    emit historyChanged();
}

void BookmarkModel::readImportAsync(const QUrl& source) {
    if (!service_ || !editable()) { emit refused(QStringLiteral("readOnly")); return; }
    cancelExchange();
    exchanging_ = true;
    exchangeCancelled_ = std::make_shared<std::atomic_bool>(false);
    const auto token = exchangeCancelled_;
    const auto request = exchangeGeneration_;
    const auto bookName = QFileInfo{path_}.fileName();
    const QPointer<BookmarkModel> self{this};
    emit statusChanged();
    emit historyChanged();
    service_->exchangeWork([self, token, request, source, bookName, book = path_, password = service_->passwordFor(path_)] {
        ImportResult result;
        QFile file{source.isLocalFile() ? source.toLocalFile() : source.toString()};
        if (token->load()) return;
        if (!file.open(QIODevice::ReadOnly)) result.error = QStringLiteral("unreadable");
        else if (file.size() > kMaxImportBytes) result.error = QStringLiteral("tooLarge");
        else {
            // Bound the read even if another process grows the file after size().
            const auto bytes = file.read(kMaxImportBytes + 1);
            if (file.error() != QFileDevice::NoError) result.error = QStringLiteral("unreadable");
            else if (token->load()) return;
            else if (isFoxitBookmarks(bytes)) {
                const PdfAnnotations pdf = QpdfAnnotationReader::read(QpdfInspector::locate(), book, password);
                if (pdf.frames.empty()) result.error = QStringLiteral("pdfUnread");
                else result = importFoxit(bytes, pdf.frames);
            } else result = importJson(bytes);
        }
        if (token->load()) return;
        QVariantMap info{{QStringLiteral("ok"), result.ok}, {QStringLiteral("error"), result.error}};
        if (result.ok) {
            QStringList tops;
            for (const auto& item : result.items)
                if (item.level == 0 && tops.size() < 5) tops << QString::fromStdString(item.title);
            info.insert(QStringLiteral("count"), static_cast<int>(result.items.size()));
            info.insert(QStringLiteral("topTitles"), tops);
            info.insert(QStringLiteral("title"), result.hints.title);
            info.insert(QStringLiteral("fileName"), result.hints.fileName);
            info.insert(QStringLiteral("exportedUtc"), result.exportedUtc);
            info.insert(QStringLiteral("sameBook"), result.hints.fileName.isEmpty() ||
                        result.hints.fileName.compare(bookName, Qt::CaseInsensitive) == 0);
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(),
            [self, token, request, info, items = std::move(result.items)]() mutable {
                if (!self || token->load() || self->exchangeGeneration_ != request) return;
                self->pendingImport_ = std::move(items);
                self->exchanging_ = false;
                emit self->statusChanged();
                emit self->historyChanged();
                emit self->importRead(info);
            }, Qt::QueuedConnection);
    });
}

void BookmarkModel::exportAsync(const QUrl& target, const QString& format, const QString& scope, int row,
                                const QVariantMap& hints) {
    if (!service_ || !editor_ || saving_ || exchanging_) { emit refused(QStringLiteral("readOnly")); return; }
    const auto chosen = affected(row);
    if (scope == QStringLiteral("subtree") && chosen.empty()) { emit exportFinished(QStringLiteral("noSelection"), target); return; }
    cancelExchange();
    // An immutable snapshot keeps edits/history on the interface thread isolated.
    const auto snapshot = std::make_shared<bookmarks::BookmarkEditor>(*editor_);
    const auto source = path_;
    exchanging_ = true;
    exchangeCancelled_ = std::make_shared<std::atomic_bool>(false);
    const auto token = exchangeCancelled_;
    const auto request = exchangeGeneration_;
    const QPointer<BookmarkModel> self{this};
    emit statusChanged();
    emit historyChanged();
    service_->exchangeWork([self, token, request, snapshot, outline = lastOutline_, source, password = service_->passwordFor(path_), target, format, scope, chosen, hints] {
        if (token->load()) return;
        const QString error = writeBookmarks(*snapshot, outline, chosen, format, scope, source, password, target, hints, token.get());
        if (token->load()) return;
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, token, request, error, target] {
            if (!self || token->load() || self->exchangeGeneration_ != request) return;
            self->exchanging_ = false;
            emit self->statusChanged();
            emit self->historyChanged();
            emit self->exportFinished(error, target);
        }, Qt::QueuedConnection);
    });
}

void BookmarkModel::applyImportAsync(const QString& mode, int row) {
    if (!service_ || !editor_ || !editable() || pendingImport_.empty() || busy()) {
        emit refused(QStringLiteral("readOnly")); return;
    }
    std::optional<std::string> under;
    if (mode == QStringLiteral("under")) {
        const auto* node = nodeAt(row);
        if (!node) { emit refused(QStringLiteral("noSelection")); return; }
        under = node->id;
    }
    auto snapshot = std::make_shared<bookmarks::BookmarkEditor>(*editor_);
    auto items = std::move(pendingImport_);
    exchanging_ = true;
    exchangeCancelled_ = std::make_shared<std::atomic_bool>(false);
    const auto token = exchangeCancelled_;
    const auto request = ++exchangeGeneration_;
    const QPointer<BookmarkModel> self{this};
    emit statusChanged();
    emit historyChanged();
    service_->exchangeWork([self, token, request, snapshot, outline = lastOutline_, items = std::move(items), mode, under]() mutable {
        if (token->load()) return;
        auto result = prepareImport(*snapshot, outline, items, mode, under);
        if (token->load()) return;
        QMetaObject::invokeMethod(QCoreApplication::instance(),
            [self, token, request, snapshot, result = std::move(result)]() mutable {
                if (!self || token->load() || self->exchangeGeneration_ != request) return;
                self->exchanging_ = false;
                emit self->statusChanged();
                emit self->historyChanged();
                if (!result.ok) { emit self->refused(QString::fromStdString(result.reason)); return; }
                *self->editor_ = std::move(*snapshot);
                const auto id = result.nodeId;
                const int first = self->run(std::move(result), id);
                emit self->importApplied(first);
            }, Qt::QueuedConnection);
    });
}

QVariantMap BookmarkModel::readImport(const QUrl& source) {
    pendingImport_.clear();
    QFile file{source.isLocalFile() ? source.toLocalFile() : source.toString()};
    if (!file.open(QIODevice::ReadOnly)) return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), QStringLiteral("unreadable")}};
    if (file.size() > kMaxImportBytes) return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), QStringLiteral("tooLarge")}};
    auto result = importJson(file.readAll());
    if (!result.ok) return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), result.error}};
    QStringList tops;
    for (const auto& item : result.items) {
        if (item.level == 0 && tops.size() < 5) tops << QString::fromStdString(item.title);
    }
    const bool sameBook = result.hints.fileName.isEmpty() ||
                          result.hints.fileName.compare(QFileInfo{path_}.fileName(), Qt::CaseInsensitive) == 0;
    const int count = static_cast<int>(result.items.size());
    pendingImport_ = std::move(result.items);
    return {{QStringLiteral("ok"), true},
            {QStringLiteral("count"), count},
            {QStringLiteral("topTitles"), tops},
            {QStringLiteral("title"), result.hints.title},
            {QStringLiteral("fileName"), result.hints.fileName},
            {QStringLiteral("exportedUtc"), result.exportedUtc},
            {QStringLiteral("sameBook"), sameBook}};
}

int BookmarkModel::applyImport(const QString& mode, int row) {
    if (!editable() || !editor_ || pendingImport_.empty()) {
        emit refused(QStringLiteral("readOnly"));
        return -1;
    }
    std::optional<std::string> under;
    if (mode == QStringLiteral("under")) {
        const auto* node = nodeAt(row);
        if (!node) { emit refused(QStringLiteral("noSelection")); return -1; }
        under = node->id;
    }
    auto result = prepareImport(*editor_, lastOutline_, pendingImport_, mode, under);
    const auto id = result.nodeId;
    const int first = run(std::move(result), id);
    if (first >= 0) pendingImport_.clear();
    return first;
}

void BookmarkModel::saveCopy(const QUrl& target, bool removeHidden, AnnotationDocument* comments, bool flatten) {
    if (!editor_ || !service_ || !editable()) {
        emit refused(QStringLiteral("readOnly"));
        return;
    }
    SafeSaveInput input;
    input.path = path_;
    input.documentId = documentId_;
    for (const auto* node : editor_->inOrder()) input.nodes.push_back(*node);
    input.base = editor_->base();
    input.options.removeHidden = removeHidden;
    input.flatten = flatten;
    const QString path = target.isLocalFile() ? target.toLocalFile() : target.toString();
    saving_ = true;
    emit statusChanged();
    const auto finish = [this, asked = attached_, path](bool ok, const QString& reason) {
        if (asked != attached_) return;
        saving_ = false;
        emit statusChanged();
        emit copySaved(ok, reason, path);
    };
    if (comments == nullptr) {
        service_->saveCopy(std::move(input), path, this, [finish](SafeSaveOutcome outcome) { finish(outcome.ok, outcome.reason); });
        return;
    }
    comments->beginSave([self = QPointer<BookmarkModel>{this}, asked = attached_, comments = QPointer<AnnotationDocument>{comments},
                         input = std::move(input), path, finish](std::optional<annotations::SaveSnapshot> work) {
        if (comments && (!work || work->refusal.empty())) comments->endSave(false); // the copy has its own list: editing goes on
        if (!self || asked != self->attached_ || !self->service_) return;
        if (work && !work->refusal.empty()) {
            finish(false, QString::fromStdString(work->refusal));
            return;
        }
        SafeSaveInput with = input;
        if (work) with.comments = SaveComments{std::move(*work), nullptr};
        self->service_->saveCopy(std::move(with), path, self,
                                 [finish](SafeSaveOutcome outcome) { finish(outcome.ok, outcome.reason); });
    });
}

void BookmarkModel::save(bool removeHidden, AnnotationDocument* comments) {
    if (!editable() || !editor_ || !service_ || documentId_.empty()) {
        emit refused(QStringLiteral("readOnly"));
        return;
    }
    queuedSave_ = QueuedSave{removeHidden, comments, std::nullopt, comments == nullptr};
    emit statusChanged();
    emit historyChanged();
    if (comments == nullptr) {
        startQueuedSave();
        return;
    }
    comments->beginSave([self = QPointer<BookmarkModel>{this}, asked = generation_,
                         comments = QPointer<AnnotationDocument>{comments}](std::optional<annotations::SaveSnapshot> work) {
        if (!self || asked != self->generation_ || !self->queuedSave_) {
            if (comments && (!work || work->refusal.empty())) comments->endSave(false);
            return;
        }
        self->queuedSave_->work = std::move(work);
        self->queuedSave_->ready = true;
        self->startQueuedSave();
    });
}

// Bookmark edits still on their way to storage go first.
void BookmarkModel::startQueuedSave() {
    if (!queuedSave_ || !queuedSave_->ready || writing_ || !writes_.empty()) return;
    QueuedSave save = std::move(*queuedSave_);
    queuedSave_.reset();
    if (save.work && !save.work->refusal.empty()) {
        dropSave(save, QString::fromStdString(save.work->refusal));
        return;
    }
    startSave(std::move(save));
}

void BookmarkModel::dropSave(const QueuedSave& save, const QString& reason) {
    emit statusChanged();
    emit historyChanged();
    emit saveFinished(false, reason, false, 0, 0, 0);
    // Only what this save held: a refused one may have met another save at work.
    if (save.comments && save.ready && (!save.work || save.work->refusal.empty())) save.comments->endSave(false);
}

void BookmarkModel::startSave(QueuedSave save) {
    SafeSaveInput input;
    input.path = path_;
    input.documentId = documentId_;
    input.overlayRevision = editor_->revision();
    for (const auto* node : editor_->inOrder()) input.nodes.push_back(*node);
    input.base = editor_->base();
    input.options.removeHidden = save.removeHidden;
    if (save.work) input.comments = SaveComments{std::move(*save.work), nullptr};
    saving_ = true;
    emit statusChanged();
    emit historyChanged();
    const auto generation = generation_;
    service_->save(std::move(input), this, [this, generation, comments = save.comments](SafeSaveOutcome outcome) {
        if (generation != generation_) {
            if (comments) comments->endSave(outcome.pdfChanged);
            return;
        }
        const auto finish = [this, outcome, comments] {
            saving_ = false;
            if (outcome.reason == QStringLiteral("recoveryRequired"))
                setStatus(QStringLiteral("readOnly"), QStringLiteral("recoveryRequired"));
            emit statusChanged();
            emit historyChanged();
            // The page view starts on the new file first, then the comments follow.
            emit saveFinished(outcome.ok, outcome.reason, outcome.pdfChanged, static_cast<int>(outcome.plan.added),
                              static_cast<int>(outcome.plan.changed), static_cast<int>(outcome.plan.removed));
            if (comments) comments->endSave(outcome.pdfChanged);
        };
        if (!outcome.ok && !outcome.pdfChanged) {
            finish();
            return;
        }
        // The PDF changed: show exactly what is stored now (undo history starts over).
        service_->reload(documentId_, this, [this, generation, finish, comments, outcome](std::optional<bookmarks::OverlaySnapshot> snapshot) {
            if (generation != generation_) {
                if (comments) comments->endSave(true);
                return;
            }
            // The list and what its bookmarks do belong together.
            if (outcome.ok) lastOutline_ = snapshot ? outcome.outline : QVariantList{};
            if (snapshot) {
                adoptSnapshot(std::move(snapshot->nodes), std::move(snapshot->base), snapshot->revision);
            } else {
                // Saved, but the list here is the one from before: nothing may build on it.
                setStatus(QStringLiteral("readOnly"), QStringLiteral("storageError"));
            }
            finish();
        });
    });
}
bool BookmarkModel::canUndo() const { return editable() && editor_ && editor_->canUndo(); }
bool BookmarkModel::canRedo() const { return editable() && editor_ && editor_->canRedo(); }
QString BookmarkModel::undoKind() const { return editor_ ? editKindText(editor_->undoKind()) : QString{}; }
QString BookmarkModel::redoKind() const { return editor_ ? editKindText(editor_->redoKind()) : QString{}; }
int BookmarkModel::totalCount() const { return editor_ ? static_cast<int>(editor_->size()) : 0; }

void BookmarkModel::setStatus(const QString& status, const QString& reason) {
    if (status_ == status && statusReason_ == reason) return;
    status_ = status;
    statusReason_ = reason;
    emit statusChanged();
    emit historyChanged();
}

void BookmarkModel::attach(const QString& path, const QVariantList& outline, int pageCount) {
    detach();
    path_ = path;
    ++generation_;
    setStatus(QStringLiteral("loading"), {});
    lastOutline_ = outline;
    unfold_ = true;
    if (!service_) {
        // No storage (tests or a failed profile): the PDF's outline, read-only.
        auto base = baseFromOutline(outline, "unsaved");
        std::vector<BookmarkNode> nodes;
        if (base) nodes = bookmarks::embeddedNodesFromBase("unsaved", *base);
        adoptSnapshot(std::move(nodes), std::move(base), 0);
        setStatus(QStringLiteral("readOnly"), QStringLiteral("storageError"));
        return;
    }
    pageCount_ = pageCount;
    open(BookmarkService::OpenChoice::ask);
}

void BookmarkModel::followPdf() {
    if (path_.isEmpty() || !service_ || busy() || saving() || recovering_) return;
    ++generation_;
    setStatus(QStringLiteral("loading"), {});
    open(BookmarkService::OpenChoice::followPdf);
}

void BookmarkModel::answerDifferentBook(const QString& answer) {
    if (statusReason_ != QStringLiteral("differentBook") || !service_) return;
    const bool same = answer == QStringLiteral("same");
    if (!same && answer != QStringLiteral("another")) return;
    ++generation_;
    setStatus(QStringLiteral("loading"), {});
    open(same ? BookmarkService::OpenChoice::followPdf : BookmarkService::OpenChoice::anotherBook);
}

void BookmarkModel::resolveRecovery(const QString& choice) {
    if (!service_ || saving_ || path_.isEmpty() || documentId_.empty() || statusReason_ != QStringLiteral("recoveryRequired") ||
        (choice != QStringLiteral("keep") && choice != QStringLiteral("restore"))) return;
    const auto which = choice == QStringLiteral("restore") ? RecoveryChoice::restoreOriginal : RecoveryChoice::keepCurrent;
    const auto generation = ++generation_;
    setStatus(QStringLiteral("loading"), {});
    service_->resolveRecovery(path_, documentId_, which, this, [this, generation](QString result) {
        if (generation != generation_) return;
        emit recoveryResolved(result);
        if (result == QStringLiteral("kept")) {
            setStatus(QStringLiteral("readOnly"), QStringLiteral("recoveredReopen"));
        } else if (result == QStringLiteral("restored")) {
            setStatus(QStringLiteral("readOnly"), QStringLiteral("recoveredReopen"));
        } else {
            setStatus(QStringLiteral("readOnly"), QStringLiteral("recoveryRequired"));
        }
    });
}

bool BookmarkModel::showBackups() const {
    if (!service_ || documentId_.empty()) return false;
    const QString folder = service_->backupFolder(documentId_);
    return QDir{folder}.exists() && QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}

void BookmarkModel::open(BookmarkService::OpenChoice choice) {
    const auto generation = generation_;
    service_->open(path_, lastOutline_, pageCount_, this, [this, generation](BookmarkOpenResult result) {
        if (generation != generation_) return;
        using Status = BookmarkOpenResult::Status;
        libraryId_ = result.documentId;
        if (result.status == Status::recoveryRequired || result.status == Status::recoveredReopen) {
            documentId_ = result.documentId;
            adoptSnapshot(std::move(result.snapshot.nodes), std::move(result.snapshot.base), result.snapshot.revision);
            setStatus(QStringLiteral("readOnly"), result.status == Status::recoveryRequired
                      ? QStringLiteral("recoveryRequired") : QStringLiteral("recoveredReopen"));
            return;
        }
        if (result.status == Status::editable) {
            documentId_ = result.documentId;
            outlineChangedOutside_ = result.adoption == bookmarks::BaseAdoption::needsReconcile;
            reconcileInfo_.clear();
            const auto& r = result.reconciled;
            if (r.done && (r.added + r.updated + r.removed + r.conflicts) > 0) {
                reconcileInfo_ = {{QStringLiteral("done"), true}, {QStringLiteral("added"), r.added},
                                  {QStringLiteral("updated"), r.updated}, {QStringLiteral("removed"), r.removed},
                                  {QStringLiteral("conflicts"), r.conflicts}};
            } else if (!r.held.empty()) {
                reconcileInfo_ = {{QStringLiteral("done"), false}, {QStringLiteral("held"), QString::fromStdString(r.held)},
                                  {QStringLiteral("removed"), r.removed}};
            }
            adoptSnapshot(std::move(result.snapshot.nodes), std::move(result.snapshot.base),
                          result.snapshot.revision);
            setStatus(QStringLiteral("editable"), {});
            return;
        }
        std::vector<BookmarkNode> nodes;
        if (result.base) nodes = bookmarks::embeddedNodesFromBase("read-only", *result.base);
        adoptSnapshot(std::move(nodes), result.base, 0);
        const QString reason = result.status == Status::notInLibrary ? QStringLiteral("notInLibrary")
                               : result.status == Status::ambiguous  ? QStringLiteral("ambiguous")
                               : result.status == Status::differentBook ? QStringLiteral("differentBook")
                               : result.status == Status::outlineUnsupported
                                   ? QStringLiteral("outlineUnsupported")
                               : result.status == Status::partMissing ? QStringLiteral("partMissing")
                                   : QStringLiteral("storageError");
        setStatus(QStringLiteral("readOnly"), reason);
    }, choice);
}

int BookmarkModel::conflictCount() const {
    if (!editor_) return 0;
    int count = 0;
    for (const auto* node : editor_->inOrder()) count += node->state == bookmarks::StorageState::conflict ? 1 : 0;
    return count;
}

void BookmarkModel::dismissReconcileInfo() {
    if (reconcileInfo_.isEmpty()) return;
    reconcileInfo_.clear();
    emit statusChanged();
}

int BookmarkModel::resolveConflict(int row, bool keepMine) {
    const auto* node = nodeAt(row);
    if (!editable() || node == nullptr) {
        emit refused(QStringLiteral("readOnly"));
        return -1;
    }
    const auto id = node->id;
    const int result = run(editor_->resolveConflict(id, keepMine), id);
    emit countsChanged();
    return result;
}

void BookmarkModel::flushWrites() {
    // Queued saves still go to disk, in order, after the tab lets go.
    if (service_ && !documentId_.empty()) {
        for (auto& pending : writes_) {
            service_->write(documentId_, pending.expectedRevision, std::move(pending.change), service_,
                            [](BookmarkWriteResult) {});
        }
    }
    writes_.clear();
}

void BookmarkModel::detach() {
    cancelExchange();
    flushWrites();
    ++generation_;
    beginResetModel();
    rows_.clear();
    editor_.reset();
    search_.reset();
    hits_.clear();
    spotOf_.clear();
    expanded_.clear();
    chosen_.clear();
    cut_.clear();
    endResetModel();
    emit chosenChanged();
    documentId_.clear();
    libraryId_.clear();
    path_.clear();
    writes_.clear();
    if (const auto dropped = std::exchange(queuedSave_, std::nullopt); dropped && dropped->comments && dropped->ready && (!dropped->work || dropped->work->refusal.empty()))
        dropped->comments->endSave(false);
    retry_.stop();
    setNotStored(false);
    saving_ = false;
    writing_ = false;
    recovering_ = false;
    ++attached_;
    outlineChangedOutside_ = false;
    reconcileInfo_.clear();
    hiddenCount_ = 0;
    if (!currentId_.isEmpty()) {
        currentId_.clear();
        emit currentIdChanged();
    }
    setStatus(QStringLiteral("none"), {});
    emit countsChanged();
}

void BookmarkModel::adoptSnapshot(std::vector<BookmarkNode> nodes, std::optional<bookmarks::BaseSnapshot> base,
                                  std::int64_t revision) {
    const std::string documentId = documentId_.empty() ? std::string{"read-only"} : documentId_;
    if (editor_) editor_->reset(std::move(nodes), std::move(base), revision);
    else editor_ = std::make_unique<bookmarks::BookmarkEditor>(documentId, std::move(nodes), std::move(base), revision);
    spotOf_.clear();
    for (const auto* node : editor_->inOrder()) {
        const auto spot = destinationOf(node->location);
        spotOf_[node->id] = {spot.page, spot.top};
    }
    if (std::exchange(unfold_, false)) {
        QSet<QString> open; // as the file says
        for (const auto& entry : lastOutline_) {
            const QVariantMap read = entry.toMap();
            if (read.value(QStringLiteral("open")).toBool()) open.insert(read.value(QStringLiteral("key")).toString());
        }
        for (const auto* node : editor_->inOrder())
            if (node->baseKey && open.contains(fromUtf8(*node->baseKey))) expanded_.insert(fromUtf8(node->id));
    }
    searchStale_ = true;
    beginResetModel();
    rows_.clear();
    endResetModel();
    rebuildRows();
    emit historyChanged();
}

bool BookmarkModel::isVisibleNode(const BookmarkNode& node) const {
    return showHidden_ || node.state != StorageState::locallyHidden;
}

void BookmarkModel::rebuildSearch() {
    if (!editor_) return;
    if (searchStale_) {
        search_ = std::make_unique<bookmarks::BookmarkSearchIndex>(editor_->inOrder());
        searchStale_ = false;
    }
    hits_ = filter_.isEmpty() ? std::vector<bookmarks::BookmarkHit>{}
                              : search_->find(toUtf8(filter_), editor_->size(), showHidden_);
}

void BookmarkModel::rebuildRows(bool contentChanged) {
    std::vector<Row> next;
    if (editor_) {
        next.reserve(editor_->size());
        if (!filter_.isEmpty()) {
            rebuildSearch();
            next.reserve(hits_.size());
            for (const auto& hit : hits_) next.push_back({hit.id, 0});
        } else {
            // Depth first through expanded, visible nodes.
            std::vector<std::pair<const std::vector<std::string>*, std::size_t>> stack{
                {&editor_->children(std::nullopt), 0}};
            while (!stack.empty()) {
                auto& [list, at] = stack.back();
                if (at >= list->size()) {
                    stack.pop_back();
                    continue;
                }
                const auto& id = (*list)[at++];
                const auto* node = editor_->find(id);
                if (node == nullptr || !isVisibleNode(*node)) continue;
                const int depth = static_cast<int>(stack.size()) - 1;
                next.push_back({id, depth});
                if (expanded_.contains(fromUtf8(id))) stack.emplace_back(&editor_->children(id), 0);
            }
        }
    }

    // What is not in the list any more is not chosen, and what is gone is not cut.
    if (!chosen_.empty()) {
        std::unordered_set<std::string> kept;
        for (const auto& item : next) if (chosen_.contains(item.id)) kept.insert(item.id);
        if (kept.size() != chosen_.size()) {
            chosen_ = std::move(kept);
            emit chosenChanged();
        }
    }
    std::erase_if(cut_, [this](const std::string& id) { return !editor_ || editor_->find(id) == nullptr; });

    // Keep the unchanged head and tail so the list keeps its place and focus.
    const auto same = [](const Row& a, const Row& b) { return a.id == b.id && a.depth == b.depth; };
    std::size_t head = 0;
    while (head < rows_.size() && head < next.size() && same(rows_[head], next[head])) ++head;
    std::size_t tail = 0;
    while (tail < rows_.size() - head && tail < next.size() - head &&
           same(rows_[rows_.size() - 1 - tail], next[next.size() - 1 - tail])) {
        ++tail;
    }
    const auto oldMiddle = rows_.size() - head - tail;
    const auto newMiddle = next.size() - head - tail;
    if (oldMiddle > 0) {
        beginRemoveRows({}, static_cast<int>(head), static_cast<int>(head + oldMiddle - 1));
        rows_.erase(rows_.begin() + static_cast<std::ptrdiff_t>(head),
                    rows_.begin() + static_cast<std::ptrdiff_t>(head + oldMiddle));
        endRemoveRows();
    }
    if (newMiddle > 0) {
        beginInsertRows({}, static_cast<int>(head), static_cast<int>(head + newMiddle - 1));
        rows_.insert(rows_.begin() + static_cast<std::ptrdiff_t>(head),
                     next.begin() + static_cast<std::ptrdiff_t>(head),
                     next.begin() + static_cast<std::ptrdiff_t>(head + newMiddle));
        endInsertRows();
    }
    if (!rows_.empty()) emit dataChanged(index(0), index(static_cast<int>(rows_.size()) - 1));
    if (contentChanged) {
        updateCounts();
        updateCurrent();
    } else {
        emit countsChanged(); // expansion changes, content and reading position do not
    }
}

void BookmarkModel::updateCounts() {
    int hidden = 0;
    if (editor_) {
        for (const auto* node : editor_->inOrder()) {
            if (node->state == StorageState::locallyHidden) ++hidden;
        }
    }
    hiddenCount_ = hidden;
    emit countsChanged();
}

void BookmarkModel::updateCurrent() {
    // The bookmark whose destination is the last one at or before the reading
    // position (a little slack for rounding); later in reading order wins ties.
    QString best;
    if (editor_ && currentPage_ >= 0) {
        Spot bestSpot;
        for (const auto* node : editor_->inOrder()) {
            if (!isVisibleNode(*node)) continue;
            const auto found = spotOf_.find(node->id);
            if (found == spotOf_.end() || found->second.page < 0) continue;
            const auto& spot = found->second;
            const bool reached = spot.page < currentPage_ || (spot.page == currentPage_ && spot.top <= currentFy_ + 0.02);
            if (!reached) continue;
            const bool later = spot.page > bestSpot.page || (spot.page == bestSpot.page && spot.top >= bestSpot.top);
            if (best.isEmpty() || later) {
                best = fromUtf8(node->id);
                bestSpot = spot;
            }
        }
    }
    if (best == currentId_) return;
    currentId_ = best;
    emit currentIdChanged();
}

void BookmarkModel::setFilter(const QString& filter) {
    if (filter_ == filter) return;
    filter_ = filter;
    emit filterChanged();
    rebuildRows();
}

void BookmarkModel::setShowHidden(bool show) {
    if (showHidden_ == show) return;
    showHidden_ = show;
    emit showHiddenChanged();
    rebuildRows();
}

void BookmarkModel::setCurrentPage(int page) {
    if (currentPage_ == page) return;
    currentPage_ = page;
    emit currentPageChanged();
    updateCurrent();
}

void BookmarkModel::setPosition(int page, qreal fy) {
    const double clamped = std::isfinite(fy) ? std::clamp(static_cast<double>(fy), 0.0, 1.0) : 0.0;
    if (currentPage_ == page && std::abs(currentFy_ - clamped) < 1e-4) return;
    const bool pageChanged = currentPage_ != page;
    currentPage_ = page;
    currentFy_ = clamped;
    if (pageChanged) emit currentPageChanged();
    updateCurrent();
}

QVariantList BookmarkModel::chapters() const {
    QVariantList result;
    if (!editor_) return result;
    const auto nodes = editor_->inOrder();
    std::vector<const bookmarks::BookmarkNode*> tops;
    for (const auto* node : nodes) {
        if (!node->parentId && node->state != bookmarks::StorageState::locallyHidden) tops.push_back(node);
    }
    const std::optional<std::string> under = tops.size() == 1 ? std::optional{tops.front()->id} : std::nullopt;
    for (const auto* node : nodes) {
        const auto place = bookmarks::placeOf(node->location);
        if (node->state == bookmarks::StorageState::locallyHidden || node->parentId != under || !place) continue;
        result.append(QVariantMap{{QStringLiteral("page"), static_cast<int>(place->pageIndex)}, {QStringLiteral("title"), fromUtf8(node->title)}});
    }
    return result;
}

QVariantList BookmarkModel::searchBookmarks(const QString& text, int flags) const {
    return editor_ && !text.trimmed().isEmpty() ? bookmarksWith(editor_->inOrder(), text, reader::searchOptions(flags)) : QVariantList{};
}

QVariantList BookmarkModel::findBookmarks(const QString& text, int limit) {
    QVariantList result;
    if (!editor_ || text.trimmed().isEmpty()) return result;
    if (searchStale_ || !search_) {
        search_ = std::make_unique<bookmarks::BookmarkSearchIndex>(editor_->inOrder());
        searchStale_ = false;
    }
    const auto hits = search_->find(toUtf8(text), static_cast<std::size_t>(std::clamp(limit, 1, 50)), false);
    for (const auto& hit : hits) {
        const auto* node = editor_->find(hit.id);
        if (node == nullptr) continue;
        auto titles = editor_->breadcrumb(node->id);
        if (!titles.empty()) titles.pop_back();
        QStringList crumbs;
        for (const auto& title : titles) crumbs.push_back(fromUtf8(title));
        const auto place = bookmarks::placeOf(node->location);
        result.append(QVariantMap{{QStringLiteral("nodeId"), fromUtf8(node->id)},
                                  {QStringLiteral("title"), fromUtf8(node->title)},
                                  {QStringLiteral("breadcrumb"), crumbs.join(QStringLiteral(" › "))},
                                  {QStringLiteral("page"), place ? static_cast<int>(place->pageIndex) : -1},
                                  {QStringLiteral("fx"), place ? place->left.value_or(0.0) : 0.0},
                                  {QStringLiteral("fy"), place ? place->top.value_or(0.0) : 0.0}});
    }
    return result;
}

void BookmarkModel::toggle(int row) {
    const auto* node = nodeAt(row);
    if (node == nullptr) return;
    setExpanded(row, !expanded_.contains(fromUtf8(node->id)));
}

void BookmarkModel::setExpanded(int row, bool open) {
    const auto* node = nodeAt(row);
    if (node == nullptr || !filter_.isEmpty()) return;
    const QString id = fromUtf8(node->id);
    if (open == expanded_.contains(id)) return;
    if (open) expanded_.insert(id);
    else expanded_.remove(id);
    rebuildRows();
}

QString BookmarkModel::lastNodeIdForQa() const {
    if (!editor_) return {};
    const auto order = editor_->inOrder();
    return order.empty() ? QString{} : QString::fromStdString(order.back()->id);
}

void BookmarkModel::expandAll() {
    if (!editor_) return;
    for (const auto* node : editor_->inOrder()) {
        if (!editor_->children(node->id).empty()) expanded_.insert(fromUtf8(node->id));
    }
    rebuildRows(false);
}

void BookmarkModel::collapseAll() {
    expanded_.clear();
    rebuildRows(false);
}

void BookmarkModel::expandTo(int level) {
    if (!editor_) return;
    expanded_.clear();
    std::vector<std::string> open;
    for (const auto& id : editor_->children(std::nullopt)) open.push_back(id);
    for (int depth = 1; depth < level && !open.empty(); ++depth) {
        std::vector<std::string> next;
        for (const auto& id : open) {
            const auto& inside = editor_->children(id);
            if (inside.empty()) continue;
            expanded_.insert(fromUtf8(id));
            next.insert(next.end(), inside.begin(), inside.end());
        }
        open = std::move(next);
    }
    rebuildRows(false);
}

bool BookmarkModel::pageHasBookmark(int page) const {
    return std::ranges::any_of(spotOf_, [&](const auto& spot) {
        if (spot.second.page != page) return false;
        const auto* node = editor_ ? editor_->find(spot.first) : nullptr;
        return node != nullptr && node->state != bookmarks::StorageState::locallyHidden;
    });
}

int BookmarkModel::rowOf(const QString& id) const {
    const auto key = toUtf8(id);
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        if (rows_[i].id == key) return static_cast<int>(i);
    }
    return -1;
}

QVariantMap BookmarkModel::get(int row) const {
    QVariantMap result;
    if (nodeAt(row) == nullptr) return result;
    const auto names = roleNames();
    for (auto it = names.cbegin(); it != names.cend(); ++it) {
        result.insert(QString::fromLatin1(it.value()), data(index(row), it.key()));
    }
    return result;
}

int BookmarkModel::reveal(const QString& id) {
    if (!editor_) return -1;
    const auto* node = editor_->find(toUtf8(id));
    if (node == nullptr) return -1;
    bool changed = false;
    for (auto parent = node->parentId; parent;) {
        changed = !expanded_.contains(fromUtf8(*parent)) || changed;
        expanded_.insert(fromUtf8(*parent));
        const auto* up = editor_->find(*parent);
        parent = up == nullptr ? std::nullopt : up->parentId;
    }
    if (changed) rebuildRows(false);
    return rowOf(id);
}

int BookmarkModel::run(bookmarks::EditResult result, const std::string& focusId) {
    if (!result.ok) {
        emit refused(QString::fromStdString(result.reason));
        return -1;
    }
    for (const auto& node : result.change.upserts) {
        const auto spot = destinationOf(node.location);
        spotOf_[node.id] = {spot.page, spot.top};
    }
    for (const auto& id : result.change.removals) spotOf_.erase(id);
    searchStale_ = true;
    persist(result);
    rebuildRows();
    emit historyChanged();
    return focusId.empty() ? -1 : reveal(fromUtf8(focusId));
}

void BookmarkModel::persist(const bookmarks::EditResult& result) {
    const auto expected = editor_->revision();
    if (result.change.empty()) {
        editor_->confirm(expected);
        return;
    }
    // Confirm at once with the revision this change will produce; the write
    // follows on the worker in order.
    editor_->confirm(expected + 1);
    writes_.push_back({expected, {result.change.upserts, result.change.removals, result.change.restores}, {}});
    emit storedChanged();
    writeNext();
}

void BookmarkModel::setNotStored(bool failed) {
    if (notStored_ == failed) return;
    notStored_ = failed;
    emit storedChanged();
}

QVariantMap BookmarkModel::actionOf(int row) const {
    const auto* node = nodeAt(row);
    if (node == nullptr) return {};
    if (const auto uri = bookmarks::uriOf(node->location))
        return checkedAction({{QStringLiteral("kind"), QStringLiteral("uri")}, {QStringLiteral("target"), fromUtf8(*uri)}}, path_);
    QVariantMap place;
    if (const auto to = bookmarks::placeOf(node->location)) {
        using Kind = bookmarks::DestinationKind;
        const QString fit = to->kind == Kind::fitH ? QStringLiteral("width") : to->kind == Kind::fitBH ? QStringLiteral("visible")
                            : to->kind == Kind::fitV || to->kind == Kind::fitBV ? QStringLiteral("height")
                            : to->kind == Kind::fit || to->kind == Kind::fitB ? QStringLiteral("page") : QString{};
        place = {{QStringLiteral("kind"), QStringLiteral("place")}, {QStringLiteral("page"), static_cast<int>(to->pageIndex)},
                 {QStringLiteral("fx"), to->left.value_or(0.0)}, {QStringLiteral("fy"), to->top.value_or(0.0)}, {QStringLiteral("zoom"), to->zoom.value_or(0.0)},
                 {QStringLiteral("fit"), fit}};
    }
    if (!node->baseKey) return place;
    const QString key = fromUtf8(*node->baseKey);
    const auto entry = std::ranges::find_if(lastOutline_, [&key](const QVariant& item) { return item.toMap().value(QStringLiteral("key")).toString() == key; });
    if (entry == lastOutline_.end()) return place;
    const QVariantMap read = entry->toMap();
    const QVariantMap action = read.value(QStringLiteral("action")).toMap();
    const auto* source = editor_->source(*node);
    const bool same = source != nullptr && source->location == node->location;
    if (place.isEmpty()) return same ? checkedAction(action, path_) : QVariantMap{};
    // The book's own target knows more (fit the width, one part of the page), until the reader gives another.
    const auto close = [&](const char* side) {
        return std::abs(read.value(QLatin1String(side)).toDouble() - place.value(QLatin1String(side)).toDouble()) < 1e-4;
    };
    const bool untouched = same && action.contains(QStringLiteral("fx")) && action.value(QStringLiteral("page")) == place.value(QStringLiteral("page")) && close("fx") && close("fy");
    return untouched ? checkedAction(action, path_) : place;
}

void BookmarkModel::writeNext() {
    if (writing_ || writes_.empty() || !service_) return;
    writing_ = true;
    emit historyChanged();
    const auto generation = generation_;
    const auto expected = writes_.front().expectedRevision;
    service_->write(documentId_, expected, writes_.front().change, this,
                    [this, generation, expected](BookmarkWriteResult written) {
                        if (generation != generation_ || !editor_) return;
                        writing_ = false;
                        if (!written.ok && written.reason == "storageError") {
                            // The disk may be full for a while: the edits stay, and are tried again.
                            setNotStored(true);
                            retry_.start();
                            emit historyChanged();
                            if (const auto dropped = std::exchange(queuedSave_, std::nullopt)) dropSave(*dropped, QStringLiteral("notStored"));
                            return;
                        }
                        if (!written.ok || written.revision != expected + 1) {
                            recoverFromFailedWrite(QString::fromStdString(
                                written.ok ? std::string{"revisionConflict"} : written.reason));
                            return;
                        }
                        writes_.erase(writes_.begin());
                        if (writes_.empty()) setNotStored(false);
                        emit storedChanged();
                        writeNext();
                        emit historyChanged();
                        startQueuedSave();
                    });
}

void BookmarkModel::recoverFromFailedWrite(const QString& reason) {
    // Show exactly what is stored, then make the new bookmarks and titles again.
    const auto lost = std::exchange(writes_, {});
    setNotStored(false);
    if (const auto dropped = std::exchange(queuedSave_, std::nullopt)) dropSave(*dropped, QStringLiteral("overlayChanged"));
    const auto generation = ++generation_;
    recovering_ = true; // an edit made now would be lost when the stored list arrives
    emit statusChanged();
    emit historyChanged();
    service_->reload(documentId_, this,
                     [this, generation, reason, lost](std::optional<bookmarks::OverlaySnapshot> snapshot) {
                         if (generation != generation_) return;
                         recovering_ = false;
                         emit storedChanged();
                         emit statusChanged();
                         if (!snapshot) {
                             setStatus(QStringLiteral("readOnly"), QStringLiteral("storageError"));
                             return;
                         }
                         adoptSnapshot(std::move(snapshot->nodes), std::move(snapshot->base), snapshot->revision);
                         if (reason == QStringLiteral("revisionConflict")) repeatEdits(lost);
                         emit reloaded(reason);
                     });
}

// The same file, open under another path, stored something first. New bookmarks and
// titles are what the reader typed, so they are made again on top of it; a move or a
// deletion is easily done again and may not fit any more.
void BookmarkModel::repeatEdits(const std::vector<PendingWrite>& lost) {
    std::unordered_map<std::string, std::string> madeAgain; // old ID to new
    for (const auto& write : lost) {
        for (const auto& node : write.change.upserts) {
            if (node.baseKey || editor_->find(node.id) != nullptr || madeAgain.contains(node.id)) continue;
            std::optional<std::string> parent = node.parentId;
            if (parent && madeAgain.contains(*parent)) parent = madeAgain.at(*parent);
            if (parent && editor_->find(*parent) == nullptr) parent.reset();
            auto result = editor_->create(parent, editor_->children(parent).size(), node.title, node.location);
            const std::string id = result.nodeId;
            if (run(std::move(result), id) >= 0) madeAgain.emplace(node.id, id);
        }
        if (write.renamed.empty()) continue;
        const auto again = madeAgain.find(write.renamed);
        const std::string id = again == madeAgain.end() ? write.renamed : again->second;
        const auto named = std::ranges::find(write.change.upserts, write.renamed, &BookmarkNode::id);
        const auto* node = editor_->find(id);
        if (node != nullptr && named != write.change.upserts.end() && node->title != named->title)
            run(editor_->rename(id, named->title), id);
    }
}

int BookmarkModel::addBookmark(int row, bool asChild, const QString& title, const QVariantMap& location, const QVariantMap& look) {
    if (!editable() || !editor_) {
        emit refused(QStringLiteral("readOnly"));
        return -1;
    }
    const auto encoded = locationFrom(location);
    std::optional<std::string> parent;
    std::size_t at = editor_->children(std::nullopt).size();
    if (const auto* anchor = nodeAt(row)) {
        if (asChild) {
            parent = anchor->id;
            at = editor_->children(anchor->id).size();
        } else {
            parent = anchor->parentId;
            at = anchor->position + 1;
        }
    }
    auto result = editor_->create(parent, at, toUtf8(title), encoded.value_or(std::string{}), false, titleLook(look));
    const auto id = result.nodeId;
    return run(std::move(result), id);
}

int BookmarkModel::addMany(const QVariantList& headings, const QString& placement) {
    if (!editable() || !editor_) {
        emit refused(QStringLiteral("readOnly"));
        return -1;
    }
    std::vector<bookmarks::NewBookmark> items;
    items.reserve(static_cast<std::size_t>(headings.size()));
    for (const auto& value : headings) {
        const QVariantMap heading = value.toMap();
        const auto location = locationFrom(heading);
        const QString title = heading.value(QStringLiteral("title")).toString().trimmed();
        if (!location || title.isEmpty()) continue;
        const int level = std::clamp(heading.value(QStringLiteral("level")).toInt(), 0, 31);
        items.push_back({.title = toUtf8(title), .location = *location, .level = static_cast<std::uint32_t>(level), .look = titleLook(heading.value(QStringLiteral("look")).toMap())});
    }
    const auto where = placement == QStringLiteral("before")    ? bookmarks::BatchPlacement::before
                       : placement == QStringLiteral("replace") ? bookmarks::BatchPlacement::replace
                                                                : bookmarks::BatchPlacement::after;
    auto result = editor_->createBatch(std::move(items), where);
    const auto id = result.nodeId;
    return run(std::move(result), id);
}

QVariantList BookmarkModel::alreadyBookmarked(const QVariantList& headings) const {
    QSet<QString> existing; // "page|title" of every visible bookmark
    if (editor_) {
        for (const auto* node : editor_->inOrder()) {
            if (node->state == bookmarks::StorageState::locallyHidden) continue;
            const auto place = bookmarks::placeOf(node->location);
            if (!place) continue;
            existing.insert(QString::number(place->pageIndex) + QLatin1Char('|')
                            + fromUtf8(node->title).trimmed().toCaseFolded());
        }
    }
    QVariantList result;
    result.reserve(headings.size());
    for (const auto& value : headings) {
        const QVariantMap heading = value.toMap();
        const QString key = QString::number(heading.value(QStringLiteral("page")).toInt()) + QLatin1Char('|')
                            + heading.value(QStringLiteral("title")).toString().trimmed().toCaseFolded();
        result.append(existing.contains(key));
    }
    return result;
}

int BookmarkModel::rename(int row, const QString& title) {
    const auto* node = nodeAt(row);
    if (!editable() || node == nullptr) {
        emit refused(QStringLiteral("readOnly"));
        return -1;
    }
    if (fromUtf8(node->title) == title) return row;
    const auto id = node->id;
    const auto queued = writes_.size();
    const int focus = run(editor_->rename(id, toUtf8(title)), id);
    if (writes_.size() > queued) writes_.back().renamed = id;
    return focus;
}

bool BookmarkModel::isAddress(const QString& typed) const { return !wholeAddress(typed).isEmpty(); }

int BookmarkModel::setDestination(int row, const QVariantMap& location) {
    const auto* node = nodeAt(row);
    const auto encoded = locationFrom(location);
    if (!editable() || node == nullptr || !encoded) {
        emit refused(encoded ? QStringLiteral("readOnly") : QStringLiteral("badTarget"));
        return -1;
    }
    const auto id = node->id;
    return run(editor_->setLocation(id, *encoded), id);
}

bookmarks::LookChange BookmarkModel::lookFrom(const QVariantMap& look) {
    bookmarks::LookChange change;
    // Black is no colour of its own.
    if (const auto color = look.find(QStringLiteral("color")); color != look.end())
        change.color = color->value<QColor>().alpha() == 0 ? 0u : color->value<QColor>().rgb() & 0xFFFFFFu;
    if (const auto bold = look.find(QStringLiteral("bold")); bold != look.end()) change.bold = bold->toBool();
    if (const auto italic = look.find(QStringLiteral("italic")); italic != look.end()) change.italic = italic->toBool();
    return change;
}

bookmarks::TitleLook BookmarkModel::titleLook(const QVariantMap& look) {
    const auto change = lookFrom(look);
    return {change.color.value_or(0), change.bold.value_or(false), change.italic.value_or(false)};
}

int BookmarkModel::setLook(int row, const QVariantMap& look) {
    const auto ids = affected(row);
    if (!editable() || ids.empty()) {
        emit refused(QStringLiteral("readOnly"));
        return -1;
    }
    const auto focus = nodeAt(row)->id;
    return run(editor_->setLook(ids, lookFrom(look)), focus);
}

QVariantMap BookmarkModel::lookOf(int row) const {
    const auto ids = affected(row);
    if (ids.empty()) return {};
    const auto first = editor_->find(ids.front())->look;
    bool bold = true;
    bool italic = true;
    bool oneColor = true;
    for (const auto& id : ids) {
        const auto& look = editor_->find(id)->look;
        bold = bold && look.bold;
        italic = italic && look.italic;
        oneColor = oneColor && look.color == first.color;
    }
    return {{QStringLiteral("bold"), bold}, {QStringLiteral("italic"), italic},
            {QStringLiteral("color"), oneColor && first.color != 0 ? QColor::fromRgb(first.color).name() : QString{}}, {QStringLiteral("oneColor"), oneColor}};
}

std::vector<std::string> BookmarkModel::affected(int row) const {
    const auto* node = nodeAt(row);
    if (node == nullptr) return {};
    if (!chosen_.contains(node->id)) return {node->id};
    std::vector<std::string> ids;
    for (const auto& item : rows_) if (chosen_.contains(item.id)) ids.push_back(item.id);
    return ids;
}

void BookmarkModel::choose(int row, const QString& how) {
    const auto* node = nodeAt(row);
    if (node == nullptr) return;
    const int anchor = rowOf(fromUtf8(anchor_));
    if (how == QStringLiteral("toggle")) {
        if (chosen_.erase(node->id) == 0) chosen_.insert(node->id);
        anchor_ = node->id;
    } else if (how == QStringLiteral("range") && anchor >= 0) {
        chosen_.clear();
        for (int i = std::min(anchor, row); i <= std::max(anchor, row); ++i) chosen_.insert(rows_[static_cast<std::size_t>(i)].id);
    } else {
        if (chosen_.size() == 1 && chosen_.contains(node->id)) { anchor_ = node->id; return; }
        chosen_ = {node->id};
        anchor_ = node->id;
    }
    tellChosen();
}

void BookmarkModel::chooseAll() {
    for (const auto& item : rows_) chosen_.insert(item.id);
    tellChosen();
}

void BookmarkModel::tellChosen() {
    if (!rows_.empty()) emit dataChanged(index(0), index(static_cast<int>(rows_.size()) - 1), {ChosenRole, CutRole});
    emit chosenChanged();
}

void BookmarkModel::cut(int row) {
    if (!editable() || !filter_.isEmpty()) {
        emit refused(filter_.isEmpty() ? QStringLiteral("readOnly") : QStringLiteral("findActive"));
        return;
    }
    const auto ids = affected(row);
    for (const auto& id : ids) {
        const auto state = editor_->find(id)->state;
        if (state == StorageState::locallyHidden || state == StorageState::conflict) {
            emit refused(state == StorageState::conflict ? QStringLiteral("resolveFirst") : QStringLiteral("unhideFirst"));
            return;
        }
    }
    cut_ = {ids.begin(), ids.end()};
    tellChosen();
}

void BookmarkModel::cancelCut() {
    if (cut_.empty()) return;
    cut_.clear();
    tellChosen();
}

int BookmarkModel::paste(int row, bool under) {
    const auto* node = nodeAt(row);
    if (!editable() || node == nullptr || !filter_.isEmpty()) {
        emit refused(filter_.isEmpty() ? QStringLiteral("readOnly") : QStringLiteral("findActive"));
        return -1;
    }
    if (cut_.empty()) return row;
    const auto goal = node->id;
    std::vector<std::string> ids;
    for (const auto& id : cut_) if (editor_->find(id) != nullptr) ids.push_back(id);
    auto result = editor_->moveMany(ids, goal, under ? bookmarks::Placement::under : bookmarks::Placement::after);
    if (result.ok) {
        chosen_ = std::exchange(cut_, {});
        if (under) expanded_.insert(fromUtf8(goal));
    }
    const auto id = result.nodeId;
    const int focus = run(std::move(result), id);
    tellChosen();
    return focus;
}

int BookmarkModel::setNotes(int row, const QString& notes, const QStringList& tags) {
    const auto* node = nodeAt(row);
    if (!editable() || node == nullptr) {
        emit refused(QStringLiteral("readOnly"));
        return -1;
    }
    std::vector<std::string> list;
    for (const QString& tag : tags) {
        if (!tag.isEmpty()) list.push_back(toUtf8(tag));
    }
    const auto id = node->id;
    return run(editor_->setNotes(id, toUtf8(notes), std::move(list)), id);
}

int BookmarkModel::remove(int row) {
    const auto* node = nodeAt(row);
    if (!editable() || node == nullptr) {
        emit refused(QStringLiteral("readOnly"));
        return -1;
    }
    const auto id = node->id;
    const auto ids = affected(row);
    const std::unordered_set<std::string> leaving{ids.begin(), ids.end()};
    // Focus the bookmark that takes its place; those inside it go with it.
    const auto goes = [&](std::size_t at) {
        if (leaving.contains(rows_[at].id)) return true;
        if (!filter_.isEmpty()) return false;
        for (auto parent = editor_->find(rows_[at].id)->parentId; parent; parent = editor_->find(*parent)->parentId)
            if (leaving.contains(*parent)) return true;
        return false;
    };
    std::string focus;
    auto next = static_cast<std::size_t>(row) + 1;
    while (next < rows_.size() && goes(next)) ++next;
    if (next < rows_.size()) focus = rows_[next].id;
    else {
        auto before = static_cast<std::size_t>(row);
        while (before > 0 && goes(before - 1)) --before;
        if (before > 0) focus = rows_[before - 1].id;
    }
    const bool fromPdf = node->baseKey.has_value();
    return run(editor_->removeMany(ids), fromPdf && showHidden_ ? id : focus);
}

int BookmarkModel::removeKeepingChildren(int row) {
    const auto* node = nodeAt(row);
    if (!editable() || node == nullptr) {
        emit refused(QStringLiteral("readOnly"));
        return -1;
    }
    auto result = editor_->removeKeepingChildren(node->id);
    const std::string first = result.nodeId;
    return run(std::move(result), first);
}

void BookmarkModel::sortByPage() {
    if (!editable()) {
        emit refused(QStringLiteral("readOnly"));
        return;
    }
    std::unordered_map<std::string, double> place;
    for (const auto& [id, spot] : spotOf_) if (spot.page >= 0) place.emplace(id, spot.page + std::clamp(spot.top, 0.0, 1.0) * 0.999);
    run(editor_->sortBy(place), {});
}

bool BookmarkModel::backToPdf() {
    if (!editable()) return false;
    const auto result = editor_->revert();
    if (!result.ok) return false;
    run(result, {});
    return true;
}

QVariantMap BookmarkModel::moveOptions(int row) const {
    bool before = false;
    bool after = false;
    const auto* node = nodeAt(row);
    const bool movable = editable() && node != nullptr && filter_.isEmpty();
    if (movable) {
        const auto& siblings = editor_->children(node->parentId);
        for (std::size_t i = 0; i < siblings.size(); ++i) {
            const auto* sibling = editor_->find(siblings[i]);
            if (sibling == nullptr || !isVisibleNode(*sibling)) continue;
            if (i < node->position) before = true;
            if (i > node->position) after = true;
        }
    }
    return {{QStringLiteral("up"), before},
            {QStringLiteral("down"), after},
            {QStringLiteral("indent"), before},
            {QStringLiteral("outdent"), movable && node->parentId.has_value()}};
}

int BookmarkModel::moveUp(int row) {
    const auto* node = nodeAt(row);
    if (!editable() || node == nullptr || !filter_.isEmpty()) {
        emit refused(filter_.isEmpty() ? QStringLiteral("readOnly") : QStringLiteral("findActive"));
        return -1;
    }
    const auto& siblings = editor_->children(node->parentId);
    for (std::size_t i = node->position; i-- > 0;) {
        const auto* sibling = editor_->find(siblings[i]);
        if (sibling != nullptr && isVisibleNode(*sibling)) {
            const auto id = node->id;
            return run(editor_->move(id, node->parentId, i), id);
        }
    }
    emit refused(QStringLiteral("atTop"));
    return -1;
}

int BookmarkModel::moveDown(int row) {
    const auto* node = nodeAt(row);
    if (!editable() || node == nullptr || !filter_.isEmpty()) {
        emit refused(filter_.isEmpty() ? QStringLiteral("readOnly") : QStringLiteral("findActive"));
        return -1;
    }
    const auto& siblings = editor_->children(node->parentId);
    for (std::size_t i = node->position + 1; i < siblings.size(); ++i) {
        const auto* sibling = editor_->find(siblings[i]);
        if (sibling != nullptr && isVisibleNode(*sibling)) {
            const auto id = node->id;
            return run(editor_->move(id, node->parentId, i), id);
        }
    }
    emit refused(QStringLiteral("atBottom"));
    return -1;
}

int BookmarkModel::indent(int row) {
    const auto* node = nodeAt(row);
    if (!editable() || node == nullptr || !filter_.isEmpty()) {
        emit refused(filter_.isEmpty() ? QStringLiteral("readOnly") : QStringLiteral("findActive"));
        return -1;
    }
    const auto& siblings = editor_->children(node->parentId);
    for (std::size_t i = node->position; i-- > 0;) {
        const auto* sibling = editor_->find(siblings[i]);
        if (sibling == nullptr || !isVisibleNode(*sibling)) continue;
        const auto id = node->id;
        const auto target = sibling->id;
        expanded_.insert(fromUtf8(target));
        return run(editor_->move(id, target, editor_->children(target).size()), id);
    }
    emit refused(QStringLiteral("nothingToIndentInto"));
    return -1;
}

int BookmarkModel::outdent(int row) {
    const auto* node = nodeAt(row);
    if (!editable() || node == nullptr || !filter_.isEmpty()) {
        emit refused(filter_.isEmpty() ? QStringLiteral("readOnly") : QStringLiteral("findActive"));
        return -1;
    }
    if (!node->parentId) {
        emit refused(QStringLiteral("atTopLevel"));
        return -1;
    }
    const auto* parent = editor_->find(*node->parentId);
    if (parent == nullptr) return -1;
    const auto id = node->id;
    return run(editor_->move(id, parent->parentId, parent->position + 1), id);
}

int BookmarkModel::setHidden(int row, bool hidden) {
    const auto* node = nodeAt(row);
    if (!editable() || node == nullptr) {
        emit refused(QStringLiteral("readOnly"));
        return -1;
    }
    const auto id = node->id;
    return run(editor_->setHidden(id, hidden), id);
}

double BookmarkModel::stepMark() const { return editor_ ? static_cast<double>(editor_->undoStamp()) : 0; }

void BookmarkModel::joinSteps(double mark) {
    if (!editor_) return;
    editor_->joinSteps(static_cast<std::uint64_t>(mark));
    emit historyChanged();
}

void BookmarkModel::undo() {
    if (!editable() || !editor_) return;
    auto result = editor_->undo();
    const auto id = result.nodeId;
    run(std::move(result), id);
}

void BookmarkModel::redo() {
    if (!editable() || !editor_) return;
    auto result = editor_->redo();
    const auto id = result.nodeId;
    run(std::move(result), id);
}

} // namespace atlas::app
