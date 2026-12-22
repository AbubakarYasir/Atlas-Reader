#include "app/reader/BooksSearch.h"

#include "app/document/DocumentCapabilityCheck.h"
#include "app/index/NativeFileIdentityProvider.h"
#include "app/reader/ReaderController.h"
#include "app/reader/SearchSnippet.h"
#include "app/storage/ExportFile.h"

#include <QBuffer>
#include <QCollator>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPdfDocument>
#include <QPdfSelection>
#include <QtConcurrentRun>

#include <algorithm>
#include <filesystem>
#include <unordered_set>

namespace atlas::app {

void BooksSearchWorker::collect(quint64 id, const QString& folder, std::vector<Book>& books) const {
    QFileInfoList entries = QDir{folder}.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
    QCollator order;
    order.setNumericMode(true);
    std::ranges::sort(entries, [&](const QFileInfo& a, const QFileInfo& b) {
        if (a.isDir() != b.isDir()) return b.isDir(); // a folder's own books first
        return order.compare(a.fileName(), b.fileName()) < 0;
    });
    for (const QFileInfo& entry : std::as_const(entries)) {
        if (superseded(id)) return;
        if (entry.isSymLink() || entry.isJunction()) continue; // these can lead round in a circle
        if (entry.isDir()) collect(id, entry.absoluteFilePath(), books);
        else if (entry.suffix().compare(QStringLiteral("pdf"), Qt::CaseInsensitive) == 0) books.push_back({entry.absoluteFilePath(), {}});
    }
}

bool BooksSearchWorker::searchBook(quint64 id, const Book& book, const std::u16string& query, const reader::SearchOptions& options, int most, QVariantList& hits) const {
    // Reading a book that is kept online only would download it.
    const auto file = index::NativeFileIdentityProvider{}.inspect(std::filesystem::path{book.path.toStdU16String()});
    if (file.state != index::FileIdentityState::available || file.cloudOnly) return false;
    QFile source{book.path};
    if (!source.open(QIODevice::ReadOnly)) return false;
    // Read whole and let go, so that saving the book meanwhile is not in the way of this.
    constexpr qint64 kReadWhole = 256 * 1024 * 1024;
    QBuffer bytes;
    QIODevice* device = &source;
    if (source.size() <= kReadWhole) {
        bytes.setData(source.readAll());
        source.close();
        bytes.open(QIODevice::ReadOnly);
        device = &bytes;
    }
    QPdfDocument document;
    if (!book.password.isEmpty()) document.setPassword(book.password);
    document.load(device);
    if (document.status() != QPdfDocument::Status::Ready) return false;
    QString next = document.getAllText(0).text();
    for (int page = 0; page < document.pageCount(); ++page) {
        if (superseded(id)) return true;
        const QString text = std::exchange(next, page + 1 < document.pageCount() ? document.getAllText(page + 1).text() : QString{});
        const std::u16string words = text.toStdU16String();
        int nth = 0;
        const auto keep = [&](QVariantMap hit) {
            hit.insert(QStringLiteral("kind"), QStringLiteral("hit"));
            hit.insert(QStringLiteral("path"), book.path);
            hit.insert(QStringLiteral("page"), page);
            hit.insert(QStringLiteral("nth"), nth++);
            hits.push_back(hit);
        };
        for (const auto& match : reader::findMatches(words, query, options)) {
            if (hits.size() >= most) return true;
            keep(snippetMap(text, static_cast<qsizetype>(match.start), static_cast<qsizetype>(match.length)));
        }
        for (const auto& over : reader::findOverPages(words, next.toStdU16String(), query, options)) {
            if (hits.size() >= most) return true;
            keep(snippetOver(text, over.onFirst, next, over.onNext));
        }
    }
    return true;
}

void BooksSearchWorker::run(quint64 id, std::vector<Book> books, const QStringList& folders, const QString& query, const reader::SearchOptions& options) {
    for (const QString& folder : folders) collect(id, folder, books);
    if (superseded(id)) return;
    // A folder inside another library folder brings its books twice.
    std::unordered_set<QString> seen;
    std::erase_if(books, [&](const Book& book) { return !seen.insert(QDir::cleanPath(book.path).toCaseFolded()).second; });
    emit started(id, static_cast<int>(books.size()));
    const std::u16string words = query.toStdU16String();
    int room = BooksSearch::kMostResults;
    for (const Book& book : books) {
        if (superseded(id)) return;
        QVariantList hits;
        const bool searched = searchBook(id, book, words, options, room + 1, hits);
        const bool more = hits.size() > room;
        if (more) hits.resize(room);
        room -= static_cast<int>(hits.size());
        emit bookDone(id, book.path, hits, searched);
        if (more) {
            emit finished(id, true);
            return;
        }
    }
    emit finished(id, false);
}

BooksSearch::BooksSearch(ReaderController* books, QObject* parent) : QAbstractListModel{parent}, controller_{books} {
    worker_ = new BooksSearchWorker{latest_};
    worker_->moveToThread(&thread_);
    connect(&thread_, &QThread::finished, worker_, &QObject::deleteLater);
    connect(worker_, &BooksSearchWorker::started, this, [this](quint64 id, int count) {
        if (id != latest_->load()) return;
        total_ = count;
        emit changed();
    });
    connect(worker_, &BooksSearchWorker::bookDone, this, [this](quint64 id, const QString& path, const QVariantList& hits, bool searched) {
        if (id != latest_->load()) return;
        ++done_;
        if (!searched) ++skipped_;
        if (!hits.isEmpty()) {
            const int row = rowCount();
            beginInsertRows({}, row, row + static_cast<int>(hits.size()));
            books_.push_back({path, hits});
            endInsertRows();
            found_ += static_cast<int>(hits.size());
        }
        emit changed();
    });
    connect(worker_, &BooksSearchWorker::finished, this, [this](quint64 id, bool full) {
        if (id != latest_->load()) return;
        running_ = false;
        full_ = full;
        emit changed();
    });
    thread_.setObjectName(QStringLiteral("AtlasBooksSearch"));
}

BooksSearch::~BooksSearch() {
    latest_->fetch_add(1);
    thread_.quit();
    thread_.wait();
}

void BooksSearch::searchOpenBooks(const QString& query, int flags) {
    std::vector<BooksSearchWorker::Book> books;
    for (int row = 0; row < controller_->rowCount(); ++row) {
        const auto id = controller_->data(controller_->index(row), ReaderController::SessionIdRole).toULongLong();
        if (const auto source = controller_->renderSource(id)) books.push_back({source->path, source->password});
        else if (controller_->data(controller_->index(row), ReaderController::StatusRole) == QStringLiteral("asleep"))
            books.push_back({controller_->data(controller_->index(row), ReaderController::SourceRole).toString(), {}});
    }
    start(std::move(books), {}, query, flags);
}

void BooksSearch::searchFolders(const QString& query, int flags, const QStringList& folders) { start({}, folders, query, flags); }

void BooksSearch::start(std::vector<BooksSearchWorker::Book> books, const QStringList& folders, const QString& query, int flags) {
    const quint64 id = latest_->fetch_add(1) + 1;
    beginResetModel();
    books_.clear();
    endResetModel();
    query_ = query.trimmed();
    flags_ = flags;
    found_ = done_ = total_ = skipped_ = 0;
    full_ = false;
    running_ = !query_.isEmpty();
    emit changed();
    if (!running_) return;
    if (!thread_.isRunning()) thread_.start(QThread::LowPriority);
    QMetaObject::invokeMethod(worker_, [worker = worker_, id, books = std::move(books), folders, words = query_, options = reader::searchOptions(flags)] {
        worker->run(id, books, folders, words, options);
    }, Qt::QueuedConnection);
}

void BooksSearch::stop() {
    if (!running_) return;
    latest_->fetch_add(1);
    running_ = false;
    emit changed();
}

std::pair<std::size_t, int> BooksSearch::bookAt(int row) const {
    int top = 0;
    for (std::size_t book = 0; book < books_.size(); ++book) {
        if (row < top + books_[book].rows()) return {book, top};
        top += books_[book].rows();
    }
    return {books_.size(), top};
}

int BooksSearch::rowCount(const QModelIndex& parent) const {
    int rows = 0;
    if (!parent.isValid()) for (const Found& book : books_) rows += book.rows();
    return rows;
}

QHash<int, QByteArray> BooksSearch::roleNames() const { return {{Qt::UserRole, "modelData"}}; }

QVariant BooksSearch::data(const QModelIndex& index, int role) const {
    if (role != Qt::UserRole || !index.isValid()) return {};
    const auto [at, top] = bookAt(index.row());
    if (at >= books_.size()) return {};
    const Found& book = books_[at];
    if (index.row() > top) return book.hits.at(index.row() - top - 1);
    return QVariantMap{{QStringLiteral("kind"), QStringLiteral("book")},
                       {QStringLiteral("path"), book.path},
                       {QStringLiteral("title"), QFileInfo{book.path}.completeBaseName()},
                       {QStringLiteral("count"), book.hits.size()},
                       {QStringLiteral("folded"), book.folded}};
}

void BooksSearch::fold(int row, bool folded) {
    const auto [at, top] = bookAt(row);
    if (at >= books_.size() || books_[at].folded == folded) return;
    Found& book = books_[at];
    const int first = top + 1;
    const int last = top + static_cast<int>(book.hits.size());
    if (folded) {
        beginRemoveRows({}, first, last);
        book.folded = true;
        endRemoveRows();
    } else {
        beginInsertRows({}, first, last);
        book.folded = false;
        endInsertRows();
    }
    emit dataChanged(index(top), index(top));
}

int BooksSearch::bookFrom(int row, int step) const {
    if (books_.empty()) return -1;
    const auto [at, top] = bookAt(std::max(0, row));
    if (step > 0) return row < 0 ? 0 : at + 1 < books_.size() ? top + books_[at].rows() : -1;
    if (row > top) return top;
    return at > 0 ? top - books_[at - 1].rows() : -1;
}

namespace {

struct SavedBook final {
    QString title;
    QString path;
    QString password;
    QVariantList hits;
    bool mayCopy{};
};

QByteArray resultsFile(const std::vector<SavedBook>& books, const QVariantMap& names, bool markdown) {
    const auto word = [&](const char* key) { return names.value(QString::fromLatin1(key)).toString(); };
    QString out = markdown ? QStringLiteral("# ") + markdownText(word("title")) + u'\n'
                           : QStringList{csvCell(word("book")), csvCell(word("page")), csvCell(word("found")), csvCell(word("text"))}.join(u',') + QStringLiteral("\r\n");
    for (const SavedBook& book : books) {
        if (markdown) out += QStringLiteral("\n## ") + markdownText(book.title) + QStringLiteral("\n\n");
        for (const QVariant& value : book.hits) {
            const QVariantMap hit = value.toMap();
            const auto part = [&](const char* key) { return book.mayCopy ? hit.value(QString::fromLatin1(key)).toString().normalized(QString::NormalizationForm_KC) : QString{}; };
            const QString before = part("before");
            const QString match = part("match");
            const QString after = part("after");
            const QString label = hit.value(QStringLiteral("label")).toString();
            const int number = hit.value(QStringLiteral("page")).toInt();
            const QString page = !label.isEmpty() ? label : number < 0 ? QString{} : QString::number(number + 1);
            if (!markdown) {
                out += QStringList{csvCell(book.title), csvCell(page), csvCell(match), csvCell((before + match + after).simplified())}.join(u',') + QStringLiteral("\r\n");
                continue;
            }
            out += QStringLiteral("- ") + (page.isEmpty() ? QString{} : markdownText(word("pageHeading").arg(page)));
            if (!match.isEmpty()) out += (page.isEmpty() ? QString{} : QStringLiteral(": ")) + markdownText(before) + QStringLiteral("**") + markdownText(match) + QStringLiteral("**") + markdownText(after);
            out += u'\n';
        }
    }
    return (markdown ? QByteArray{} : QByteArray{"\xEF\xBB\xBF"}) + out.toUtf8();
}

} // namespace

void BooksSearch::save(const QUrl& file, const QVariantMap& one, const QVariantMap& names) {
    std::vector<SavedBook> books;
    if (const QString path = one.value(QStringLiteral("path")).toString(); !path.isEmpty()) {
        books.push_back({one.value(QStringLiteral("title")).toString(), path, controller_->passwordForPath(path), one.value(QStringLiteral("hits")).toList()});
    } else {
        for (const Found& book : books_) books.push_back({QFileInfo{book.path}.completeBaseName(), book.path, controller_->passwordForPath(book.path), book.hits});
    }
    const QString target = file.toLocalFile();
    QtConcurrent::run([books = std::move(books), target, names]() mutable {
        int withoutText = 0;
        for (SavedBook& book : books) {
            book.mayCopy = checkDocumentCapabilities(book.path, book.password, {}).assessment.capabilities.canCopyText;
            if (!book.mayCopy) ++withoutText;
        }
        return std::pair{writeExportFile(target, {}, resultsFile(books, names, target.endsWith(QStringLiteral(".md"), Qt::CaseInsensitive))), withoutText};
    }).then(this, [this, target](const std::pair<QString, int>& done) { emit resultsSaved(done.first, target, done.second); });
}

} // namespace atlas::app
