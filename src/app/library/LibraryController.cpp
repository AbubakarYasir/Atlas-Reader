#include "app/library/LibraryController.h"

#include "app/index/LibraryMetadataPolicy.h"
#include "core/index/BookSearch.h"

#include <QCollator>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFuture>
#include <QMutex>
#include <QRegularExpression>
#include <QtConcurrentRun>
#include <QUuid>

#include <algorithm>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <utility>

namespace atlas::app {
namespace {

[[nodiscard]] std::string toUtf8(const QString& value) {
    const auto bytes = value.toUtf8();
    return {bytes.constData(), static_cast<std::size_t>(bytes.size())};
}

[[nodiscard]] std::filesystem::path toPath(const QString& value) {
#ifdef _WIN32
    return std::filesystem::path{value.toStdWString()};
#else
    const auto bytes = value.toUtf8();
    return std::filesystem::path{std::string{bytes.constData(), static_cast<std::size_t>(bytes.size())}};
#endif
}

// By the name shown, as a reader sorts: Volume 2 before Volume 10, Arabic by its alphabet.
[[nodiscard]] QCollator nameOrder() {
    QCollator order;
    order.setNumericMode(true);
    order.setCaseSensitivity(Qt::CaseInsensitive);
    return order;
}

[[nodiscard]] std::vector<atlas::index::LibraryRecord> byName(std::vector<atlas::index::LibraryRecord> books) {
    const QCollator order = nameOrder();
    // Not QCollator::sortKey: on Windows its keys put Arabic among the Latin letters.
    std::vector<std::pair<QString, std::size_t>> names;
    names.reserve(books.size());
    for (std::size_t i = 0; i < books.size(); ++i) {
        const auto stem = QString::fromStdU16String(books[i].source.stem().u16string());
        names.emplace_back(atlas::index::libraryPrimaryDisplayName(stem, QString::fromUtf8(books[i].title)), i);
    }
    std::ranges::stable_sort(names, [&order](const auto& a, const auto& b) { return order.compare(a.first, b.first) < 0; });
    std::vector<atlas::index::LibraryRecord> sorted;
    sorted.reserve(books.size());
    for (const auto& name : names) sorted.push_back(std::move(books[name.second]));
    return sorted;
}

// The books of these files, in the order of the files.
[[nodiscard]] std::vector<atlas::index::LibraryRecord> theseOf(std::vector<atlas::index::LibraryRecord> books, const QStringList& files) {
    QHash<QString, std::size_t> places;
    for (std::size_t i = 0; i < books.size(); ++i) places.insert(QString::fromStdU16String(books[i].source.generic_u16string()).toCaseFolded(), i);
    std::vector<atlas::index::LibraryRecord> chosen;
    for (const auto& file : files)
        if (const auto book = places.constFind(QDir::fromNativeSeparators(file).toCaseFolded()); book != places.cend()) chosen.push_back(books[*book]);
    return chosen;
}

// Sorting every book for each letter typed would be slow, so only those found are.
[[nodiscard]] std::vector<atlas::index::LibraryRecord> found(std::vector<atlas::index::LibraryRecord> books, const std::string& query) {
    return atlas::index::searchBooks(byName(atlas::index::searchBooks(std::move(books), query)), query);
}

} // namespace

LibraryController::LibraryController(std::filesystem::path databasePath, QObject* parent)
    : QAbstractListModel{parent},
      problemLogPath_{pathToQString(databasePath.parent_path() / "atlas-problems.log")},
      index_{std::move(databasePath)},
      enumerator_{std::make_shared<atlas::index::NativeLibraryEnumerator>()},
      scanner_{enumerator_},
      scanService_{scanner_, index_, fileIdentityProvider_},
      ingestionService_{scanService_, index_, documentInspector_, [] {
          return toUtf8(QUuid::createUuid().toString(QUuid::WithoutBraces));
      }} {
    workerContext_ = new QObject;
    workerContext_->moveToThread(&workerThread_);
    workerThread_.setObjectName(QStringLiteral("AtlasLibraryWorker"));
    workerThread_.start();
    connect(&scanWatcher_, &QFutureWatcherBase::finished, this, [this] {
        running_ = false;
        try {
            const auto summary = scanWatcher_.result();
            if (!quiet_ || summary.documentsAdded > 0) lastAddedCount_ = static_cast<int>(summary.documentsAdded);
            if (stopped_) statusKey_ = QStringLiteral("stopped");
            else if (quiet_) statusKey_ = summary.documentsAdded > 0 ? QStringLiteral("complete") : statusKey_;
            else statusKey_ = summary.inspectionFailures == 0 && summary.rootFailures == 0
                ? QStringLiteral("complete")
                : QStringLiteral("completeWithErrors");
            for (const auto& root : summary.scan.roots) {
                if (!root.failure.empty()) {
                    logProblem(QStringLiteral("Scanning folder %1: %2")
                        .arg(QString::fromStdString(root.root.id), QString::fromUtf8(root.failure)));
                }
            }
        } catch (const std::exception& error) {
            statusKey_ = QStringLiteral("error");
            logProblem(QStringLiteral("Scan: %1").arg(QString::fromUtf8(error.what())));
            if (!quiet_) emit operationError(QStringLiteral("error.scan"));
        }
        quiet_ = false;
        stopped_ = false;
        lastScanMs_ = scanTime_.elapsed();
        requestRefresh();
        emit scanningChanged();
        emit statusChanged();
        if (!removals_.empty()) takeOutFolders(true); // the scan was cut short for them
        else if (scanAgain_) startScan();             // a folder came while it ran
        else if (!changed_.empty()) changedTimer_.start();
    });
    // A folder that keeps changing (a long copy) is not read over and over.
    changedTimer_.setSingleShot(true);
    changedTimer_.setInterval(3000);
    connect(&changedTimer_, &QTimer::timeout, this, &LibraryController::scanChanged);
    fileCheck_->owner = this;
    requestRefresh();
    runOnWorker([this] { checkOpenedFiles(); });
}

LibraryController::~LibraryController() {
    folderWatch_.reset();
    {
        const std::scoped_lock lock{fileCheck_->mutex};
        fileCheck_->owner = nullptr;
    }
    cancelled_.store(true);
    scanWatcher_.waitForFinished();
    if (workerContext_ != nullptr && workerThread_.isRunning()) {
        auto* context = workerContext_;
        QMetaObject::invokeMethod(context, [context] { delete context; }, Qt::BlockingQueuedConnection);
        workerContext_ = nullptr;
    }
    workerThread_.quit();
    workerThread_.wait();
}

int LibraryController::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(records_.size());
}

QVariant LibraryController::data(const QModelIndex& modelIndex, int role) const {
    if (!modelIndex.isValid() || modelIndex.row() < 0
        || modelIndex.row() >= static_cast<int>(records_.size())) return {};
    const auto& record = records_.at(static_cast<std::size_t>(modelIndex.row()));
    switch (role) {
    case DocumentIdRole: return QString::fromUtf8(record.id);
    case TitleRole: return atlas::index::libraryDisplayTitle(QString::fromUtf8(record.title), QString{});
    case AuthorRole: return atlas::index::libraryDisplayAuthor(QString::fromUtf8(record.author));
    case SourceRole: return pathToQString(record.source);
    case FileNameRole: return pathToQString(record.source.filename());
    case FileStemRole: return atlas::index::libraryPrimaryDisplayName(
        pathToQString(record.source.stem()), QString::fromUtf8(record.title));
    case FileExtensionRole: {
        QString extension = pathToQString(record.source.extension());
        if (extension.startsWith(QLatin1Char('.'))) extension.remove(0, 1);
        return extension.toUpper();
    }
    case AvailabilityRole: return availabilityName(record.availability);
    case FavoriteRole: return favoriteIds_.contains(record.id);
    default: return {};
    }
}

QHash<int, QByteArray> LibraryController::roleNames() const {
    return {
        {DocumentIdRole, "documentId"}, {TitleRole, "bookTitle"}, {AuthorRole, "bookAuthor"},
        {SourceRole, "sourcePath"}, {FileNameRole, "fileName"}, {FileStemRole, "fileStem"},
        {FileExtensionRole, "fileExtension"}, {AvailabilityRole, "availability"},
        {FavoriteRole, "favorite"},
    };
}

QString LibraryController::query() const { return query_; }

void LibraryController::setQuery(const QString& query) {
    const auto normalized = query.trimmed();
    if (query_ == normalized) return;
    query_ = normalized;
    emit queryChanged();
    requestRefresh();
}

int LibraryController::viewMode() const { return viewMode_; }

void LibraryController::setViewMode(int mode) {
    if (mode < AllBooks || mode > Recent || viewMode_ == mode) return;
    viewMode_ = mode;
    if (mode != AllBooks && !selectedRootId_.isEmpty()) {
        selectedRootId_.clear();
        selectedRootName_.clear();
        emit selectedRootChanged();
    }
    emit viewModeChanged();
    requestRefresh();
}

bool LibraryController::scanning() const { return busy() && !quiet_; }
QString LibraryController::statusKey() const { return statusKey_; }
int LibraryController::lastAddedCount() const { return lastAddedCount_; }
int LibraryController::rootCount() const { return rootCount_; }
QVariantList LibraryController::roots() const { return roots_; }
QString LibraryController::selectedRootId() const { return selectedRootId_; }
QString LibraryController::selectedRootName() const { return selectedRootName_; }

void LibraryController::setSelectedRootId(const QString& rootId) {
    if (selectedRootId_ == rootId) return;
    selectedRootId_ = rootId;
    if (!rootId.isEmpty() && viewMode_ != AllBooks) {
        viewMode_ = AllBooks;
        emit viewModeChanged();
    }
    selectedRootName_.clear();
    for (const auto& value : roots_) {
        const auto root = value.toMap();
        if (root.value(QStringLiteral("id")).toString() == rootId) {
            selectedRootName_ = root.value(QStringLiteral("name")).toString();
            break;
        }
    }
    emit selectedRootChanged();
    requestRefresh();
}
int LibraryController::pendingCount() const { return pendingProposals_.size(); }
QVariantList LibraryController::pendingProposals() const { return pendingProposals_; }

void LibraryController::refresh() { requestRefresh(); }

// Worker thread. Books opened on their own are not under a scanned folder, so
// their files are checked directly: a deleted one shows as missing, never as
// ready to open, and nothing about it is removed. A drive that is switched off can take
// half a minute to say so for each file: the looking has a thread of its own that nothing
// waits for, not even the end of Atlas.
void LibraryController::checkOpenedFiles() {
    try {
        std::vector<std::filesystem::path> files;
        for (const auto& location : index_.openedFiles()) files.push_back(location.source);
        if (files.empty()) return;
        if (fileCheck_->running.exchange(true)) {
            fileCheck_->again = true;
            return;
        }
        std::thread{[check = fileCheck_, files = std::move(files)]() mutable {
            std::set<std::filesystem::path> present;
            for (const auto& file : files) {
                std::error_code error;
                if (std::filesystem::is_regular_file(file, error)) present.insert(file);
            }
            check->running = false;
            const std::scoped_lock lock{check->mutex};
            if (check->owner != nullptr) check->owner->takeFileCheck(std::move(files), std::move(present));
        }}.detach();
    } catch (const std::exception& error) {
        logProblem(QStringLiteral("Checking opened files: %1").arg(QString::fromUtf8(error.what())));
    }
}

void LibraryController::takeFileCheck(std::vector<std::filesystem::path> files, std::set<std::filesystem::path> present) {
    runOnWorker([this, files = std::move(files), present = std::move(present)] {
        try {
            // A book may have moved while its old place was looked at.
            for (const auto& location : index_.openedFiles()) {
                if (std::ranges::find(files, std::filesystem::path{location.source}) == files.end()) continue;
                index_.setDocumentAvailability(location.documentId, present.contains(location.source)
                    ? atlas::document::Availability::available
                    : atlas::document::Availability::missing);
            }
        } catch (const std::exception& error) {
            logProblem(QStringLiteral("Checking opened files: %1").arg(QString::fromUtf8(error.what())));
            return;
        }
        if (fileCheck_->again.exchange(false)) checkOpenedFiles();
        QMetaObject::invokeMethod(this, [this] { requestRefresh(); }, Qt::QueuedConnection);
    });
}

// Any thread. The window shows a short plain message; the exact cause goes
// here so a problem can be traced afterwards, without the names of folders and books.
QString LibraryController::withoutPlaces(QString text) {
    static const QRegularExpression place{QStringLiteral(R"re("[^"]*[\\/][^"]*"|(?:[A-Za-z]:[\\/]|\\\\).*)re")};
    return text.replace(place, QStringLiteral("(place)"));
}

void LibraryController::logProblem(const QString& cause) const {
    const QString message = withoutPlaces(cause);
    qWarning().noquote() << "atlas.library" << message;
    static QMutex mutex;
    const QMutexLocker lock{&mutex};
    QFile file{problemLogPath_};
    if (file.size() > 1024 * 1024) file.remove();
    if (!file.open(QIODevice::Append | QIODevice::Text)) return;
    file.write(QDateTime::currentDateTime().toString(Qt::ISODate).toUtf8());
    file.write("  ");
    file.write(message.toUtf8());
    file.write("\n");
}

void LibraryController::addRoot(const QUrl& folder) {
    const auto localPath = QDir::cleanPath(folder.toLocalFile());
    if (localPath.isEmpty() || !QFileInfo{localPath}.isDir()) {
        emit operationError(QStringLiteral("error.notFolder"));
        return;
    }
    // During a scan the folder is taken in at once, and its books after the scan.
    const bool later = busy();
    if (later) {
        scanAgain_ = true;
    } else {
        scanPreparationPending_ = true;
        statusKey_ = QStringLiteral("scanning");
        emit scanningChanged();
        emit statusChanged();
    }
    const auto source = toPath(localPath);
    const auto rootId = toUtf8(QUuid::createUuid().toString(QUuid::WithoutBraces));
    runOnWorker([this, source, localPath, rootId, later] {
        try {
            const auto persistedRoots = index_.roots();
            const bool exists = std::any_of(persistedRoots.begin(), persistedRoots.end(), [&](const auto& root) {
                return pathToQString(root.source).compare(localPath, Qt::CaseInsensitive) == 0;
            });
            if (!exists) {
                index_.registerRoot({rootId, source, atlas::index::LibraryRootAvailability::available});
                index_.showBooksIn(source);
            }
            const QString name = QDir{localPath}.isRoot() ? QDir::toNativeSeparators(localPath) : QFileInfo{localPath}.fileName();
            QMetaObject::invokeMethod(this, [this, id = QString::fromStdString(rootId), name, added = !exists] { emit folderTaken(id, name, added); }, Qt::QueuedConnection);
            if (later) {
                QMetaObject::invokeMethod(this, [this] { requestRefresh(); }, Qt::QueuedConnection);
                return;
            }
            std::vector<atlas::index::LibraryScanRoot> roots;
            for (const auto& root : index_.roots()) roots.push_back({root.id, root.source});
            QMetaObject::invokeMethod(this, [this, roots = std::move(roots)]() mutable {
                beginScan(std::move(roots));
            }, Qt::QueuedConnection);
        } catch (const std::exception& error) {
            if (later) {
                reportWorkerError(QStringLiteral("error.librarySave"), QString::fromUtf8(error.what()));
                return;
            }
            const auto message = QString::fromUtf8(error.what());
            QMetaObject::invokeMethod(this, [this, message] { setScanPreparationFailed(message); }, Qt::QueuedConnection);
        }
    });
}

void LibraryController::rescan() {
    if (busy() && quiet_) { // now it was asked for: everything, once this one ends
        scanAgain_ = true;
        cancelled_.store(true);
        return;
    }
    startScan();
}

void LibraryController::stopScan() {
    if (!scanning()) return;
    stopped_ = true;
    scanAgain_ = false;
    changed_.clear();
    cancelled_.store(true);
}

void LibraryController::watchFolders() {
    folderWatch_ = std::make_unique<FolderWatch>();
    connect(folderWatch_.get(), &FolderWatch::changed, this, [this](const QString& folder) {
        changed_.insert(toUtf8(folder));
        if (!busy() && !changedTimer_.isActive()) changedTimer_.start(static_cast<int>(std::clamp<qint64>(lastScanMs_ * 5, 3000, 60'000)));
    });
    connect(folderWatch_.get(), &FolderWatch::unreachable, this, &LibraryController::folderUnreachable);
    requestRefresh();
}

void LibraryController::scanChanged() {
    if (busy() || changed_.empty()) return; // the scan that runs starts this again when it ends
    quiet_ = true;
    scanPreparationPending_ = true;
    runOnWorker([this, folders = std::exchange(changed_, {})] {
        std::vector<atlas::index::LibraryScanRoot> roots;
        try {
            for (const auto& root : index_.roots())
                if (folders.contains(root.id)) roots.push_back({root.id, root.source});
        } catch (const std::exception& error) {
            logProblem(QStringLiteral("Looking at changed folders: %1").arg(QString::fromUtf8(error.what())));
        }
        QMetaObject::invokeMethod(this, [this, roots = std::move(roots)]() mutable {
            if (!roots.empty() || !removals_.empty()) {
                beginScan(std::move(roots));
                return;
            }
            scanPreparationPending_ = false;
            quiet_ = false;
            if (scanAgain_) startScan();
        }, Qt::QueuedConnection);
    });
}

void LibraryController::folderUnreachable(const QString& folderId) {
    runOnWorker([this, id = toUtf8(folderId)] {
        try {
            index_.setRootAvailability(id, atlas::index::LibraryRootAvailability::offline);
        } catch (const std::exception& error) { // taken out of the library meanwhile
            logProblem(QStringLiteral("A folder that cannot be reached: %1").arg(QString::fromUtf8(error.what())));
            return;
        }
        QMetaObject::invokeMethod(this, [this] { requestRefresh(); }, Qt::QueuedConnection);
    });
}

void LibraryController::locateRoot(const QString& rootId, const QUrl& to) {
    const auto place = QDir::cleanPath(to.toLocalFile());
    if (busy()) cancelled_.store(true); // it reads the old place
    runOnWorker([this, id = toUtf8(rootId), place] {
        try {
            const auto source = toPath(place);
            std::filesystem::path old;
            for (const auto& root : index_.roots()) {
                if (root.id == id) old = root.source;
                else if (pathToQString(root.source).compare(place, Qt::CaseInsensitive) == 0) {
                    reportWorkerError(QStringLiteral("error.folderInLibrary"), place);
                    return;
                }
            }
            // One of its books must be there, or the wrong folder was chosen.
            const auto files = index_.filesOfRoot(id);
            const bool right = files.empty() || std::ranges::any_of(files, [&](const auto& file) {
                std::error_code error;
                return std::filesystem::is_regular_file(source / file.lexically_relative(old), error);
            });
            if (old.empty() || !right) {
                reportWorkerError(QStringLiteral("error.folderOther"), place);
                return;
            }
            QStringList before;
            QStringList after;
            for (const auto& [from, now] : index_.moveRoot(id, source)) {
                before.append(pathToQString(from));
                after.append(pathToQString(now));
            }
            QMetaObject::invokeMethod(this, [this, from = pathToQString(old), place, before, after] {
                emit placeMoved(from, place, before, after);
                requestRefresh();
                if (busy()) scanAgain_ = true;
                else startScan();
            }, Qt::QueuedConnection);
        } catch (const std::exception& error) { reportWorkerError(QStringLiteral("error.librarySave"), QString::fromUtf8(error.what())); }
    });
}

void LibraryController::removeRoot(const QString& rootId) {
    if (rootId.isEmpty()) return;
    if (rootId == selectedRootId_) setSelectedRootId({});
    removals_.push_back(toUtf8(rootId));
    if (busy()) cancelled_.store(true);
    else takeOutFolders(false);
}

void LibraryController::takeOutFolders(bool scanAgain) {
    runOnWorker([this, scanAgain, folders = std::exchange(removals_, {})] {
        try {
            for (const auto& folder : folders) index_.removeRoot(folder);
        } catch (const std::exception& error) { reportWorkerError(QStringLiteral("error.librarySave"), QString::fromUtf8(error.what())); }
        checkOpenedFiles();
        QMetaObject::invokeMethod(this, [this, scanAgain] {
            requestRefresh();
            if (scanAgain || scanAgain_) startScan();
        }, Qt::QueuedConnection);
    });
}

void LibraryController::setFavorite(const QString& documentId, bool favorite) {
    const auto id = toUtf8(documentId);
    runOnWorker([this, id, favorite] {
        try {
            index_.setFavorite(id, favorite);
            QMetaObject::invokeMethod(this, [this] { requestRefresh(); }, Qt::QueuedConnection);
        } catch (const std::exception& error) { reportWorkerError(QStringLiteral("error.librarySave"), QString::fromUtf8(error.what())); }
    });
}

void LibraryController::removeBook(const QString& documentId) {
    runOnWorker([this, id = toUtf8(documentId)] {
        try {
            index_.takeOutBook(id);
            QMetaObject::invokeMethod(this, [this] { requestRefresh(); }, Qt::QueuedConnection);
        } catch (const std::exception& error) { reportWorkerError(QStringLiteral("error.librarySave"), QString::fromUtf8(error.what())); }
    });
}

void LibraryController::locateBook(const QString& documentId, const QString& oldPath, const QUrl& file) {
    const auto place = QDir::cleanPath(file.toLocalFile());
    runOnWorker([this, id = toUtf8(documentId), oldPath, place] {
        try {
            const auto source = toPath(place);
            for (const auto& other : index_.documentsAtPath(source)) {
                if (other == id || !index_.holdsWork(other)) continue;
                reportWorkerError(QStringLiteral("error.bookKnown"), place);
                return;
            }
            index_.keepOneRecord(id, source);
            index_.moveBook(id, source, fileIdentityProvider_.inspect(source).identity);
            QMetaObject::invokeMethod(this, [this, oldPath, place] {
                emit placeMoved(oldPath, place, {oldPath}, {place});
                requestRefresh();
            }, Qt::QueuedConnection);
        } catch (const std::exception& error) { reportWorkerError(QStringLiteral("error.librarySave"), QString::fromUtf8(error.what())); }
    });
}

void LibraryController::setRecentFiles(const QStringList& paths) {
    recentFiles_ = paths;
    if (viewMode_ == Recent) requestRefresh();
}

void LibraryController::findBooks(const QString& text, int requestId, int limit) {
    const auto query = toUtf8(text.trimmed());
    const auto cap = static_cast<std::size_t>(std::clamp(limit, 1, 50));
    runOnWorker([this, query, requestId, cap] {
        QVariantList books;
        try {
            if (!query.empty()) {
                for (const auto& record : found(index_.allRecords(), query)) {
                    if (books.size() >= static_cast<qsizetype>(cap)) break;
                    books.append(QVariantMap{{QStringLiteral("documentId"), QString::fromUtf8(record.id)},
                                             {QStringLiteral("title"), QString::fromUtf8(record.title)},
                                             {QStringLiteral("author"), QString::fromUtf8(record.author)},
                                             {QStringLiteral("path"), pathToQString(record.source)}});
                }
            }
        } catch (const std::exception& error) { reportWorkerError(QStringLiteral("error.libraryRead"), QString::fromUtf8(error.what())); }
        QMetaObject::invokeMethod(this, [this, requestId, books] { emit booksFound(requestId, books); },
                                  Qt::QueuedConnection);
    });
}

void LibraryController::openFoundBook(const QString& documentId, const QString& path) {
    if (path.isEmpty()) return;
    emit openDocumentRequested(QUrl::fromLocalFile(path));
    const auto id = toUtf8(documentId);
    const auto openedAt = QDateTime::currentMSecsSinceEpoch();
    runOnWorker([this, id, openedAt] {
        try {
            index_.recordOpened(id, openedAt);
            QMetaObject::invokeMethod(this, [this] { requestRefresh(); }, Qt::QueuedConnection);
        } catch (const std::exception& error) { reportWorkerError(QStringLiteral("error.librarySave"), QString::fromUtf8(error.what())); }
    });
}

void LibraryController::openInReader(const QString& documentId) {
    const auto found = std::find_if(records_.begin(), records_.end(), [&](const auto& record) {
        return QString::fromUtf8(record.id) == documentId;
    });
    if (found == records_.end() || found->source.empty()) return;
    emit openDocumentRequested(QUrl::fromLocalFile(pathToQString(found->source)));
    const auto id = found->id;
    const auto openedAt = QDateTime::currentMSecsSinceEpoch();
    runOnWorker([this, id, openedAt] {
        try {
            index_.recordOpened(id, openedAt);
            QMetaObject::invokeMethod(this, [this] { requestRefresh(); }, Qt::QueuedConnection);
        } catch (const std::exception& error) { reportWorkerError(QStringLiteral("error.librarySave"), QString::fromUtf8(error.what())); }
    });
}

void LibraryController::applyProposal(const QString& proposalId) {
    const auto id = toUtf8(proposalId);
    runOnWorker([this, id] {
        try {
            index_.applyReconciliation(id);
            QMetaObject::invokeMethod(this, [this] { requestRefresh(); }, Qt::QueuedConnection);
        } catch (const std::exception& error) { reportWorkerError(QStringLiteral("error.librarySave"), QString::fromUtf8(error.what())); }
    });
}

void LibraryController::dismissProposal(const QString& proposalId) {
    const auto id = toUtf8(proposalId);
    runOnWorker([this, id] {
        try {
            index_.dismissReconciliation(id);
            QMetaObject::invokeMethod(this, [this] { requestRefresh(); }, Qt::QueuedConnection);
        } catch (const std::exception& error) { reportWorkerError(QStringLiteral("error.librarySave"), QString::fromUtf8(error.what())); }
    });
}

void LibraryController::requestRefresh() {
    const auto revision = ++refreshRevision_;
    const auto query = query_;
    const auto selectedRootId = selectedRootId_;
    const auto viewMode = viewMode_;
    runOnWorker([this, revision, query, selectedRootId, viewMode, recent = recentFiles_] {
        if (revision != refreshRevision_.load()) return; // another letter was typed since
        struct Snapshot final {
            std::vector<atlas::index::LibraryRecord> records;
            std::set<std::string> favoriteIds;
            QVariantList roots;
            QVariantList proposals;
            QString selectedRootName;
        } snapshot;

        try {
            snapshot.records = viewMode == Recent ? theseOf(index_.allRecords(), recent)
                : viewMode == Favorites          ? index_.favorites()
                                                 : index_.recordsForRoot(toUtf8(selectedRootId));
            if (!query.isEmpty()) snapshot.records = found(std::move(snapshot.records), toUtf8(query));
            else if (viewMode != Recent) snapshot.records = byName(std::move(snapshot.records));

            for (const auto& favorite : index_.favorites()) snapshot.favoriteIds.insert(favorite.id);
            for (const auto& root : index_.roots()) {
                QVariantMap item;
                item.insert(QStringLiteral("id"), QString::fromUtf8(root.id));
                item.insert(QStringLiteral("path"), pathToQString(root.source));
                const auto name = pathToQString(root.source.filename());
                item.insert(QStringLiteral("name"), name.isEmpty() ? pathToQString(root.source) : name);
                item.insert(QStringLiteral("availability"),
                    root.availability == atlas::index::LibraryRootAvailability::available ? QStringLiteral("available")
                    : root.availability == atlas::index::LibraryRootAvailability::offline ? QStringLiteral("offline")
                    : root.availability == atlas::index::LibraryRootAvailability::permissionDenied ? QStringLiteral("denied")
                                                                                                    : QStringLiteral("partial"));
                snapshot.roots.push_back(item);
                if (QString::fromUtf8(root.id) == selectedRootId) {
                    snapshot.selectedRootName = item.value(QStringLiteral("name")).toString();
                }
            }
            std::ranges::stable_sort(snapshot.roots, [order = nameOrder()](const QVariant& a, const QVariant& b) {
                return order.compare(a.toMap().value(QStringLiteral("name")).toString(), b.toMap().value(QStringLiteral("name")).toString()) < 0;
            });
            for (const auto& proposal : index_.reconciliationProposals()) {
                if (proposal.state != atlas::index::ReconciliationProposalState::pending) continue;
                QVariantMap item;
                item.insert(QStringLiteral("id"), QString::fromUtf8(proposal.id));
                item.insert(QStringLiteral("beforePath"), pathToQString(proposal.previousSource));
                item.insert(QStringLiteral("candidatePath"), pathToQString(proposal.candidateSource));
                item.insert(QStringLiteral("canApply"), proposal.mayRelinkAutomatically);
                item.insert(QStringLiteral("decision"), proposal.mayRelinkAutomatically
                    ? QStringLiteral("move") : QStringLiteral("ambiguous"));
                snapshot.proposals.push_back(item);
            }
        } catch (const std::exception& error) {
            reportWorkerError(QStringLiteral("error.libraryRead"), QString::fromUtf8(error.what()));
            return;
        }

        QMetaObject::invokeMethod(this, [this, revision, snapshot = std::move(snapshot)]() mutable {
            if (revision != refreshRevision_) return;
            beginResetModel();
            records_ = std::move(snapshot.records);
            favoriteIds_ = std::move(snapshot.favoriteIds);
            endResetModel();
            roots_ = std::move(snapshot.roots);
            pendingProposals_ = std::move(snapshot.proposals);
            rootCount_ = roots_.size();
            if (selectedRootName_ != snapshot.selectedRootName) {
                selectedRootName_ = std::move(snapshot.selectedRootName);
                emit selectedRootChanged();
            }
            if (folderWatch_) {
                std::map<std::string, std::filesystem::path> folders;
                for (const auto& root : std::as_const(roots_))
                    folders.emplace(toUtf8(root.toMap().value(QStringLiteral("id")).toString()), toPath(root.toMap().value(QStringLiteral("path")).toString()));
                folderWatch_->watch(folders);
            }
            emit rootsChanged();
            emit rootCountChanged();
            emit pendingProposalsChanged();
        }, Qt::QueuedConnection);
    });
}

void LibraryController::runOnWorker(std::function<void()> task) {
    if (workerContext_ == nullptr) return;
    QMetaObject::invokeMethod(workerContext_, std::move(task), Qt::QueuedConnection);
}

void LibraryController::reportWorkerError(const QString& key, const QString& detail) {
    logProblem(detail);
    QMetaObject::invokeMethod(this, [this, key] { emit operationError(key); }, Qt::QueuedConnection);
}

void LibraryController::startScan() {
    if (busy()) return;
    scanAgain_ = false;
    quiet_ = false;
    stopped_ = false;
    scanPreparationPending_ = true;
    lastAddedCount_ = 0;
    statusKey_ = QStringLiteral("scanning");
    emit statusChanged();
    emit scanningChanged();
    runOnWorker([this] {
        checkOpenedFiles();
        try {
            std::vector<atlas::index::LibraryScanRoot> roots;
            for (const auto& root : index_.roots()) roots.push_back({root.id, root.source});
            QMetaObject::invokeMethod(this, [this, roots = std::move(roots)]() mutable {
                beginScan(std::move(roots));
            }, Qt::QueuedConnection);
        } catch (const std::exception& error) {
            const auto message = QString::fromUtf8(error.what());
            QMetaObject::invokeMethod(this, [this, message] { setScanPreparationFailed(message); }, Qt::QueuedConnection);
        }
    });
}

void LibraryController::beginScan(std::vector<atlas::index::LibraryScanRoot> roots) {
    scanPreparationPending_ = false;
    if (!removals_.empty()) {
        emit scanningChanged();
        takeOutFolders(true);
        return;
    }
    if (roots.empty()) {
        statusKey_ = QStringLiteral("noRoots");
        emit statusChanged();
        emit scanningChanged();
        if (scanAgain_) startScan();
        return;
    }
    cancelled_.store(stopped_);
    scanTime_.start();
    running_ = true;
    scanWatcher_.setFuture(QtConcurrent::run([this, roots = std::move(roots)] {
        QElapsedTimer sinceShown;
        sinceShown.start();
        return ingestionService_.ingest(roots, cancelled_, QDateTime::currentMSecsSinceEpoch(), [this, &sinceShown] {
            // Books show while the scan still runs, but the list is not rebuilt for every one.
            if (sinceShown.elapsed() < 1000) return;
            sinceShown.restart();
            QMetaObject::invokeMethod(this, [this] { requestRefresh(); }, Qt::QueuedConnection);
        });
    }));
    emit scanningChanged();
}

void LibraryController::setScanPreparationFailed(const QString& message) {
    scanPreparationPending_ = false;
    statusKey_ = QStringLiteral("error");
    logProblem(QStringLiteral("Preparing a scan: %1").arg(message));
    emit statusChanged();
    emit scanningChanged();
    emit operationError(QStringLiteral("error.scan"));
    if (!removals_.empty()) takeOutFolders(false);
    else if (scanAgain_) startScan();
}

QString LibraryController::availabilityName(atlas::document::Availability availability) {
    switch (availability) {
    case atlas::document::Availability::available: return QStringLiteral("available");
    case atlas::document::Availability::locked: return QStringLiteral("locked");
    case atlas::document::Availability::readOnly: return QStringLiteral("readOnly");
    case atlas::document::Availability::offline: return QStringLiteral("offline");
    case atlas::document::Availability::missing: return QStringLiteral("missing");
    case atlas::document::Availability::cloudPlaceholder: return QStringLiteral("cloud");
    case atlas::document::Availability::unreadable: return QStringLiteral("unreadable");
    case atlas::document::Availability::unsupported: return QStringLiteral("unsupported");
    }
    return QStringLiteral("unknown");
}

QString LibraryController::pathToQString(const std::filesystem::path& path) {
#ifdef _WIN32
    return QString::fromStdWString(path.wstring());
#else
    const auto bytes = path.generic_u8string();
    return QString::fromUtf8(reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size()));
#endif
}

} // namespace atlas::app
