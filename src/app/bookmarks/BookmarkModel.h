#pragma once

// N5.3: one open book's bookmarks for the Bookmarks panel. Rows are the
// visible tree (expanded nodes, depth first) or, while filtering, the search
// hits. Commands run on the in-memory editor at once (< 2 ms on 10,000
// bookmarks) and are written by BookmarkService on its worker; a failed write
// reloads what is stored. Books the library does not know (or knows twice) show
// the PDF's own outline read-only: research is never attached to a guess.
// Qt Core only; presentation stays in QML.

#include "app/annotations/AnnotationDocument.h"
#include "app/bookmarks/BookmarkExchange.h"
#include "app/bookmarks/BookmarkService.h"
#include "core/bookmarks/BookmarkEditor.h"
#include "core/bookmarks/BookmarkSearch.h"

#include <QAbstractListModel>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QVariantList>
#include <QUrl>
#include <QVariantMap>

#include <QTimer>

#include <memory>
#include <atomic>
#include <unordered_map>
#include <unordered_set>
#include <optional>
#include <string>
#include <vector>

namespace atlas::app {

// Not final: QML registration subclasses it.
class BookmarkModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(atlas::app::BookmarkService* service READ service WRITE setService NOTIFY serviceChanged)
    // "none", "loading", "editable", "readOnly"
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    // Why it is read-only: "notInLibrary", "ambiguous", "outlineUnsupported", "partMissing",
    // "storageError", or "".
    Q_PROPERTY(QString statusReason READ statusReason NOTIFY statusChanged)
    // The PDF's outline differs from the one Atlas last read (reconciled in N5.4).
    Q_PROPERTY(bool outlineChangedOutside READ outlineChangedOutside NOTIFY statusChanged)
    // N5.4: what reconciling with a PDF changed outside Atlas did:
    // {done, added, updated, removed, conflicts, held}. Empty when nothing happened.
    Q_PROPERTY(QVariantMap reconcileInfo READ reconcileInfo NOTIFY statusChanged)
    Q_PROPERTY(int conflictCount READ conflictCount NOTIFY countsChanged)
    Q_PROPERTY(bool editable READ editable NOTIFY statusChanged)
    Q_PROPERTY(QString documentId READ documentId NOTIFY statusChanged) // the library's ID for this book, or ""
    Q_PROPERTY(bool busy READ busy NOTIFY historyChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    // N5.4: Save into the PDF (ADR-0009).
    Q_PROPERTY(bool saving READ saving NOTIFY statusChanged)
    Q_PROPERTY(bool storing READ storing NOTIFY storedChanged)
    Q_PROPERTY(bool notStored READ notStored NOTIFY storedChanged) // the last write failed; it is tried again
    Q_PROPERTY(bool exchanging READ exchanging NOTIFY statusChanged)
    Q_PROPERTY(int unsavedCount READ unsavedCount NOTIFY countsChanged)
    Q_PROPERTY(QString undoKind READ undoKind NOTIFY historyChanged)
    Q_PROPERTY(QString redoKind READ redoKind NOTIFY historyChanged)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY countsChanged)
    Q_PROPERTY(int hiddenCount READ hiddenCount NOTIFY countsChanged)
    Q_PROPERTY(int chosenCount READ chosenCount NOTIFY chosenChanged)
    Q_PROPERTY(bool hasCut READ hasCut NOTIFY chosenChanged)
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged)
    // Which PDF bookmarks are deleted (hidden) in Atlas; empty when none. The
    // reader's answer about removing them holds for exactly this set.
    Q_PROPERTY(QString hiddenKey READ hiddenKey NOTIFY countsChanged)
    Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY showHiddenChanged)
    // Something is expanded: the panel's one Expand/Collapse button collapses.
    Q_PROPERTY(bool anyExpanded READ anyExpanded NOTIFY countsChanged)
    // Zero-based page the reader shows; currentId is the bookmark whose destination
    // is the last one at or before the reading position (see setPosition).
    Q_PROPERTY(int currentPage READ currentPage WRITE setCurrentPage NOTIFY currentPageChanged)
    Q_PROPERTY(QString currentId READ currentId NOTIFY currentIdChanged)

public:
    enum Role {
        NodeIdRole = Qt::UserRole + 1,
        TitleRole,
        DepthRole,
        HasChildrenRole,
        ExpandedRole,
        StorageRole, // "embedded", "local_only", "pending_embed", "local_override", "locally_hidden", "conflict"
        PageRole,    // zero-based, -1 for a grouping-only bookmark
        FxRole,
        FyRole,
        BreadcrumbRole, // parent titles, while filtering
        MatchRole,      // "title", "notes", "tag", while filtering
        FoundRole,      // where the words are in the title, while filtering: as snippetMap, with the whole title
        NotesRole,
        TagsRole,
        FromPdfRole, // the bookmark comes from the PDF's outline
        ColorRole,   // "#rrggbb", or "" for no colour of its own
        BoldRole,
        ItalicRole,
        ChosenRole,  // one of those the next command works on
        CutRole,     // waits to be pasted somewhere else
    };
    Q_ENUM(Role)

    explicit BookmarkModel(QObject* parent = nullptr);
    ~BookmarkModel() override;

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] BookmarkService* service() const { return service_; }
    void setService(BookmarkService* service);
    [[nodiscard]] QString status() const { return status_; }
    [[nodiscard]] QString statusReason() const { return statusReason_; }
    [[nodiscard]] bool outlineChangedOutside() const { return outlineChangedOutside_; }
    [[nodiscard]] QVariantMap reconcileInfo() const { return reconcileInfo_; }
    [[nodiscard]] int conflictCount() const;
    // Not while a save into the PDF runs: its result must match what was saved.
    [[nodiscard]] bool editable() const { return status_ == QStringLiteral("editable") && !saving() && !exchanging_ && !recovering_; }
    [[nodiscard]] bool exchanging() const { return exchanging_; }
    [[nodiscard]] bool busy() const;
    [[nodiscard]] bool saving() const { return saving_ || queuedSave_.has_value(); }
    [[nodiscard]] bool notStored() const { return notStored_; }
    // Something is still on its way to storage: the book stays open until then.
    [[nodiscard]] bool storing() const { return !writes_.empty() || recovering_; }
    Q_INVOKABLE void retryStore() { writeNext(); }
    // What a bookmark does: {} for nothing, else as checkedAction() in PdfLinks.h says.
    Q_INVOKABLE QVariantMap actionOf(int row) const;
    [[nodiscard]] int unsavedCount() const;
    [[nodiscard]] QString documentId() const { return QString::fromStdString(libraryId_); }
    [[nodiscard]] bool canUndo() const;
    [[nodiscard]] bool canRedo() const;
    [[nodiscard]] std::uint64_t undoStamp() const { return canUndo() ? editor_->undoStamp() : 0; } // core/EditStamp.h
    [[nodiscard]] std::uint64_t redoStamp() const { return canRedo() ? editor_->redoStamp() : 0; }
    [[nodiscard]] QString undoKind() const;
    [[nodiscard]] QString redoKind() const;
    [[nodiscard]] int totalCount() const;
    [[nodiscard]] int hiddenCount() const { return hiddenCount_; }
    [[nodiscard]] QString hiddenKey() const;
    [[nodiscard]] QString filter() const { return filter_; }
    void setFilter(const QString& filter);
    [[nodiscard]] bool showHidden() const { return showHidden_; }
    [[nodiscard]] bool anyExpanded() const { return !expanded_.isEmpty(); }
    void setShowHidden(bool show);
    [[nodiscard]] int currentPage() const { return currentPage_; }
    void setCurrentPage(int page);
    [[nodiscard]] QString currentId() const { return currentId_; }

    // The book shown in this tab: its file and the outline the reader read.
    Q_INVOKABLE void attach(const QString& path, const QVariantList& outline, int pageCount = 0);
    // After "most of the PDF's bookmarks are gone": follow the PDF anyway.
    Q_INVOKABLE void followPdf();
    // The reader's answer when another book seems to be in this file: "same" keeps the
    // bookmarks and comments with this file, "another" starts a new record for it.
    Q_INVOKABLE void answerDifferentBook(const QString& answer);
    // After an interrupted save Atlas could not settle (status readOnly,
    // reason recoveryRequired): "keep" the PDF as it is now, or "restore" the
    // original from the recovery backup. Answer in recoveryResolved().
    Q_INVOKABLE void resolveRecovery(const QString& choice);
    // Opens the folder with this book's recovery backups.
    Q_INVOKABLE bool showBackups() const;
    // Conflict on this row: keep Atlas's version, or take the PDF's.
    Q_INVOKABLE int resolveConflict(int row, bool keepMine);
    Q_INVOKABLE void dismissReconcileInfo();
    Q_INVOKABLE void detach();

    Q_INVOKABLE void toggle(int row);
    Q_INVOKABLE void setExpanded(int row, bool expanded);
    Q_INVOKABLE void expandAll();
    Q_INVOKABLE void collapseAll();
    Q_INVOKABLE void expandTo(int level); // 1: the top level alone
    Q_INVOKABLE bool pageHasBookmark(int page) const; // zero-based
    Q_INVOKABLE int rowOf(const QString& id) const;
    // Every role of one row by name ({nodeId, title, page, …}); empty if out of range.
    Q_INVOKABLE QVariantMap get(int row) const;
    // Expands the ancestors so the bookmark has a row; returns it (or -1).
    Q_INVOKABLE int reveal(const QString& id);
    // The last bookmark in reading order (QA timing of a deep jump).
    Q_INVOKABLE QString lastNodeIdForQa() const;
    // The reading position: page (zero-based) and fraction down that page.
    Q_INVOKABLE void setPosition(int page, qreal fy);
    // N5.3 Command Center: matching bookmarks of this book, reading order,
    // {page, title} of the chapters, for headings in exports: the bookmarks at the top, or under
    // a single one at the top that only names the book.
    Q_INVOKABLE QVariantList chapters() const;
    // [{nodeId, title, breadcrumb, page, fx, fy}], at most `limit`, hidden excluded.
    // Those with `text` in the title, the notes or a tag, in the book's order: for the Search panel's
    // list (findInText), with source "bookmark" and what findBookmarks says of its place.
    Q_INVOKABLE QVariantList searchBookmarks(const QString& text, int flags) const;
    Q_INVOKABLE QVariantList findBookmarks(const QString& text, int limit = 8);

    // Commands return the affected row (or -1 when refused; see refused()).
    // location: {page, fx, fy} from ReaderViewport::viewLocation(), with {fit: "page" | "width" | "height" | "visible"} or
    // {setZoom} to set the zoom too; {uri: "…"} for a web or mail address; {nothing: true} for a heading.
    // A new bookmark goes after `row` (as its sibling), inside it as the last
    // child when `asChild`, or at the end of the top level when row < 0.
    // look: as for setLook.
    Q_INVOKABLE int addBookmark(int row, bool asChild, const QString& title, const QVariantMap& location, const QVariantMap& look = {});
    // Auto Create Bookmarks: [{title, page, fx, fy, level, look}] in reading order,
    // placed "after", "before" or "replace"; one undo step. Returns the row of
    // the first new bookmark, or -1 (refused(reason) explains).
    Q_INVOKABLE int addMany(const QVariantList& headings, const QString& placement);
    // For each heading, whether a visible bookmark already has the same title
    // (ignoring case and outer spaces) on the same page, so Auto Create can
    // leave it unchecked instead of adding a duplicate when run again.
    Q_INVOKABLE QVariantList alreadyBookmarked(const QVariantList& headings) const;
    Q_INVOKABLE int rename(int row, const QString& title);
    Q_INVOKABLE bool isAddress(const QString& typed) const; // one that Atlas opens
    Q_INVOKABLE int setDestination(int row, const QVariantMap& location);
    // Choosing: "only" this row, "toggle" it, or the "range" from the last one chosen.
    // Delete, look, cut and paste work on all chosen rows when `row` is one of them.
    Q_INVOKABLE void choose(int row, const QString& how);
    Q_INVOKABLE void chooseAll();
    // look: {color, bold, italic}, only what is to change.
    Q_INVOKABLE int setLook(int row, const QVariantMap& look);
    // {color, bold, italic, oneColor}: what all of them share.
    Q_INVOKABLE QVariantMap lookOf(int row) const;
    // Cut bookmarks stay where they are until they are pasted.
    Q_INVOKABLE void cut(int row);
    Q_INVOKABLE void cancelCut();
    Q_INVOKABLE int paste(int row, bool under);
    [[nodiscard]] int chosenCount() const { return static_cast<int>(chosen_.size()); }
    [[nodiscard]] bool hasCut() const { return !cut_.empty(); }
    Q_INVOKABLE int setNotes(int row, const QString& notes, const QStringList& tags);
    Q_INVOKABLE int remove(int row);
    Q_INVOKABLE int removeKeepingChildren(int row); // one bookmark; those inside it take its place
    Q_INVOKABLE void sortByPage();
    bool backToPdf(); // everything as the PDF has it, one step to undo
    // What the move commands can do with this row now: {up, down, indent, outdent}.
    Q_INVOKABLE QVariantMap moveOptions(int row) const;
    Q_INVOKABLE int moveUp(int row);
    Q_INVOKABLE int moveDown(int row);
    Q_INVOKABLE int indent(int row);  // into the previous sibling, as its last child
    Q_INVOKABLE int outdent(int row); // after its parent
    Q_INVOKABLE int setHidden(int row, bool hidden);
    // What Save would do now: {added, changed, kept, removed, refusal}.
    Q_INVOKABLE QVariantMap savePreview(bool removeHidden) const;
    // Saves into the PDF on the bookmark worker, with the book's comments when
    // given; saveFinished reports.
    Q_INVOKABLE void save(bool removeHidden, atlas::app::AnnotationDocument* comments = nullptr);
    // N5.5 export: format "json" (lossless .atlas-bookmarks.json), "foxit" (its XML),
    // "markdown" or "csv"; scope "all", "subtree" (the row, or the chosen ones when it is
    // one of them, and what is below) or "local" (Atlas's own work).
    // hints: {title, pageCount, pageLabels}. Returns "" or an error name.
    QString exportTo(const QUrl& target, const QString& format, const QString& scope, int row,
                                 const QVariantMap& hints);
    // N5.5 import, step 1: read and check a file; nothing changes yet.
    // {ok, error, count, topTitles, title, fileName, exportedUtc, sameBook}
    QVariantMap readImport(const QUrl& file);
    Q_INVOKABLE void readImportAsync(const QUrl& file);
    Q_INVOKABLE void exportAsync(const QUrl& target, const QString& format, const QString& scope, int row,
                                const QVariantMap& hints);
    Q_INVOKABLE void cancelExchange();
    Q_INVOKABLE void applyImportAsync(const QString& mode, int row);
    // Step 2: mode "end", "under" (the row), "merge" (skip what is already
    // here) or "replace"; one undo step. Returns the first new row or -1.
    int applyImport(const QString& mode, int row);
    // Save a Copy: writes bookmarks and comments into a new PDF at `target`; with
    // `flatten` the comments become part of its pages. copySaved reports.
    Q_INVOKABLE void saveCopy(const QUrl& target, bool removeHidden, atlas::app::AnnotationDocument* comments = nullptr,
                              bool flatten = false);
    // Everything done since `mark` becomes one step to undo.
    Q_INVOKABLE double stepMark() const;
    Q_INVOKABLE void joinSteps(double mark);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();

signals:
    void serviceChanged();
    void statusChanged();
    void historyChanged();
    void countsChanged();
    void chosenChanged();
    void filterChanged();
    void showHiddenChanged();
    void currentPageChanged();
    void currentIdChanged();
    // A command was refused; `reason` is a stable name for an I18n message.
    void refused(const QString& reason);
    // A write failed and the panel now shows what is stored.
    void reloaded(const QString& reason);
    // ok, or a stable reason (SafeSaveOutcome); pdfChanged when the file was replaced.
    void storedChanged();
    void saveFinished(bool ok, const QString& reason, bool pdfChanged, int added, int changed, int removed);
    void copySaved(bool ok, const QString& reason, const QString& path);
    void recoveryResolved(const QString& result);
    void importRead(const QVariantMap& result);
    void exportFinished(const QString& error, const QUrl& target);
    void importApplied(int row);

private:
    struct Row final {
        std::string id;
        int depth{};
    };

    void setStatus(const QString& status, const QString& reason);
    void adoptSnapshot(std::vector<bookmarks::BookmarkNode> nodes, std::optional<bookmarks::BaseSnapshot> base,
                       std::int64_t revision);
    void rebuildRows(bool contentChanged = true);
    void rebuildSearch();
    void updateCurrent();
    void updateCounts();
    [[nodiscard]] const bookmarks::BookmarkNode* nodeAt(int row) const;
    [[nodiscard]] std::vector<std::string> affected(int row) const;
    [[nodiscard]] static bookmarks::LookChange lookFrom(const QVariantMap& look);
    [[nodiscard]] static bookmarks::TitleLook titleLook(const QVariantMap& look);
    void tellChosen();
    [[nodiscard]] bool isVisibleNode(const bookmarks::BookmarkNode& node) const;
    int run(bookmarks::EditResult result, const std::string& focusId);
    void persist(const bookmarks::EditResult& result);
    struct QueuedSave final {
        bool removeHidden{};
        QPointer<AnnotationDocument> comments;
        std::optional<annotations::SaveSnapshot> work;
        bool ready{}; // the comments have answered
    };
    void startQueuedSave();
    void startSave(QueuedSave save);
    void dropSave(const QueuedSave& save, const QString& reason);
    void writeNext();
    void flushWrites();
    void recoverFromFailedWrite(const QString& reason);

    QPointer<BookmarkService> service_;
    std::unique_ptr<bookmarks::BookmarkEditor> editor_;
    std::unique_ptr<bookmarks::BookmarkSearchIndex> search_;
    std::vector<bookmarks::BookmarkHit> hits_;
    struct Spot final {
        int page{-1}; // zero-based, -1 for none
        double top{};
    };
    std::unordered_map<std::string, Spot> spotOf_; // where each bookmark goes
    bool searchStale_{true};
    std::vector<Row> rows_;
    QSet<QString> expanded_;
    std::unordered_set<std::string> chosen_;
    std::unordered_set<std::string> cut_;
    std::string anchor_; // where a range begins
    std::string documentId_; // set while its stored bookmarks are open
    std::string libraryId_;  // set for every book the library knows
    QString path_;
    QString status_{QStringLiteral("none")};
    QString statusReason_;
    QString filter_;
    QString currentId_;
    bool outlineChangedOutside_{false};
    QVariantMap reconcileInfo_;
    std::vector<ImportedBookmark> pendingImport_;
    QVariantList lastOutline_;
    bool unfold_{false}; // the tree is not shown yet: open it as the file says
    int pageCount_{};
    void open(BookmarkService::OpenChoice choice);
    bool showHidden_{false};
    // Saves in order. Each change expects the revision the one before it makes
    // (the store adds exactly one per change), so editing never waits for disk.
    struct PendingWrite final {
        std::int64_t expectedRevision{};
        bookmarks::OverlayChangeSet change;
        std::string renamed; // the bookmark this gave a new title
    };
    std::vector<PendingWrite> writes_;
    void repeatEdits(const std::vector<PendingWrite>& lost);
    void setNotStored(bool failed);
    bool notStored_{false};
    QTimer retry_;
    bool saving_{false};
    bool recovering_{false}; // reading back what is stored after a failed write
    quint64 attached_{0};    // counts books, so a copy still answers after a failed write
    std::optional<QueuedSave> queuedSave_; // waits for the writes above and the comments
    bool exchanging_{false};
    quint64 exchangeGeneration_{};
    std::shared_ptr<std::atomic_bool> exchangeCancelled_;
    bool writing_{false};
    int currentPage_{-1};
    double currentFy_{0.0};
    int hiddenCount_{0};
    quint64 generation_{0}; // ignores answers for a book that is no longer attached
};

} // namespace atlas::app
