#include "app/annotations/CommentsModel.h"

#include "app/annotations/AnnotationService.h"
#include "app/annotations/CommentExport.h"
#include "app/annotations/CommentInterchange.h"
#include "app/annotations/CommentSummary.h"
#include "app/document/QpdfAnnotationReader.h"
#include "app/document/DocumentCapabilityCheck.h"
#include "app/reader/NoteSearch.h"
#include "app/storage/ExportFile.h"
#include "core/reader/TextSearch.h"

#include <QColor>
#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QFuture>
#include <QtConcurrentRun>

#include <algorithm>
#include <map>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace atlas::app {

using namespace annotations;

namespace {

constexpr int marksAtOnce = 40; // a search or a selection gets its turn between two lots

QString qs(const std::string& text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }
std::u16string folded(const QString& text) { return reader::normalizeForSearch(text.toStdU16String(), {}).text; }
QColor qColor(std::uint32_t rgba) {
    return QColor{static_cast<int>(rgba >> 24 & 0xFF), static_cast<int>(rgba >> 16 & 0xFF), static_cast<int>(rgba >> 8 & 0xFF)};
}
const std::string& dateOf(const Annotation& a) { return a.modified.empty() ? a.created : a.modified; }
QDate dayOf(const Annotation& a) { return QDateTime::fromString(qs(dateOf(a)), Qt::ISODate).toLocalTime().date(); }

QString statusName(const Annotation& a) { return a.review.status.empty() ? QStringLiteral("none") : qs(a.review.status); }
QString wordsName(const Annotation& a) { return a.contents.empty() ? QStringLiteral("no") : QStringLiteral("yes"); }
QString checkName(const Annotation& a) { return a.review.checked ? QStringLiteral("yes") : QStringLiteral("no"); }
// In the order of the menu, without one last.
std::ptrdiff_t statusPlace(const QString& name) { return std::ranges::find(annotations::reviewStatuses, name.toStdString()) - annotations::reviewStatuses.begin(); }

} // namespace

CommentsModel::CommentsModel(QObject* parent) : QAbstractListModel(parent) {
    rebuild_.setSingleShot(true);
    rebuild_.setInterval(0); // once for everything that changed in this turn
    connect(&rebuild_, &QTimer::timeout, this, &CommentsModel::rebuild);
}

void CommentsModel::setDocument(AnnotationDocument* document) {
    if (document_ == document) return;
    if (document_) disconnect(document_, nullptr, this, nullptr);
    document_ = document;
    if (document_) {
        connect(document_, &AnnotationDocument::changed, &rebuild_, qOverload<>(&QTimer::start));
        connect(document_, &AnnotationDocument::statusChanged, &rebuild_, qOverload<>(&QTimer::start));
        connect(document_, &AnnotationDocument::selectionChanged, this, [this] {
            if (!rows_.empty()) emit dataChanged(index(0), index(rowCount() - 1), {SelectedRole});
        });
    }
    emit documentChanged();
    rebuild();
}

void CommentsModel::setSortBy(int sort) {
    sort = std::clamp<int>(sort, ByPage, ByCheck);
    if (sort_ == sort) return;
    sort_ = sort;
    reversed_ = false;
    collapsed_.clear();
    emit viewChanged();
    rebuild();
}

void CommentsModel::setReversed(bool reversed) {
    if (reversed_ == reversed) return;
    reversed_ = reversed;
    emit viewChanged();
    rebuild();
}

void CommentsModel::setFirstAuthorOnly(bool only) {
    if (firstAuthorOnly_ == only) return;
    firstAuthorOnly_ = only;
    emit viewChanged();
    rebuild();
}

void CommentsModel::setDays(int days) {
    days = std::max(days, 0);
    if (days_ == days) return;
    days_ = days;
    emit viewChanged();
    rebuild();
}

void CommentsModel::setQuery(const QString& query) {
    if (query_ == query) return;
    query_ = query;
    emit viewChanged();
    rebuild();
}

void CommentsModel::setFilter(QStringList& filter, const QStringList& values) {
    if (filter == values) return;
    filter = values;
    emit viewChanged();
    rebuild();
}

void CommentsModel::setKinds(const QStringList& kinds) { setFilter(kinds_, kinds); }

void CommentsModel::setAuthors(const QStringList& authors) { setFilter(authors_, authors); }

void CommentsModel::setColors(const QStringList& colors) { setFilter(colors_, colors); }
void CommentsModel::setStatuses(const QStringList& statuses) { setFilter(statuses_, statuses); }
void CommentsModel::setWords(const QStringList& words) { setFilter(words_, words); }
void CommentsModel::setChecks(const QStringList& checks) { setFilter(checks_, checks); }

void CommentsModel::collapseAll(bool collapsed) {
    collapsed_.clear();
    if (collapsed) {
        for (const Row& row : rows_) {
            if (row.type == HeaderRow) collapsed_.insert(row.group);
        }
    }
    rebuild();
}

QString CommentsModel::neighbour(const QString& id, int by) const {
    if (order_.empty() || by == 0) return {};
    const auto found = std::ranges::find(order_, id.toStdString());
    const std::ptrdiff_t at = found != order_.end() ? found - order_.begin() + by : by > 0 ? 0 : std::ssize(order_) - 1;
    return at < 0 || at >= std::ssize(order_) ? QString{} : qs(order_[static_cast<std::size_t>(at)]);
}

QStringList CommentsModel::shownIds() const {
    QStringList ids;
    for (const std::string& id : order_) ids << qs(id);
    return ids;
}

QStringList CommentsModel::idsBetween(int row, int other) const {
    QStringList ids;
    const int last = std::min(std::max(row, other), rowCount() - 1);
    for (int i = std::max(0, std::min(row, other)); i <= last; ++i) {
        if (const Row& at = rows_[static_cast<std::size_t>(i)]; at.type == CommentRow) ids << qs(at.id);
    }
    return ids;
}

// Marked words tell which way the lines of a page run.
void CommentsModel::learnDirections() {
    QHash<std::uint32_t, int> lean;
    int book = 0;
    for (auto mark = marked_.cbegin(); mark != marked_.cend(); ++mark) {
        const Annotation* a = mark->text.isEmpty() ? nullptr : document_->editor().find(mark.key().toStdString());
        if (a == nullptr) continue;
        const int way = mark->text.isRightToLeft() ? 1 : -1;
        lean[a->page] += way;
        book += way;
    }
    rtlPages_.clear();
    ltrPages_.clear();
    for (auto page = lean.cbegin(); page != lean.cend(); ++page) (page.value() > 0 ? rtlPages_ : ltrPages_).insert(page.key());
    rtlBook_ = book > 0;
}

PageDirection CommentsModel::direction() const {
    return [rtl = rtlPages_, ltr = ltrPages_, book = rtlBook_](std::uint32_t page) { return rtl.contains(page) || (book && !ltr.contains(page)); };
}

void CommentsModel::toggleGroup(int row) {
    if (row < 0 || row >= rowCount() || rows_[static_cast<std::size_t>(row)].type != HeaderRow) return;
    const QString group = rows_[static_cast<std::size_t>(row)].group;
    if (!collapsed_.remove(group)) collapsed_.insert(group);
    rebuild();
}

int CommentsModel::rowOf(const QString& id) const {
    const std::string key = id.toStdString();
    const auto found = std::find_if(rows_.begin(), rows_.end(), [&key](const Row& row) { return row.id == key; });
    return found == rows_.end() || key.empty() ? -1 : static_cast<int>(found - rows_.begin());
}

QString CommentsModel::markedText(const QString& id) const { return marked_.value(id).text; }

void CommentsModel::addMarkedText(const QVariantMap& texts) {
    if (!document_) return;
    for (const QString& id : std::exchange(asked_, {})) {
        const auto mark = marked_.find(id);
        if (mark != marked_.end()) mark->text = texts.value(id).toString();
    }
    const auto known = std::tuple{rtlPages_, ltrPages_, rtlBook_};
    learnDirections();
    if (!query_.isEmpty() || known != std::tuple{rtlPages_, ltrPages_, rtlBook_}) rebuild_.start(); // it can match now, or stands elsewhere
    if (!rows_.empty()) emit dataChanged(index(0), index(rowCount() - 1), {MarkedTextRole});
    askForText();
    if (export_ && asked_.isEmpty()) runExport();
}

QVariantList CommentsModel::searchComments(const QString& text, int flags) const {
    if (!document_ || text.trimmed().isEmpty()) return {};
    std::vector<const Annotation*> written;
    for (const Annotation* a : document_->editor().all()) {
        if (!a->hiddenInPdf && !a->contents.empty()) written.push_back(a);
    }
    QVariantList found = commentsWith(inReadingOrder(std::move(written), direction()), text, reader::searchOptions(flags));
    for (QVariant& one : found) { // a reply is read with its comment
        QVariantMap hit = one.toMap();
        hit.insert(QStringLiteral("id"), document_->info(hit.value(QStringLiteral("id")).toString()).value(QStringLiteral("talk")));
        one = hit;
    }
    return found;
}

void CommentsModel::exportTo(const QUrl& target, const QString& format, const QString& scope, const QVariantMap& info) {
    if (!document_ || export_) return;
    export_ = Export{target, format, scope, info};
    askForText();
    if (asked_.isEmpty()) runExport();
}

void CommentsModel::runExport() {
    const Export job = *std::exchange(export_, std::nullopt);
    const bool standard = job.format == QStringLiteral("fdf") || job.format == QStringLiteral("xfdf");
    const auto finish = [this, target = job.target](const std::pair<QString, int>& result) { emit exportFinished(result.first, target, result.second); };
    if (!document_) return;
    const QStringList kinds = job.info.value(QStringLiteral("kinds")).toStringList();
    const QVariantList pages = job.info.value(QStringLiteral("pages")).toList(); // first and last by turns, from 1
    const auto onThem = [&pages](int page) {
        for (qsizetype i = 0; i + 1 < pages.size(); i += 2) {
            if (page >= pages[i].toInt() && page <= pages[i + 1].toInt()) return true;
        }
        return pages.isEmpty();
    };
    const auto& among = job.scope == QStringLiteral("selected") ? document_->selected() : order_;
    const std::unordered_set<std::string_view> named{among.begin(), among.end()};
    std::unordered_set<std::string_view> chosen; // with all that was answered to them
    for (const Annotation* a : document_->editor().all()) {
        if (!a->replyTo.empty() && document_->editor().find(a->replyTo) != nullptr) continue;
        if (job.scope != QStringLiteral("all") && !named.contains(a->id)) continue;
        if (onThem(static_cast<int>(a->page) + 1) && (kinds.isEmpty() || kinds.contains(QString::fromLatin1(shownKindName(*a))))) chosen.insert(a->id);
    }
    for (const Annotation* reply : document_->editor().repliesTo(chosen)) chosen.insert(reply->id);
    std::vector<const Annotation*> wanted;
    QHash<QString, QString> words;
    const bool withText = job.info.value(QStringLiteral("withText"), true).toBool();
    const bool toImport = standard || job.format == QStringLiteral("json");
    int leftOut = 0; // a stamp and the like, which such a file cannot bring back: the reader is told how many
    for (const Annotation* a : document_->editor().all()) {
        if (a->hiddenInPdf || !chosen.contains(a->id)) continue;
        if (a->kind == Kind::other && (standard || a->contents.empty())) {
            leftOut += toImport ? 1 : 0;
            continue;
        }
        wanted.push_back(a);
        if (const QString text = markedText(qs(a->id)); withText && !text.isEmpty()) words.insert(qs(a->id), text);
    }
    std::vector<Annotation> comments;
    for (const Annotation* a : inReadingOrder(std::move(wanted), direction())) comments.push_back(*a);
    if (comments.empty()) return finish({QStringLiteral("nothing"), 0});
    CommentExportInfo info{job.info.value(QStringLiteral("title")).toString(), QFileInfo{document_->path()}.fileName(),
                           job.info.value(QStringLiteral("pageCount")).toInt(),
                           job.info.value(QStringLiteral("pageLabels")).toStringList(), {},
                           job.info.value(QStringLiteral("pageHeading")).toString()};
    info.paper = job.info.value(QStringLiteral("paper")).toString();
    const QString size = job.info.value(QStringLiteral("size")).toString();
    info.textScale = size == QStringLiteral("small") ? 0.85 : size == QStringLiteral("large") ? 1.3 : 1;
    const QVariantMap names = job.info.value(QStringLiteral("names")).toMap();
    for (auto name = names.cbegin(); name != names.cend(); ++name) info.names.insert(name.key(), name->toString());
    for (const auto& chapter : job.info.value(QStringLiteral("chapters")).toList()) {
        const QVariantMap at = chapter.toMap();
        info.chapters.emplace_back(at.value(QStringLiteral("page")).toInt(), at.value(QStringLiteral("title")).toString().simplified());
    }
    std::ranges::stable_sort(info.chapters, {}, &std::pair<int, QString>::first);
    const QString path = job.target.isLocalFile() ? job.target.toLocalFile() : job.target.toString();
    const QString source = document_->path();
    const QString password = standard && document_->service() ? document_->service()->passwordFor(source) : QString{};
    QtConcurrent::run([ordered = std::move(comments), words, info, format = job.format, path, source, standard, password, leftOut] {
        QByteArray bytes;
        if (standard) {
            const PdfAnnotations pdf = QpdfAnnotationReader::read(QpdfInspector::locate(), source, password); // for its page sizes
            if (pdf.frames.size() != pdf.pageCount || pdf.frames.empty()) return std::pair{QStringLiteral("pdfUnread"), 0};
            bytes = format == QStringLiteral("fdf") ? commentsToFdf(ordered, pdf, info.fileName)
                                                    : commentsToXfdf(ordered, pdf, info.fileName);
        } else if (format == QStringLiteral("summary")) return std::pair{writeSummaryFile(path, source, commentsToSummary(ordered, words, info)), leftOut};
        else if (format == QStringLiteral("csv")) bytes = commentsToCsv(ordered, words, info);
        else if (format == QStringLiteral("markdown")) bytes = commentsToMarkdown(ordered, words, info);
        else if (format == QStringLiteral("text")) bytes = markedTextToText(ordered, words, info);
        else bytes = commentsToJson(ordered, words, info, QCoreApplication::applicationVersion(),
                                    QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
        return std::pair{bytes.isEmpty() ? QStringLiteral("noHighlights") : writeExportFile(path, source, bytes), leftOut};
    }).then(this, finish);
}

void CommentsModel::askForText() {
    if (!document_ || !asked_.isEmpty()) return;
    for (const Annotation* a : document_->editor().all()) {
        if (a->quads.empty()) continue;
        const QString id = qs(a->id);
        if (const auto known = marked_.constFind(id); known != marked_.constEnd() && known->quads == a->quads) continue;
        marked_.insert(id, {a->quads, {}});
        asked_ << id;
        if (asked_.size() == marksAtOnce) break;
    }
    if (!asked_.isEmpty()) emit markedTextNeeded(asked_);
}

QString CommentsModel::groupOf(const Annotation& a) const {
    switch (sort_) {
    case ByType: return QString::fromLatin1(shownKindName(a));
    case ByAuthor: return qs(a.author);
    case ByDate: return dayOf(a).toString(Qt::ISODate);
    case ByColor: return qColor(a.color).name();
    case ByStatus: return statusName(a);
    case ByCheck: return checkName(a);
    default: return QString::number(a.page + 1);
    }
}

bool CommentsModel::matches(const Annotation& a, const std::u16string& needle) const {
    const auto has = [&needle](const QString& text) { return folded(text).find(needle) != std::u16string::npos; };
    return has(qs(a.contents)) || has(qs(a.author)) || has(qs(a.subject)) || has(markedText(qs(a.id)));
}

void CommentsModel::rebuild() {
    rebuild_.stop();
    std::vector<const Annotation*> comments;
    Answers answers;
    QSet<QString> kindsHere;
    QSet<QString> authorsHere;
    QSet<QString> colorsHere;
    QSet<QString> statusesHere;
    QSet<QString> checksHere;
    QSet<QString> wordsHere;
    if (document_) {
        const auto all = document_->editor().all();
        answers = answersIn(all);
        for (const Annotation* a : all) {
            if (!a->replyTo.empty()) {
                if (!firstAuthorOnly_) authorsHere.insert(qs(a->author));
                continue;
            }
            if (a->hiddenInPdf) continue;
            comments.push_back(a);
            kindsHere.insert(QString::fromLatin1(shownKindName(*a)));
            authorsHere.insert(qs(a->author));
            colorsHere.insert(qColor(a->color).name());
            statusesHere.insert(statusName(*a));
            checksHere.insert(checkName(*a));
            wordsHere.insert(wordsName(*a));
        }
    }
    const int total = static_cast<int>(comments.size());
    const std::u16string needle = folded(query_.trimmed());
    const QDate since = QDate::currentDate().addDays(1 - days_);
    std::erase_if(comments, [&](const Annotation* a) {
        if (!kinds_.isEmpty() && !kinds_.contains(QString::fromLatin1(shownKindName(*a)))) return true;
        if (!colors_.isEmpty() && !colors_.contains(qColor(a->color).name())) return true;
        if (!statuses_.isEmpty() && !statuses_.contains(statusName(*a))) return true;
        if (!checks_.isEmpty() && !checks_.contains(checkName(*a))) return true;
        if (!words_.isEmpty() && !words_.contains(wordsName(*a))) return true;
        const auto talk = talkUnder(a->id, answers);
        const auto late = [&since](const Annotation& one) { return dayOf(one) >= since; };
        if (days_ > 0 && !late(*a) && std::ranges::none_of(talk, late, [](const Answer& one) -> const Annotation& { return *one.reply; })) return true;
        const auto wrote = [this](const Annotation& one) { return authors_.contains(qs(one.author)); };
        if (!authors_.isEmpty() && !wrote(*a) && (firstAuthorOnly_ || std::ranges::none_of(talk, wrote, [](const Answer& one) -> const Annotation& { return *one.reply; }))) return true;
        if (needle.empty() || matches(*a, needle)) return false;
        return std::ranges::none_of(talk, [&](const Answer& answer) { return matches(*answer.reply, needle); });
    });

    // Down the page inside every group, the newest day first.
    comments = inReadingOrder(std::move(comments), direction());
    std::vector<std::pair<QString, std::vector<const Annotation*>>> groups;
    QHash<QString, std::size_t> groupAt;
    for (const Annotation* a : comments) {
        const QString group = groupOf(*a);
        const auto at = groupAt.constFind(group);
        if (at == groupAt.constEnd()) {
            groupAt.insert(group, groups.size());
            groups.push_back({group, {a}});
        } else {
            groups[*at].second.push_back(a);
        }
    }
    if (sort_ == ByDate) {
        std::stable_sort(groups.begin(), groups.end(), [](const auto& x, const auto& y) { return x.first > y.first; });
    } else if (sort_ == ByAuthor) {
        std::stable_sort(groups.begin(), groups.end(), [](const auto& x, const auto& y) { return x.first.localeAwareCompare(y.first) < 0; });
    } else if (sort_ == ByType) {
        std::stable_sort(groups.begin(), groups.end(), [](const auto& x, const auto& y) { return x.second.front()->kind < y.second.front()->kind; });
    } else if (sort_ == ByStatus) {
        std::stable_sort(groups.begin(), groups.end(), [](const auto& x, const auto& y) { return statusPlace(x.first) < statusPlace(y.first); });
    } else if (sort_ == ByCheck) {
        std::stable_sort(groups.begin(), groups.end(), [](const auto& x, const auto& y) { return x.first < y.first; }); // what is left to do first
    }

    if (reversed_) std::ranges::reverse(groups);

    std::vector<Row> rows;
    order_.clear();
    for (const auto& [group, members] : groups) {
        for (const Annotation* a : members) order_.push_back(a->id);
        rows.push_back({HeaderRow, {}, group, static_cast<int>(members.size())});
        if (collapsed_.contains(group)) continue;
        for (const Annotation* a : members) {
            rows.push_back({CommentRow, a->id, group});
            for (const Answer& answer : talkUnder(a->id, answers)) rows.push_back({ReplyRow, answer.reply->id, group, 0, answer.depth});
        }
    }
    replaceRows(std::move(rows));

    total_ = total;
    shown_ = static_cast<int>(comments.size());
    allKinds_ = QStringList{kindsHere.begin(), kindsHere.end()};
    allAuthors_ = QStringList{authorsHere.begin(), authorsHere.end()};
    allColors_ = QStringList{colorsHere.begin(), colorsHere.end()};
    allColors_.sort();
    allStatuses_ = QStringList{statusesHere.begin(), statusesHere.end()};
    std::ranges::sort(allStatuses_, {}, statusPlace);
    allChecks_ = QStringList{checksHere.begin(), checksHere.end()};
    allChecks_.sort();
    allWords_ = QStringList{wordsHere.begin(), wordsHere.end()};
    allWords_.sort(Qt::CaseSensitive);
    std::ranges::reverse(allWords_); // with words first
    allKinds_.sort();
    allAuthors_.sort(Qt::CaseInsensitive);
    emit countsChanged();
    askForText();
}

// Only the part that differs is taken out and put in, so the list stays where it was.
void CommentsModel::replaceRows(std::vector<Row> rows) {
    std::size_t head = 0;
    while (head < rows.size() && head < rows_.size() && rows[head].sameAs(rows_[head])) ++head;
    std::size_t tail = 0;
    while (tail < rows.size() - head && tail < rows_.size() - head
           && rows[rows.size() - 1 - tail].sameAs(rows_[rows_.size() - 1 - tail])) ++tail;
    const std::size_t oldEnd = rows_.size() - tail;
    const std::size_t newEnd = rows.size() - tail;
    const auto at = [](auto& list, std::size_t i) { return list.begin() + static_cast<std::ptrdiff_t>(i); };
    if (oldEnd > head) {
        beginRemoveRows({}, static_cast<int>(head), static_cast<int>(oldEnd) - 1);
        rows_.erase(at(rows_, head), at(rows_, oldEnd));
        endRemoveRows();
    }
    if (newEnd > head) {
        beginInsertRows({}, static_cast<int>(head), static_cast<int>(newEnd) - 1);
        rows_.insert(at(rows_, head), at(rows, head), at(rows, newEnd));
        endInsertRows();
    }
    rows_ = std::move(rows); // the same rows, with new counts
    if (!rows_.empty()) emit dataChanged(index(0), index(rowCount() - 1));
}

int CommentsModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : static_cast<int>(rows_.size()); }

QVariant CommentsModel::data(const QModelIndex& index, int role) const {
    if (!document_ || !index.isValid() || index.row() < 0 || index.row() >= rowCount()) return {};
    const Row& row = rows_[static_cast<std::size_t>(index.row())];
    switch (role) {
    case RowTypeRole: return static_cast<int>(row.type);
    case GroupRole: return row.group;
    case MembersRole: return row.members;
    case DepthRole: return row.depth;
    case CollapsedRole: return collapsed_.contains(row.group);
    case IdRole: return qs(row.id);
    default: break;
    }
    const Annotation* a = row.type == HeaderRow ? nullptr : document_->editor().find(row.id);
    switch (role) {
    case KindRole: return a ? QString::fromLatin1(shownKindName(*a)) : QString{};
    case AuthorRole: return a ? qs(a->author) : QString{};
    case ContentsRole: return a ? qs(a->contents) : QString{};
    case MarkedTextRole: return markedText(qs(row.id));
    case DateRole: return a ? qs(dateOf(*a)) : QString{};
    case ColorRole: return a ? qColor(a->color) : QColor{Qt::black};
    case PageRole: return a ? static_cast<int>(a->page) : -1;
    case SelectedRole: {
        const auto& selected = document_->selected();
        return a != nullptr && std::find(selected.begin(), selected.end(), row.id) != selected.end();
    }
    case EditableRole:
        return a != nullptr && document_->canEdit() && a->editable && a->kind != Kind::other && a->state != StorageState::conflict;
    case ConflictRole: return a != nullptr && a->state == StorageState::conflict;
    case SavedRole: return a != nullptr && a->state == StorageState::embedded;
    case StatusRole: return a ? qs(a->review.status) : QString{};
    case StatusByRole: return a ? qs(a->review.statusBy) : QString{};
    case CheckedRole: return a != nullptr && a->review.checked;
    default: return {};
    }
}

QHash<int, QByteArray> CommentsModel::roleNames() const {
    return {{RowTypeRole, "rowType"}, {IdRole, "annotationId"}, {GroupRole, "group"}, {MembersRole, "members"}, {DepthRole, "depth"},
            {CollapsedRole, "collapsed"}, {KindRole, "kind"}, {AuthorRole, "author"}, {ContentsRole, "contents"},
            {MarkedTextRole, "markedText"}, {DateRole, "date"}, {ColorRole, "markColor"}, {PageRole, "page"},
            {SelectedRole, "isSelected"}, {EditableRole, "isEditable"}, {ConflictRole, "isConflict"}, {SavedRole, "isSaved"}, {StatusRole, "status"},
            {StatusByRole, "statusBy"}, {CheckedRole, "isChecked"}};
}

} // namespace atlas::app
