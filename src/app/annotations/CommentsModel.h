#pragma once

// N6.4: the Comments panel's rows: a header for each page (or type, author, day
// or colour), the comments under it and the replies under those. Sorted, filtered
// and searched here; the panel only draws. The words under a highlight come from
// the page view, a few marks at a time.

#include "app/annotations/AnnotationDocument.h"
#include "core/annotations/ReadingOrder.h"

#include <QAbstractListModel>
#include <QHash>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

#include <optional>
#include <string>
#include <vector>

namespace atlas::app {

// Not final: QML registration subclasses it.
class CommentsModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(atlas::app::AnnotationDocument* document READ document WRITE setDocument NOTIFY documentChanged)
    Q_PROPERTY(int sortBy READ sortBy WRITE setSortBy NOTIFY viewChanged) // a Sort
    Q_PROPERTY(bool reversed READ reversed WRITE setReversed NOTIFY viewChanged) // the groups in the other order
    Q_PROPERTY(bool anyClosed READ anyClosed NOTIFY countsChanged)               // a group is closed
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY viewChanged)
    // Empty: all of them.
    Q_PROPERTY(QStringList kinds READ kinds WRITE setKinds NOTIFY viewChanged)
    Q_PROPERTY(QStringList authors READ authors WRITE setAuthors NOTIFY viewChanged) // of the comment or of an answer to it
    Q_PROPERTY(bool firstAuthorOnly READ firstAuthorOnly WRITE setFirstAuthorOnly NOTIFY viewChanged) // of the comment itself
    Q_PROPERTY(int days READ days WRITE setDays NOTIFY viewChanged) // written or answered today (1) or in the last days; 0: any time
    Q_PROPERTY(QStringList colors READ colors WRITE setColors NOTIFY viewChanged) // "#rrggbb"
    Q_PROPERTY(QStringList statuses READ statuses WRITE setStatuses NOTIFY viewChanged) // "none" for without one
    Q_PROPERTY(QStringList checks READ checks WRITE setChecks NOTIFY viewChanged)       // "yes", "no"
    Q_PROPERTY(QStringList words READ words WRITE setWords NOTIFY viewChanged)          // "yes", "no": with a note or without
    Q_PROPERTY(QStringList allWords READ allWords NOTIFY countsChanged)
    Q_PROPERTY(QStringList allStatuses READ allStatuses NOTIFY countsChanged)
    Q_PROPERTY(QStringList allChecks READ allChecks NOTIFY countsChanged)
    Q_PROPERTY(QStringList allKinds READ allKinds NOTIFY countsChanged) // that the book has
    Q_PROPERTY(QStringList allAuthors READ allAuthors NOTIFY countsChanged)
    Q_PROPERTY(QStringList allColors READ allColors NOTIFY countsChanged)
    Q_PROPERTY(int total READ total NOTIFY countsChanged) // replies are not counted
    Q_PROPERTY(int shown READ shown NOTIFY countsChanged)

public:
    // QML sees only names that start with a capital.
    enum Sort : std::uint8_t { ByPage, ByType, ByAuthor, ByDate, ByColor, ByStatus, ByCheck };
    Q_ENUM(Sort)
    enum RowType : std::uint8_t { HeaderRow, CommentRow, ReplyRow };
    Q_ENUM(RowType)
    enum Role : std::uint16_t {
        RowTypeRole = Qt::UserRole + 1,
        IdRole,
        GroupRole,   // header: page number, type, author, ISO day or colour
        MembersRole, // header: how many comments
        CollapsedRole,
        KindRole,
        AuthorRole,
        ContentsRole,
        MarkedTextRole,
        DateRole,    // ISO 8601 UTC, or ""
        ColorRole,
        PageRole,
        SelectedRole,
        EditableRole,
        ConflictRole,
        SavedRole,   // as the PDF has it
        StatusRole,
        StatusByRole,
        CheckedRole,
        DepthRole,   // of a reply: 0 answers the comment, 1 answers a reply
    };

    explicit CommentsModel(QObject* parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] AnnotationDocument* document() const { return document_; }
    void setDocument(AnnotationDocument* document);
    [[nodiscard]] int sortBy() const { return sort_; }
    void setSortBy(int sort);
    [[nodiscard]] bool reversed() const { return reversed_; }
    void setReversed(bool reversed);
    [[nodiscard]] bool anyClosed() const { return !collapsed_.isEmpty(); }
    [[nodiscard]] bool firstAuthorOnly() const { return firstAuthorOnly_; }
    void setFirstAuthorOnly(bool only);
    [[nodiscard]] int days() const { return days_; }
    void setDays(int days);
    [[nodiscard]] QStringList words() const { return words_; }
    void setWords(const QStringList& words);
    [[nodiscard]] QStringList allWords() const { return allWords_; }
    [[nodiscard]] QString query() const { return query_; }
    void setQuery(const QString& query);
    [[nodiscard]] QStringList kinds() const { return kinds_; }
    void setKinds(const QStringList& kinds);
    [[nodiscard]] QStringList authors() const { return authors_; }
    void setAuthors(const QStringList& authors);
    [[nodiscard]] QStringList allKinds() const { return allKinds_; }
    [[nodiscard]] QStringList allAuthors() const { return allAuthors_; }
    [[nodiscard]] QStringList allColors() const { return allColors_; }
    [[nodiscard]] QStringList colors() const { return colors_; }
    void setColors(const QStringList& colors);
    [[nodiscard]] QStringList statuses() const { return statuses_; }
    void setStatuses(const QStringList& statuses);
    [[nodiscard]] QStringList checks() const { return checks_; }
    void setChecks(const QStringList& checks);
    [[nodiscard]] QStringList allStatuses() const { return allStatuses_; }
    [[nodiscard]] QStringList allChecks() const { return allChecks_; }
    [[nodiscard]] int total() const { return total_; }
    [[nodiscard]] int shown() const { return shown_; }

    Q_INVOKABLE void toggleGroup(int row);
    Q_INVOKABLE void collapseAll(bool collapsed);
    // The comment `by` places after this one in the list, in closed groups too; "" at its end.
    // From none, the first or the last.
    Q_INVOKABLE [[nodiscard]] QString neighbour(const QString& id, int by) const;
    Q_INVOKABLE [[nodiscard]] QStringList shownIds() const;                // comments, no replies
    Q_INVOKABLE [[nodiscard]] QStringList idsBetween(int row, int other) const; // both ends too
    Q_INVOKABLE [[nodiscard]] int rowOf(const QString& id) const; // -1 when it is not listed
    Q_INVOKABLE [[nodiscard]] QString markedText(const QString& id) const;
    Q_INVOKABLE void addMarkedText(const QVariantMap& texts); // the answer to markedTextNeeded
    // Comments and replies with `text` in what was written, down the book: for the Search panel's
    // list (findInText), with source "comment", its id, and the page of the comment.
    Q_INVOKABLE QVariantList searchComments(const QString& text, int flags) const;
    // Writes comments with their replies, once every marked word is read: `scope` "all",
    // "selected" or "shown" (in the list, closed groups too); `format` "json", "markdown",
    // "text" (highlighted words only), "fdf", "xfdf", "csv" or "summary". `info`: title,
    // pageCount, pageLabels, names, pageHeading, withText, chapters; to write less, kinds
    // and pages (first and last by turns, from 1); for a summary, paper and size.
    Q_INVOKABLE void exportTo(const QUrl& target, const QString& format, const QString& scope, const QVariantMap& info);

signals:
    void documentChanged();
    void viewChanged();
    void countsChanged();
    void markedTextNeeded(const QStringList& ids);
    // "" when done; `leftOut` counts the ones this kind of file cannot hold.
    void exportFinished(const QString& error, const QUrl& target, int leftOut);

private:
    struct Row final {
        RowType type{CommentRow};
        std::string id; // of the comment or reply
        QString group;
        int members{};
        int depth{};
        [[nodiscard]] bool sameAs(const Row& other) const { return type == other.type && id == other.id && group == other.group; }
    };
    struct Marked final {
        std::vector<annotations::Quad> quads; // the marks it was read from
        QString text;
    };

    void rebuild();
    void setFilter(QStringList& filter, const QStringList& values);
    void replaceRows(std::vector<Row> rows);
    void askForText();
    void runExport();
    void learnDirections();
    [[nodiscard]] annotations::PageDirection direction() const;
    [[nodiscard]] QString groupOf(const annotations::Annotation& annotation) const;
    [[nodiscard]] bool matches(const annotations::Annotation& annotation, const std::u16string& needle) const;

    QPointer<AnnotationDocument> document_;
    std::vector<Row> rows_;
    int sort_{ByPage};
    bool reversed_{false};
    bool firstAuthorOnly_{false};
    int days_{0};
    QStringList words_;
    QStringList allWords_;
    QString query_;
    QStringList kinds_;
    QStringList authors_;
    QStringList colors_;
    QStringList allColors_;
    QStringList statuses_;
    QStringList checks_;
    QStringList allStatuses_;
    QStringList allChecks_;
    std::vector<std::string> order_; // the comments shown, in closed groups too
    QSet<std::uint32_t> rtlPages_;   // as the marked words on them run
    QSet<std::uint32_t> ltrPages_;
    bool rtlBook_{false};            // for pages without marked words
    QStringList allKinds_;
    QStringList allAuthors_;
    int total_{};
    int shown_{};
    QSet<QString> collapsed_;
    QHash<QString, Marked> marked_;
    QStringList asked_; // the marks the page view is reading now
    struct Export final {
        QUrl target;
        QString format;
        QString scope;
        QVariantMap info;
    };
    std::optional<Export> export_; // waiting for the marked words
    QTimer rebuild_;
};

} // namespace atlas::app
