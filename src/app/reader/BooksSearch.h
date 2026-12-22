#pragma once

// Search in several books: every open one, the library's folders or any folder. The
// books are read one after another on a thread of their own; results come in book by
// book, each under its name. Protected books that are not open are passed over.

#include "core/reader/TextSearch.h"

#include <QAbstractListModel>
#include <QStringList>
#include <QThread>
#include <QUrl>
#include <QVariantList>

#include <atomic>
#include <memory>
#include <vector>

namespace atlas::app {

class ReaderController;

class BooksSearchWorker final : public QObject {
    Q_OBJECT

public:
    struct Book final {
        QString path;
        QString password; // of a book that is open; never kept or logged
    };
    explicit BooksSearchWorker(std::shared_ptr<std::atomic<quint64>> latest) : latest_{std::move(latest)} {}

public slots:
    // The books, and the PDFs in the folders and the folders inside them.
    void run(quint64 id, std::vector<atlas::app::BooksSearchWorker::Book> books, const QStringList& folders, const QString& query,
             const atlas::reader::SearchOptions& options);

signals:
    void started(quint64 id, int books);
    void bookDone(quint64 id, const QString& path, const QVariantList& hits, bool searched);
    void finished(quint64 id, bool full); // full: there were more results than are kept

private:
    [[nodiscard]] bool superseded(quint64 id) const { return latest_->load() != id; }
    void collect(quint64 id, const QString& folder, std::vector<Book>& books) const;
    [[nodiscard]] bool searchBook(quint64 id, const Book& book, const std::u16string& query, const atlas::reader::SearchOptions& options, int most, QVariantList& hits) const;

    std::shared_ptr<std::atomic<quint64>> latest_;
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
    Q_PROPERTY(int booksSkipped READ booksSkipped NOTIFY changed)
    Q_PROPERTY(bool full READ full NOTIFY changed)

public:
    static constexpr int kMostResults = 20000;

    explicit BooksSearch(ReaderController* books, QObject* parent = nullptr);
    ~BooksSearch() override;

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    // One role, modelData: {kind: "book", path, title, count, folded} or
    // {kind: "hit", path, page, nth, before, match, after, joinsBefore, joinsAfter}.
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE void searchOpenBooks(const QString& query, int flags);
    Q_INVOKABLE void searchFolders(const QString& query, int flags, const QStringList& folders);
    Q_INVOKABLE void stop();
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
    [[nodiscard]] int booksSkipped() const { return skipped_; }
    [[nodiscard]] bool full() const { return full_; }

signals:
    void changed();
    void resultsSaved(const QString& error, const QString& target, int withoutText);

private:
    struct Found final {
        QString path;
        QVariantList hits;
        bool folded{};
        [[nodiscard]] int rows() const { return folded ? 1 : 1 + static_cast<int>(hits.size()); }
    };
    void start(std::vector<BooksSearchWorker::Book> books, const QStringList& folders, const QString& query, int flags);
    // Which book a row belongs to, and the row its line is on.
    [[nodiscard]] std::pair<std::size_t, int> bookAt(int row) const;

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
    int skipped_{};
    bool running_{};
    bool full_{};
};

} // namespace atlas::app
