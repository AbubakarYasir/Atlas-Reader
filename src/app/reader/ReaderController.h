#pragma once

#include "app/document/DocumentCapabilityCheck.h"
#include "core/reader/ReaderSessionModel.h"

#include <QAbstractListModel>
#include <QFutureWatcher>
#include <QHash>
#include <QUrl>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace atlas::app {

class ReaderController final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(bool held READ held NOTIFY released)
    Q_PROPERTY(int activeIndex READ activeIndex WRITE setActiveIndex NOTIFY activeIndexChanged)
    Q_PROPERTY(bool hasSessions READ hasSessions NOTIFY countChanged)
    Q_PROPERTY(bool canReopen READ canReopen NOTIFY closedChanged)
    // How the last start ended: "" as it should, "early", or "atStart", while the books were opening.
    Q_PROPERTY(bool sessionEnding READ sessionEnding NOTIFY sessionEndingChanged) // Windows is closing: no question may hold it up
    Q_PROPERTY(QString lastEnd READ lastEnd CONSTANT)
    Q_PROPERTY(bool restoreEnabled READ restoreEnabled WRITE setRestoreEnabled NOTIFY restoreEnabledChanged)

public:
    enum Role {
        SessionIdRole = Qt::UserRole + 1,
        TitleRole,
        SourceRole,
        StatusRole,
        PageCountRole,
        DetailRole,
        DocumentTitleRole,
        CapabilityRole, // N5.1: what Atlas may change in this PDF, and why not
        UnsavedRole,    // bookmarks or comments that are not in the PDF yet
    };
    Q_ENUM(Role)

    explicit ReaderController(std::filesystem::path profileDirectory, QObject* parent = nullptr);
    ~ReaderController() override;

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;
    [[nodiscard]] int activeIndex() const;
    void setActiveIndex(int index);
    [[nodiscard]] bool hasSessions() const;
    [[nodiscard]] bool restoreEnabled() const;
    [[nodiscard]] QString lastEnd() const { return lastEnd_; }
    void endsWell() const; // Atlas closes
    void sessionEnds();    // Windows closes
    [[nodiscard]] bool sessionEnding() const { return sessionEnding_; }
    void setRestoreEnabled(bool enabled);

    Q_INVOKABLE void openLocalFile(const QUrl& file);
    Q_INVOKABLE void openLocalPath(const QString& path);
    // What following a link of the book at bookPath needs (PdfLinks.h).
    [[nodiscard]] Q_INVOKABLE QVariantMap checkedLink(const QVariantMap& action, const QString& bookPath) const;
    // A bookmark or link into another PDF; its tab asks for the zero-based page.
    Q_INVOKABLE void openLocalPathAt(const QString& path, int page);
    // The same for a file a PDF names, which may be gone: linkedPdfMissing() then, and no tab.
    Q_INVOKABLE void openLinkedPdf(const QString& path, int page);
    // A file from the command line or Explorer: a path, or a file address that names a
    // place as links to PDFs do (#page=12, #search=words). The first makes one from the
    // argument and the options; the page may be a label of the book.
    [[nodiscard]] static QString requestFor(const QString& argument, const QString& page = {}, const QString& words = {});
    void openRequest(const QString& request);
    Q_INVOKABLE bool isOpen(const QUrl& file) const;
    Q_INVOKABLE bool wasRestored(quint64 sessionId) const; // came back at the start, not opened now
    Q_INVOKABLE QVariantMap takeStart(quint64 sessionId); // page (zero-based), label, words, comments (files to import): those that were asked for
    // Which of these files are gone; asked apart from the window, then filesMissing.
    Q_INVOKABLE void lookForFiles(const QStringList& paths);
    Q_INVOKABLE void closeAt(int index);
    Q_INVOKABLE void setUnsaved(quint64 sessionId, bool unsaved);
    // The tabs closed last, the latest first; kept until Atlas is closed.
    [[nodiscard]] bool canReopen() const { return !closed_.isEmpty(); }
    Q_INVOKABLE void reopenClosed();
    Q_INVOKABLE void forgetClosed();
    // Chosen in Open: books, and lists of comments with the book each was made for.
    Q_INVOKABLE void openFiles(const QList<QUrl>& files);
    // What was dropped on the window; the files are looked at apart from it, then droppedSorted.
    Q_INVOKABLE void sortDropped(const QList<QUrl>& files);
    Q_INVOKABLE void retryAt(int index);
    Q_INVOKABLE void submitPassword(int index, const QString& password);
    Q_INVOKABLE void closeActive();
    Q_INVOKABLE void closeAll();
    // A book being saved closes when its save is done, or stays when that failed.
    Q_INVOKABLE void holdOpen(quint64 sessionId);
    Q_INVOKABLE void letClose(quint64 sessionId, bool saved);
    // Atlas is asked to close: closeWaiting says which books hold it open.
    Q_INVOKABLE void announceHeld();
    // The reader changed their mind: held books stay open once they are free.
    Q_INVOKABLE void cancelClose();
    [[nodiscard]] bool held() const { return !held_.empty(); }
    // Foxit tab context menu.
    Q_INVOKABLE void closeOthers(int index);
    Q_INVOKABLE void closeLeft(int index);
    Q_INVOKABLE void closeRight(int index);
    Q_INVOKABLE void copyPathAt(int index) const;
    // Copies plain text the user chose to copy (a link address, a word count).
    Q_INVOKABLE void copyText(const QString& text) const;
    Q_INVOKABLE void showPathInFolder(const QString& path) const;
    // For file dialogs: a name may hold %, # or ?, and a path may be on a server.
    Q_INVOKABLE static QUrl fileUrl(const QString& path) { return QUrl::fromLocalFile(path); }
    Q_INVOKABLE static QVariantList zoomLevels();
    Q_INVOKABLE void askFileSize(const QString& path); // answered with fileSizeKnown(): the place may be slow
    Q_INVOKABLE static QString localPath(const QUrl& file) { return file.toLocalFile(); }
    // Opens a web or mail link the user confirmed; other schemes are refused.
    Q_INVOKABLE bool openExternalLink(const QString& url) const;
    Q_INVOKABLE void showInFolderAt(int index) const;
    Q_INVOKABLE void showLibrary();
    // Ctrl+Tab in the order of last use, the Library among the tabs. The walk ends when Ctrl is let go.
    Q_INVOKABLE void recentTab(int step);
    // N5.1: re-run the capability check (also detects a change made outside Atlas).
    Q_INVOKABLE void recheckCapabilities(int index);
    // Looks whether another program changed the file; only then is it checked again.
    Q_INVOKABLE void lookAgain(int index);
    // N5.4: Atlas itself saved this file; its new revision is the baseline
    // (not a change made outside Atlas). Re-runs the capability check.
    Q_INVOKABLE void acceptSavedFile(const QString& path);
    // For safe save on the bookmark worker; never exposed to QML.
    [[nodiscard]] QString passwordForPath(const QString& path) const;

    // For the in-process page renderer only; never exposed to QML. The password
    // lives in memory for the tab's lifetime and is never persisted or logged.
    struct RenderSource {
        QString path;
        QString password;
        quint64 revision{};
        quint64 opening{}; // the same for every revision Atlas saved since it was opened
    };
    [[nodiscard]] std::optional<RenderSource> renderSource(qulonglong sessionId) const;

signals:
    void fileSizeKnown(const QString& path, double bytes);
    void linkedPdfMissing(const QString& name);
    void released(bool saved);
    void startPageAsked(quint64 sessionId);
    void filesMissing(const QStringList& paths);
    void closeCancelled();
    void sessionEndingChanged();
    void closeWaiting(quint64 sessionId); // closing it was asked for while it is held
    void activeIndexChanged();
    void countChanged();
    void restoreEnabledChanged();
    void closedChanged();
    void commentsWithoutBook(const QString& book); // what the file calls it, or ""
    void droppedSorted(const QStringList& books, const QStringList& folders, const QStringList& comments,
        const QStringList& bookmarks, int others);

private:
    struct PendingOpen {
        std::uint64_t sessionId{};
        std::uint64_t revision{};
        std::unique_ptr<QFutureWatcher<atlas::reader::OpenResult>> watcher;
    };

    bool eventFilter(QObject* watched, QEvent* event) override; // only while Ctrl+Tab goes through the tabs
    [[nodiscard]] std::uint64_t frontTab() const;               // 0 is the Library
    void endWalk();
    void beginOpen(const QString& sourcePath);
    void askFor(QVariantMap start); // for the tab in front
    void openWithBooks(const QStringList& comments);
    void wake();                    // reads the book in front when it only had its tab
    void launchOpen(
        std::uint64_t sessionId,
        std::uint64_t revision,
        const QString& sourcePath,
        const QString& password = {});
    void cancelPending(std::uint64_t sessionId);
    void scheduleRetiredCleanup(QFutureWatcher<atlas::reader::OpenResult>* watcher);
    void refreshModel(int previousActiveIndex, int previousCount);
    void restoreSessions();
    void markRunning(const QString& stage) const; // empty: nothing runs
    void settle();
    void startCapabilityCheck(std::uint64_t sessionId);
    struct CapabilityState {
        QVariantMap map;
        RevisionStamp baseline;
        RevisionStamp seen; // the last change that was looked into
        quint64 generation{};
    };
    std::unordered_map<std::uint64_t, CapabilityState> capabilities_;
    std::vector<QFuture<void>> capabilityJobs_;
    quint64 capabilityGeneration_{}; // never reused when a tab's state is reset
    void saveSessions() const;
    [[nodiscard]] QString settingsPath() const;
    [[nodiscard]] static QString normalizedSourceKey(const QString& sourcePath);
    [[nodiscard]] static std::filesystem::path toPath(const QString& sourcePath);

    atlas::reader::ReaderSessionModel model_;
    std::filesystem::path profileDirectory_;
    std::unordered_map<std::uint64_t, std::unique_ptr<PendingOpen>> pending_;
    std::vector<std::unique_ptr<PendingOpen>> retired_;
    std::unordered_map<std::uint64_t, QVariantMap> starts_;
    std::unordered_set<std::uint64_t> asleep_; // tabs of the last run, not read until they are shown
    bool restoring_{};
    std::unordered_set<std::uint64_t> restored_;
    std::unordered_set<std::uint64_t> unsaved_;
    QStringList closed_;
    std::vector<std::uint64_t> used_; // tabs, the last one shown first
    std::vector<std::uint64_t> walk_; // the same while Ctrl is held
    std::size_t walked_{};
    std::unordered_map<std::uint64_t, bool> held_; // being saved: was closing asked for meanwhile?
    std::unordered_map<std::uint64_t, QString> sessionPasswords_;
    bool restoreEnabled_{true};
    QString lastEnd_;
    bool sessionEnding_{};
    bool looking_{};
    bool libraryVisible_{true};
};

} // namespace atlas::app
