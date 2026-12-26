#pragma once

#include "app/index/LibraryIngestionService.h"
#include "app/index/NativeFileIdentityProvider.h"
#include "app/index/NativeLibraryEnumerator.h"
#include "app/index/QtPdfDocumentInspector.h"
#include "app/index/SqliteLibraryIndex.h"
#include "app/library/FolderWatch.h"

#include <QAbstractListModel>
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <vector>

namespace atlas::app {

class LibraryController final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    Q_PROPERTY(int viewMode READ viewMode WRITE setViewMode NOTIFY viewModeChanged)
    Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged)
    Q_PROPERTY(QString statusKey READ statusKey NOTIFY statusChanged)
    Q_PROPERTY(int lastAddedCount READ lastAddedCount NOTIFY statusChanged)
    Q_PROPERTY(int rootCount READ rootCount NOTIFY rootCountChanged)
    Q_PROPERTY(QVariantList roots READ roots NOTIFY rootsChanged)
    Q_PROPERTY(QString selectedRootId READ selectedRootId WRITE setSelectedRootId NOTIFY selectedRootChanged)
    Q_PROPERTY(QString selectedRootName READ selectedRootName NOTIFY selectedRootChanged)
    Q_PROPERTY(int pendingCount READ pendingCount NOTIFY pendingProposalsChanged)
    Q_PROPERTY(QVariantList pendingProposals READ pendingProposals NOTIFY pendingProposalsChanged)

public:
    enum Role {
        DocumentIdRole = Qt::UserRole + 1,
        TitleRole,
        AuthorRole,
        SourceRole,
        FileNameRole,
        FileStemRole,
        FileExtensionRole,
        AvailabilityRole,
        FavoriteRole,
    };
    Q_ENUM(Role)

    enum ViewMode { AllBooks = 0, Favorites = 1, Recent = 2 };
    Q_ENUM(ViewMode)

    explicit LibraryController(std::filesystem::path databasePath, QObject* parent = nullptr);
    ~LibraryController() override;

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] QString query() const;
    void setQuery(const QString& query);
    [[nodiscard]] int viewMode() const;
    void setViewMode(int mode);
    [[nodiscard]] bool scanning() const;
    [[nodiscard]] QString statusKey() const;
    [[nodiscard]] int lastAddedCount() const;
    [[nodiscard]] int rootCount() const;
    [[nodiscard]] QVariantList roots() const;
    [[nodiscard]] QString selectedRootId() const;
    void setSelectedRootId(const QString& rootId);
    [[nodiscard]] QString selectedRootName() const;
    [[nodiscard]] int pendingCount() const;
    [[nodiscard]] QVariantList pendingProposals() const;

    Q_INVOKABLE void addRoot(const QUrl& folder);
    // The lists again from the database (a book was just opened on its own).
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void rescan();
    // Ends the scan that runs. What it found so far stays.
    Q_INVOKABLE void stopScan();
    // A cause as the problem log keeps it: without the names of folders and books.
    [[nodiscard]] static QString withoutPlaces(QString text);
    // From now on files that come, go or change are noticed without a word.
    void watchFolders();
    // The folder was moved or its drive has another letter: its books are looked for in `to`.
    Q_INVOKABLE void locateRoot(const QString& rootId, const QUrl& to);
    // Stops looking at this folder (SqliteLibraryIndex::removeRoot); a scan that runs is ended first.
    Q_INVOKABLE void removeRoot(const QString& rootId);
    // SqliteLibraryIndex::takeOutBook
    Q_INVOKABLE void removeBook(const QString& documentId);
    // The file of a missing book, chosen by the reader. Refused when another book with work of its own is there.
    Q_INVOKABLE void locateBook(const QString& documentId, const QString& oldPath, const QUrl& file);
    // What the Recent view lists, the latest first: the same files as on the File page.
    void setRecentFiles(const QStringList& paths);
    Q_INVOKABLE void setFavorite(const QString& documentId, bool favorite);
    Q_INVOKABLE void openInReader(const QString& documentId);
    // N5.3 Command Center: books whose title, author or file name match, from
    // the whole library (not the current view), on the worker. The answer comes
    // as booksFound(requestId, [{documentId, title, author, path}]), at most `limit`.
    Q_INVOKABLE void findBooks(const QString& text, int requestId, int limit = 8);
    // Opens a book found by findBooks and records it as recently opened.
    Q_INVOKABLE void openFoundBook(const QString& documentId, const QString& path);
    Q_INVOKABLE void applyProposal(const QString& proposalId);
    Q_INVOKABLE void dismissProposal(const QString& proposalId);

signals:
    // A folder was asked for: `added` is false when it was there already.
    void folderTaken(const QString& rootId, const QString& name, bool added);
    void queryChanged();
    void viewModeChanged();
    void scanningChanged();
    void statusChanged();
    void rootCountChanged();
    void rootsChanged();
    void selectedRootChanged();
    void pendingProposalsChanged();
    void operationError(const QString& key); // of a sentence in Strings.js
    void openDocumentRequested(const QUrl& source);
    // A folder or a book was found elsewhere, with the old and new paths of its opened books, one by one.
    void placeMoved(const QString& from, const QString& to, const QStringList& oldPaths, const QStringList& newPaths);
    void booksFound(int requestId, const QVariantList& books);

private:
    void requestRefresh();
    void checkOpenedFiles();
    void takeFileCheck(std::vector<std::filesystem::path> files, std::set<std::filesystem::path> present);
    void logProblem(const QString& cause) const;
    void runOnWorker(std::function<void()> task);
    void reportWorkerError(const QString& key, const QString& detail);
    [[nodiscard]] bool busy() const { return scanPreparationPending_ || running_; }
    void startScan();
    void scanChanged();
    void folderUnreachable(const QString& folderId);
    void takeOutFolders(bool scanAgain);
    void beginScan(std::vector<atlas::index::LibraryScanRoot> roots);
    void setScanPreparationFailed(const QString& message);
    [[nodiscard]] static QString availabilityName(atlas::document::Availability availability);
    [[nodiscard]] static QString pathToQString(const std::filesystem::path& path);

    QString problemLogPath_;
    atlas::index::SqliteLibraryIndex index_;
    std::shared_ptr<const atlas::index::NativeLibraryEnumerator> enumerator_;
    atlas::index::LibraryScanner scanner_;
    atlas::index::NativeFileIdentityProvider fileIdentityProvider_;
    atlas::index::LibraryScanService scanService_;
    atlas::index::QtPdfDocumentInspector documentInspector_;
    atlas::index::LibraryIngestionService ingestionService_;
    QFutureWatcher<atlas::index::LibraryIngestionSummary> scanWatcher_;
    QThread workerThread_;
    QObject* workerContext_{};
    std::atomic_bool cancelled_{};
    std::vector<std::string> removals_; // folders to take out as soon as no scan runs
    bool scanAgain_{};                  // a folder was added during a scan
    // Shared with the thread that looks for files, which can outlive this.
    struct FileCheck final {
        std::mutex mutex;
        LibraryController* owner{};
        std::atomic_bool running{};
        std::atomic_bool again{};
    };
    std::shared_ptr<FileCheck> fileCheck_{std::make_shared<FileCheck>()};
    std::vector<atlas::index::LibraryRecord> records_;
    std::set<std::string> favoriteIds_;
    QVariantList pendingProposals_;
    QVariantList roots_;
    QString query_;
    QStringList recentFiles_;
    QString selectedRootId_;
    QString selectedRootName_;
    int viewMode_{AllBooks};
    QString statusKey_{QStringLiteral("ready")};
    int lastAddedCount_{};
    int rootCount_{};
    std::atomic_uint64_t refreshRevision_{};
    bool scanPreparationPending_{};
    bool running_{}; // until its end is dealt with, which is later than when the work ends
    bool quiet_{};                   // the scan that runs was not asked for: nothing is said about it
    bool stopped_{};                 // the reader ended the scan
    std::unique_ptr<FolderWatch> folderWatch_;
    std::set<std::string> changed_;  // folders to look at again
    QTimer changedTimer_;
    qint64 lastScanMs_{};
    QElapsedTimer scanTime_;
};

} // namespace atlas::app
