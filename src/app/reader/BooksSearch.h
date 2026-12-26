#pragma once

// Search in several books: every open one, the library's folders or any folder. The
// books are read one after another on a thread of their own; results come in book by
// book, each under its name. Protected books that are not open are passed over and named.

#include "core/reader/TextSearch.h"

#include <QAbstractListModel>
#include <QStringList>
#include <QThread>
#include <QUrl>
#include <QVariantList>

#include <atomic>
#include <filesystem>
#include <memory>
#include <vector>

namespace atlas::app {

class ReaderController;
class StoredNotes;

class BooksSearchWorker final : public QObject {
    Q_OBJECT

public:
    struct Book final {
        QString path;
        QString password; // of a book that is open; never kept or logged
    };
    BooksSearchWorker(std::shared_ptr<std::atomic<quint64>> latest, const std::filesystem::path& profile);
    ~BooksSearchWorker() override;

public slots:
    // The books, and the PDFs in the folders and the folders inside them.
    void run(quint64 id, std::vector<atlas::app::BooksSearchWorker::Book> books, const QStringList& folders, const QString& query, int flags);

signals:
    void started(quint64 id, int books);
    // `skipped` says why it was not searched: "online", "protected" or "unreadable". `changed`: when the file was.
    void bookDone(quint64 id, const QString& path, const QVariantList& hits, const QString& skipped, qint64 changed);
    void finished(quint64 id, bool full); // full: there were more results than are kept

private:
    [[nodiscard]] bool superseded(quint64 id) const { return latest_->load() != id; }
    void collect(quint64 id, const QString& folder, std::vector<Book>& books) const;
    [[nodiscard]] QString searchBook(quint64 id, const Book& book, const QString& query, int flags, int most, QVariantList& hits) const;

    std::shared_ptr<std::atomic<quint64>> latest_;
    std::unique_ptr<StoredNotes> notes_;
};

// The results as one list: a line for each book, and under it what was found.
class BooksSearch final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(QString query READ query NOTIFY changed)
    Q_PROPERTY(int flags READ flags NOTIFY changed)
    Q_PROPERTY(int found READ found NOTIFY changed)       // results
    Q_PROPERTY(int booksFound READ booksFound NOTIFY changed) // books with results
    Q_PROPERTY(int booksDone READ booksDone NOTIFY changed)
    Q_PROPERTY(int booksTotal READ booksTotal NOTIFY changed) // 0 while the folders are read
    Q_PROPERTY(QVariantList skipped READ skipped NOTIFY changed) // books not searched: {title, path, reason}
    Q_PROPERTY(int order READ order WRITE setOrder NOTIFY changed)
    Q_PROPERTY(bool full READ full NOTIFY changed)

public:
    static constexpr int kMostResults = 20000;

    // As their folders have them, by name, the newest file first, the most results first.
    enum Order { AsFound, ByName, NewestFirst, MostFirst };
    Q_ENUM(Order)

    // The profile has the bookmarks and comments of the books.
    explicit BooksSearch(ReaderController* books, const std::filesystem::path& profile = {}, QObject* parent = nullptr);
    ~BooksSearch() override;

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    // One role, modelData: {kind: "book", path, title, count, folded} or
    // {kind: "hit", path, page, label, nth, before, match, after, joinsBefore, joinsAfter}; for a
    // bookmark or a comment also what NoteSearch gives.
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE void searchOpenBooks(const QString& query, int flags);
    Q_INVOKABLE void searchFolders(const QString& query, int flags, const QStringList& folders);
    Q_INVOKABLE void stop();
    // Words of a book for the clipboard, if it allows copying; else copyRefused().
    Q_INVOKABLE void copy(const QString& path, const QString& text);
    Q_INVOKABLE void fold(int row, bool folded);
    // The line of the next book (step 1) or the one before (-1); -1 when there is none.
    Q_INVOKABLE int bookFrom(int row, int step) const;

    // Writes results to a .csv or .md file: these (`{title, path, hits}`), or without a path the
    // ones of the last search of several books. `names` has the words of the headings.
    // resultsSaved tells how it went, and in how many books copying is not allowed: their
    // results are written without the text.
    Q_INVOKABLE void save(const QUrl& file, const QVariantMap& one, const QVariantMap& names);

    [[nodiscard]] bool running() const { return running_; }
    [[nodiscard]] QString query() const { return query_; }
    [[nodiscard]] int flags() const { return flags_; }
    [[nodiscard]] int found() const { return found_; }
    [[nodiscard]] int booksFound() const { return static_cast<int>(books_.size()); }
    [[nodiscard]] int booksDone() const { return done_; }
    [[nodiscard]] int booksTotal() const { return total_; }
    [[nodiscard]] QVariantList skipped() const { return skipped_; }
    [[nodiscard]] int order() const { return order_; }
    void setOrder(int order);
    [[nodiscard]] bool full() const { return full_; }

signals:
    void changed();
    void copyRefused();
    void resultsSaved(const QString& error, const QString& target, int withoutText);

private:
    struct Found final {
        QString path;
        QVariantList hits;
        qint64 changed{};
        int place{}; // as found
        bool folded{};
        [[nodiscard]] int rows() const { return folded ? 1 : 1 + static_cast<int>(hits.size()); }
    };
    void start(std::vector<BooksSearchWorker::Book> books, const QStringList& folders, const QString& query, int flags);
    // Which book a row belongs to, and the row its line is on.
    [[nodiscard]] std::pair<std::size_t, int> bookAt(int row) const;

    [[nodiscard]] bool before(const Found& a, const Found& b) const;

    ReaderController* controller_;
    BooksSearchWorker* worker_{};
    QThread thread_;
    std::shared_ptr<std::atomic<quint64>> latest_{std::make_shared<std::atomic<quint64>>(0)};
    std::vector<Found> books_;
    QString query_;
    int flags_{};
    int found_{};
    int done_{};
    int total_{};
    QVariantList skipped_;
    int order_{AsFound};
    bool running_{};
    bool full_{};
};

} // namespace atlas::app
