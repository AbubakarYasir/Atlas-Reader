#pragma once

// N6.3: one open book's annotations for the page view and QML. Every command
// changes the editor at once, so the page redraws in the same frame; storing
// follows on the service's thread. One write is on its way at a time and carries
// everything not yet stored, so a failed write is simply part of the next one.

#include "app/annotations/AnnotationService.h"
#include "app/annotations/CommentImport.h"
#include "core/annotations/AnnotationEditor.h"

#include <QColor>
#include <QMap>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace atlas::app {

// Not final: QML registration subclasses it.
class AnnotationDocument : public QObject {
    Q_OBJECT
    Q_PROPERTY(atlas::app::AnnotationService* service READ service WRITE setService NOTIFY serviceChanged)
    // "none", "loading", "ready", "saving", "pdfUnread" or "storageError"
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString statusReason READ statusReason NOTIFY statusChanged)
    Q_PROPERTY(bool editable READ editable NOTIFY statusChanged)
    Q_PROPERTY(bool canEdit READ canEdit NOTIFY statusChanged) // stays true during a save, so buttons do not blink
    Q_PROPERTY(bool storing READ storing NOTIFY storedChanged)
    Q_PROPERTY(bool notStored READ notStored NOTIFY storedChanged) // the last write failed; it is tried again
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int unsavedCount READ unsavedCount NOTIFY changed) // not in the PDF yet
    Q_PROPERTY(int conflictCount READ conflictCount NOTIFY changed)
    Q_PROPERTY(int leftCount READ leftCount NOTIFY changed) // of these, the ones the PDF no longer has
    // Atlas's own whose page may have another number since pages were added or removed.
    Q_PROPERTY(int unplacedCount MEMBER unplaced_ NOTIFY unplacedChanged)
    Q_PROPERTY(int damagedCount MEMBER damaged_ NOTIFY damagedChanged) // stored ones that cannot be read and are not shown
    Q_PROPERTY(QStringList selection READ selection NOTIFY selectionChanged)
    // What the selection has in common: count, kind and page ("" and -1 when mixed), the
    // keys of its look (AnnotationStyle.h) that all of them have, contents, editable, locked,
    // markup, movable (how many are not marks on words), author and subject. Empty without one.
    Q_PROPERTY(QVariantMap selectionInfo READ selectionInfo NOTIFY selectionInfoChanged)
    Q_PROPERTY(bool showAll READ showAll WRITE setShowAll NOTIFY showAllChanged) // for this window only
    Q_PROPERTY(QString author MEMBER author_ NOTIFY authorChanged)

public:
    explicit AnnotationDocument(QObject* parent = nullptr);
    ~AnnotationDocument() override;

    [[nodiscard]] AnnotationService* service() const { return service_; }
    void setService(AnnotationService* service);
    [[nodiscard]] QString path() const { return path_; }
    [[nodiscard]] QString status() const { return status_; }
    [[nodiscard]] QString statusReason() const { return statusReason_; }
    [[nodiscard]] bool editable() const { return !saveReady_ && (status_ == QStringLiteral("ready") || status_ == QStringLiteral("pdfUnread")); }
    // From the moment Save is asked for until the saved comments are here.
    [[nodiscard]] bool isSaving() const { return saveReady_ || status_ == QStringLiteral("saving"); }
    [[nodiscard]] bool canEdit() const { return editable() || isSaving(); }
    [[nodiscard]] bool notStored() const { return notStored_; }
    // Something is still on its way to storage: the book stays open until then.
    [[nodiscard]] bool storing() const { return writing_ || !later_.empty() || (service_ && !documentId_.empty() && editor_.hasUnstored()); }
    [[nodiscard]] bool canUndo() const { return editable() && editor_.canUndo(); }
    [[nodiscard]] bool canRedo() const { return editable() && editor_.canRedo(); }
    [[nodiscard]] int count() const;
    [[nodiscard]] int unsavedCount() const;
    [[nodiscard]] int conflictCount() const;
    [[nodiscard]] int leftCount() const;
    [[nodiscard]] QStringList selection() const;
    [[nodiscard]] QVariantMap selectionInfo() const;
    [[nodiscard]] bool showAll() const { return showAll_; }
    void setShowAll(bool show);

    // `documentId` is the library's ID for the open file.
    Q_INVOKABLE void attach(const QString& path, const QString& documentId);
    Q_INVOKABLE void detach();
    // Everything done since `mark` becomes one step to undo.
    Q_INVOKABLE double stepMark() const { return static_cast<double>(editor_.undoStamp()); }
    Q_INVOKABLE void joinSteps(double mark);
    Q_INVOKABLE bool undo();
    Q_INVOKABLE bool redo();
    bool backToPdf(); // everything as the PDF has it, one step to undo
    Q_INVOKABLE void clearSelection() { select({}); }
    [[nodiscard]] bool selectionMoves() const; // false: only marks that belong to words
    Q_INVOKABLE bool removeSelected();
    Q_INVOKABLE bool duplicateSelected();
    Q_INVOKABLE bool copySelected(); // for all open books; other programs get the words
    Q_INVOKABLE bool cutSelected();
    Q_INVOKABLE bool paste(int page);
    Q_INVOKABLE bool pasteInPlace(int page); // exactly where it was, on this page
    bool pasteAt(int page, annotations::Point centre);
    // Comments out of a file: read in the background, then added as one step.
    // `imported` tells how it went; those already in the book are not added again,
    // but get the status or tick they have in the file when it is the later one (`reviewed`).
    Q_INVOKABLE void importFrom(const QList<QUrl>& files);
    Q_INVOKABLE void choose(const QStringList& ids);      // these and no others, on any page
    Q_INVOKABLE void toggleChosen(const QString& id);
    Q_INVOKABLE bool selectPage(int page); // every comment on it; false when there is none
    // how: left, center, right, top, middle, bottom.
    Q_INVOKABLE bool alignSelected(const QString& how, bool onPage = false);
    Q_INVOKABLE bool distributeSelected(bool down);
    Q_INVOKABLE bool combineSelected(); // pencil drawings of one page become one
    Q_INVOKABLE bool groupSelected();
    Q_INVOKABLE bool ungroupSelected();
    Q_INVOKABLE bool matchSelected(const QString& what); // width, height, both: like the one chosen last
    Q_INVOKABLE bool markSelectedAs(const QString& kind); // highlight, underline, strikeout, squiggly
    Q_INVOKABLE bool lockSelected(bool locked);
    // Of the selection, or of the one with this ID, which can be a reply.
    Q_INVOKABLE bool setReviewStatus(const QString& status, const QString& id = {}); // a name of core reviewStatuses, or ""
    Q_INVOKABLE bool setCheckmark(bool checked, const QString& id = {});
    // Everything reviewers said of it, as the PDF keeps it and with what is not saved yet: answered by reviewHistoryReady.
    Q_INVOKABLE void askReviewHistory(const QString& id);
    Q_INVOKABLE static bool canPaste();      // comments; false when something else was copied since
    Q_INVOKABLE static QString pasteText();  // words another program or a page put on the clipboard
    // Any keys of a look but those of typed words (ReaderViewport::styleText); what is missing stays.
    Q_INVOKABLE bool styleSelected(const QVariantMap& changes);
    // id, kind, page, author, created, modified, contents, color, state, editable, replyTo, and talk:
    // the comment it all began with.
    Q_INVOKABLE QVariantMap info(const QString& id) const;
    Q_INVOKABLE QVariantList repliesTo(const QString& id) const; // info() of each and its `depth`, every answer under what it answers
    Q_INVOKABLE QStringList idsWithText() const; // shown ones that have a note, replies left out
    Q_INVOKABLE QString firstEditable() const; // in page order, or ""
    Q_INVOKABLE bool setContents(const QString& id, const QString& text);
    Q_INVOKABLE bool setDetails(const QVariantMap& changes, const QString& id = {}); // {author, subject} of the selection, or of one
    Q_INVOKABLE QString reply(const QString& id, const QString& text); // the reply's ID, or ""
    // A reply that is not sent yet. It goes with the next save, and when the book closes.
    Q_INVOKABLE QString draftFor(const QString& id) const { return drafts_.value(id); }
    Q_INVOKABLE void setDraft(const QString& id, const QString& text);
    Q_INVOKABLE bool remove(const QString& id);
    Q_INVOKABLE void resolve(const QString& id, bool keepAtlas);
    Q_INVOKABLE void resolveLeft(bool keep); // every one the PDF no longer has
    // What a save would write now: {added, changed, removed}.
    Q_INVOKABLE QVariantMap saveCounts() const;

    // A save asks for the comments, gets them once everything drawn is stored, and
    // says when it is done. Until then nothing can be changed. It gets nothing when
    // there is nothing of Atlas's to save and the PDF's comments are not known.
    // Unless what it gets carries a refusal, it holds the comments until endSave().
    using SaveReady = std::function<void(std::optional<annotations::SaveSnapshot>)>;
    void beginSave(SaveReady ready);
    void endSave(bool pdfChanged);

    // For the page view (UI thread).
    [[nodiscard]] const annotations::AnnotationEditor& editor() const { return editor_; }
    [[nodiscard]] const std::vector<std::string>& selected() const { return selection_; }
    void select(std::vector<std::string> ids);
    // A new annotation of Atlas's own; the ID, author and time are filled in.
    // Returns its ID, or "" when it was refused.
    std::string add(annotations::Annotation annotation);
    // Words written for a comment that is gone by now become a note in its place.
    void addWords(const annotations::Annotation& where, std::string words);
    // Several new ones as one step. Returns their IDs, none when they were refused.
    std::vector<std::string> addAll(std::vector<annotations::Annotation> annotations);
    bool setText(std::vector<annotations::TextEdit> edits);
    bool setQuads(const std::string& id, std::vector<annotations::Quad> quads, const std::optional<annotations::Rect>& caret = {});
    // One more stroke for a drawing made a moment ago; false when it cannot take it.
    bool addStroke(const std::string& id, annotations::Stroke stroke);
    // Moves and resizes the selection while it is dragged. Each call starts from
    // where the drag began; endDrag() keeps the result as one undo step or not.
    void dragBy(double dx, double dy);
    void dragTo(const annotations::Rect& from, const annotations::Rect& to);
    void dragTurn(double degrees, annotations::PageSize page); // clockwise
    void dragPoint(std::size_t index, annotations::Point to); // of the only one selected
    void endDrag(bool keep);
    // Words finished during a save are not lost: they are added when it is done.
    // False when there is no save to wait for.
    bool afterSave(std::function<void()> edit);
    // What is being drawn becomes a comment now (before counting what to save).
    Q_INVOKABLE void finishDrawing();
    Q_INVOKABLE void retryStore();
    [[nodiscard]] bool isDragging() const { return dragging_; }
    bool beginErase(int page, double radius, annotations::PageSize size, bool partial);
    void extendErase(std::span<const annotations::Point> path);
    void endErase(bool keep);

signals:
    void serviceChanged();
    void statusChanged();
    void storedChanged();
    void historyChanged();
    void changed();
    void pagesChanged(const QSet<int>& pages); // to redraw
    void selectionChanged();
    void selectionInfoChanged();
    void showAllChanged();
    void shownForNew(); // comments were hidden when one was added
    void stepped(int page); // undo or redo changed something on this page
    void authorChanged();
    void unplacedChanged();
    void damagedChanged();
    // error: "", or as in ImportedComments, or why nothing can be added.
    // `error` when none could be read; `unread` names the files that could not.
    void imported(const QString& error, int added, int already, int leftOut, int simplified, int reviewed, const QStringList& unread);
    void refused(const QString& reason);
    void aboutToSave(); // finish what is being drawn or typed
    // The PDF was changed by another program since Atlas last read it.
    // {tick, state, by, at} of each, the oldest first.
    void reviewHistoryReady(const QString& id, const QVariantList& marks);
    void draftChanged(const QString& id);
    void pdfFollowed(int added, int updated, int removed, int conflicts, int left);

private:
    void opened(AnnotationOpenResult result);
    void addImported(std::vector<ImportedFile> files);
    void setStatus(const QString& status, const QString& reason = {});
    bool step(const annotations::EditResult& result);
    bool finish(const annotations::EditResult& result); // announces, then stores
    [[nodiscard]] QSet<int> pagesOf(const std::vector<std::string>& ids) const;
    void store();
    void flush();
    void continueSave();
    [[nodiscard]] bool isHere(const std::string& id) const; // neither gone nor deleted
    bool allowed(); // says so when a save is why not
    void resolveAll(std::vector<std::string> ids, bool keepAtlas);
    bool pasteList(int page, const std::function<annotations::Point(const annotations::Rect&)>& move);
    [[nodiscard]] bool moves(const std::string& id) const;
    void drag(const std::function<annotations::EditResult()>& edit);

    QPointer<AnnotationService> service_;
    annotations::AnnotationEditor editor_{""};
    QString path_;
    std::string documentId_;
    QString status_{QStringLiteral("none")};
    QString statusReason_;
    QString author_;
    std::vector<std::string> selection_;
    std::unordered_map<std::string, int> pageOf_; // where each one is, or was before it was deleted
    quint64 generation_{}; // answers for an earlier book are dropped
    bool writing_{false};
    bool dragRefused_{false}; // said once for each drag
    bool dragging_{false}; // the last undo step is the drag so far
    std::vector<std::string> dragged_;
    bool notStored_{false};
    bool showAll_{true};
    void showNew();
    int unplaced_{0};
    int damaged_{0};
    QTimer retry_;
    std::vector<std::function<void()>> later_; // see afterSave
    void doLater();
    QMap<QString, QString> drafts_; // by the comment they answer
    void sendDrafts();
    [[nodiscard]] annotations::Annotation answerTo(const annotations::Annotation& parent, const QString& text) const;
    [[nodiscard]] std::vector<std::string> chosenOr(const QString& id) const { return id.isEmpty() ? selection_ : std::vector{id.toStdString()}; }
    SaveReady saveReady_; // waits for the last changes to be stored
    bool afterSave_{false}; // the PDF changed because Atlas saved it
    bool reopen_{false};    // the saved comments could not be read back yet
    QString heldStatus_{QStringLiteral("ready")}; // what "saving" goes back to
    QString heldReason_;
    std::optional<std::int64_t> storedRevision_; // when something else wrote to the same book
    void reopenSaved();
    void setNotStored(bool failed);
};

} // namespace atlas::app
