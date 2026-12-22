#include "app/reader/ReaderController.h"

#include "app/annotations/CommentImport.h"
#include "app/index/LibraryMetadataPolicy.h"
#include "app/platform/FreeMemory.h"
#include "app/reader/PdfLinks.h"
#include "app/storage/ReplaceFile.h"
#include "core/reader/ViewportLayout.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QUrl>
#include <QUrlQuery>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QProcess>
#include <QFileInfo>
#include <QPdfDocument>
#include <QPointer>
#include <QSettings>
#include <QTimer>
#include <QtConcurrentRun>

#include <algorithm>
#include <map>
#include <ranges>
#include <utility>

namespace atlas::app {
namespace {

[[nodiscard]] bool isCommentList(const QString& name) {
    return std::ranges::any_of(std::initializer_list<const char*>{".fdf", ".xfdf", ".atlas-comments.json"},
                               [&name](const char* ending) { return name.endsWith(QLatin1String(ending), Qt::CaseInsensitive); });
}

[[nodiscard]] std::string toUtf8(const QString& value) {
    const auto bytes = value.toUtf8();
    return {bytes.constData(), static_cast<std::size_t>(bytes.size())};
}

[[nodiscard]] QString fromUtf8(const std::string& value) {
    return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
}

[[nodiscard]] QString pathToQString(const std::filesystem::path& path) {
#ifdef _WIN32
    return QString::fromStdWString(path.wstring());
#else
    const auto utf8 = path.u8string();
    return QString::fromUtf8(reinterpret_cast<const char*>(utf8.data()), static_cast<qsizetype>(utf8.size()));
#endif
}

[[nodiscard]] atlas::reader::OpenResult inspectPdf(
    const QString& sourcePath,
    const QString& password = {}) {
    using atlas::reader::OpenResult;
    using atlas::reader::OpenState;
    const QFileInfo fileInfo{sourcePath};
    bool notPdf = false;
    // The PC may have stopped while a save was putting the new file in place.
    if (!fileInfo.exists()) returnSetAsideFile(sourcePath);
    if (!fileInfo.exists() || !fileInfo.isFile()) {
        return {OpenState::missing, {}, 0, "The file is no longer available."};
    }
    {
        QFile file{sourcePath};
        if (!file.open(QIODevice::ReadOnly)) return {OpenState::noAccess, {}, 0, toUtf8(file.errorString())};
        if (file.size() == 0) return {OpenState::malformed, {}, 0, "empty-file"};
        if (file.size() > kLargestPdf) return {OpenState::failed, {}, 0, "too-large"};
        if (!memoryFor(file.size())) return {OpenState::failed, {}, 0, "no-memory"};
        if (!file.read(1024).contains("%PDF-")) notPdf = true;
    }

    QPdfDocument document;
    if (!password.isEmpty()) document.setPassword(password);
    switch (const auto error = document.load(sourcePath)) {
    case QPdfDocument::Error::None: {
        const QString title = atlas::index::libraryDisplayTitle(
            document.metaData(QPdfDocument::MetaDataField::Title).toString(),
            fileInfo.completeBaseName());
        return {OpenState::ready, toUtf8(title), document.pageCount(), {}};
    }
    case QPdfDocument::Error::FileNotFound:
        return {OpenState::missing, {}, 0, "The file is no longer available."};
    case QPdfDocument::Error::IncorrectPassword:
        return {OpenState::passwordRequired, {}, 0,
            password.isEmpty() ? "password-required" : "incorrect-password"};
    case QPdfDocument::Error::UnsupportedSecurityScheme:
        return {OpenState::unsupportedSecurity, {}, 0, "This PDF uses unsupported security."};
    case QPdfDocument::Error::InvalidFileFormat:
        return {OpenState::malformed, {}, 0, notPdf ? "not-pdf" : "damaged-pdf"};
    case QPdfDocument::Error::DataNotYetAvailable:
    case QPdfDocument::Error::Unknown:
        return {OpenState::failed, {}, 0, "Atlas could not open this PDF."};
    }
    return {OpenState::failed, {}, 0, "Atlas could not open this PDF."};
}

} // namespace

ReaderController::ReaderController(std::filesystem::path profileDirectory, QObject* parent)
    : QAbstractListModel{parent}, profileDirectory_{std::move(profileDirectory)} {
    connect(this, &ReaderController::activeIndexChanged, this, [this] {
        if (!walk_.empty()) return;
        std::erase(used_, frontTab());
        used_.insert(used_.begin(), frontTab());
    });
    restoreSessions();
}

ReaderController::~ReaderController() {
    endsWell();
    for (auto& [id, pending] : pending_) {
        Q_UNUSED(id);
        QObject::disconnect(pending->watcher.get(), nullptr, this, nullptr);
        pending->watcher->cancel();
    }
    for (auto& pending : retired_) {
        QObject::disconnect(pending->watcher.get(), nullptr, this, nullptr);
        pending->watcher->cancel();
    }
    for (auto& [id, pending] : pending_) {
        Q_UNUSED(id);
        pending->watcher->waitForFinished();
    }
    for (auto& pending : retired_) pending->watcher->waitForFinished();
    // Permission probes run qpdf too; discarding their futures allowed them to
    // outlive the controller and keep a source file in use after shutdown.
    for (auto& job : capabilityJobs_) job.waitForFinished();
    pending_.clear();
    retired_.clear();
}

int ReaderController::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(model_.sessions().size());
}

QVariant ReaderController::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()) return {};
    const auto& session = model_.sessions().at(static_cast<std::size_t>(index.row()));
    switch (role) {
    case SessionIdRole: return QVariant::fromValue<qulonglong>(session.id);
    case TitleRole: return pathToQString(session.source.stem());
    case SourceRole: return pathToQString(session.source);
    case StatusRole: return asleep_.contains(session.id) ? QStringLiteral("asleep")
                                                          : QString::fromLatin1(atlas::reader::openStateName(session.state));
    case PageCountRole: return session.pageCount;
    case DetailRole: return fromUtf8(session.detail);
    case DocumentTitleRole: return fromUtf8(session.title);
    case CapabilityRole: {
        const auto it = capabilities_.find(session.id);
        return it == capabilities_.end() ? QVariantMap{{QStringLiteral("checked"), false}} : it->second.map;
    }
    case UnsavedRole: return unsaved_.contains(session.id);
    default: return {};
    }
}

QHash<int, QByteArray> ReaderController::roleNames() const {
    return {{SessionIdRole, "sessionId"}, {TitleRole, "title"}, {SourceRole, "sourcePath"},
        {StatusRole, "status"}, {PageCountRole, "pageCount"}, {DetailRole, "detail"},
        {DocumentTitleRole, "documentTitle"}, {CapabilityRole, "capability"}, {UnsavedRole, "unsaved"}};
}

int ReaderController::activeIndex() const { return libraryVisible_ ? -1 : model_.activeIndex(); }

void ReaderController::setActiveIndex(int index) {
    if (index < 0 || index >= rowCount()) return;
    const int previous = activeIndex();
    libraryVisible_ = false;
    const bool activated = model_.activate(model_.sessions().at(static_cast<std::size_t>(index)).id);
    Q_ASSERT(activated);
    wake();
    if (previous != activeIndex()) emit activeIndexChanged();
    saveSessions();
}

bool ReaderController::hasSessions() const { return !model_.sessions().empty(); }
bool ReaderController::restoreEnabled() const { return restoreEnabled_; }

void ReaderController::setRestoreEnabled(bool enabled) {
    if (restoreEnabled_ == enabled) return;
    restoreEnabled_ = enabled;
    emit restoreEnabledChanged();
    saveSessions();
}

void ReaderController::openLocalPath(const QString& path) {
    openLocalFile(QUrl::fromLocalFile(path));
}

QVariantMap ReaderController::checkedLink(const QVariantMap& action, const QString& bookPath) const { return checkedAction(action, bookPath); }

void ReaderController::openLocalPathAt(const QString& path, int page) {
    openLocalPath(path);
    if (page >= 0) askFor({{QStringLiteral("page"), page}});
}

void ReaderController::askFor(QVariantMap start) {
    const int at = activeIndex();
    if (at < 0) return;
    const auto id = model_.sessions().at(static_cast<std::size_t>(at)).id;
    starts_[id] = std::move(start);
    emit startPageAsked(id);
}

QString ReaderController::requestFor(const QString& argument, const QString& page, const QString& words) {
    QString path = argument;
    QUrlQuery place;
    if (!QFileInfo::exists(argument)) { // a name may hold a #, so the file itself comes first
        const QUrl address{argument};
        const qsizetype mark = argument.lastIndexOf(QStringLiteral(".pdf#"), -1, Qt::CaseInsensitive);
        if (address.isLocalFile()) {
            path = address.toLocalFile();
            place.setQuery(address.fragment(QUrl::FullyEncoded));
        } else if (mark > 0) {
            path = argument.left(mark + 4);
            place.setQuery(argument.mid(mark + 5));
        }
    }
    if (!page.isEmpty()) { place.removeAllQueryItems(QStringLiteral("page")); place.addQueryItem(QStringLiteral("page"), QString::fromLatin1(QUrl::toPercentEncoding(page))); }
    if (!words.isEmpty()) { place.removeAllQueryItems(QStringLiteral("search")); place.addQueryItem(QStringLiteral("search"), QString::fromLatin1(QUrl::toPercentEncoding(words))); }
    path = QFileInfo{path}.absoluteFilePath();
    if (place.isEmpty()) return path;
    QUrl request = QUrl::fromLocalFile(path);
    request.setFragment(place.query(QUrl::FullyEncoded), QUrl::StrictMode);
    return QString::fromLatin1(request.toEncoded());
}

void ReaderController::openFiles(const QList<QUrl>& files) {
    QStringList comments;
    for (const QUrl& file : files) {
        if (isCommentList(file.toLocalFile())) comments << file.toLocalFile();
        else openLocalFile(file);
    }
    openWithBooks(comments);
}

// Only the name is taken from the file: the book is the one in front, or lies beside it.
void ReaderController::openWithBooks(const QStringList& files) {
    if (files.isEmpty()) return;
    struct Found {
        QString file;
        QString book;  // its path
        QString named;
    };
    QtConcurrent::run([files] {
        constexpr qint64 largest = 256LL * 1024 * 1024;
        std::vector<Found> all;
        for (const QString& path : files) {
            Found found{path, {}, {}};
            QFile content{path};
            if (content.size() <= largest && content.open(QIODevice::ReadOnly)) found.named = bookOfComments(content.readAll());
            const QDir folder = QFileInfo{path}.dir();
            for (const QString& name : {found.named, QUrl::fromPercentEncoding(found.named.toUtf8())}) {
                if (found.book.isEmpty() && name.endsWith(QStringLiteral(".pdf"), Qt::CaseInsensitive) && QFileInfo{folder.filePath(name)}.isFile()) found.book = folder.filePath(name);
            }
            all.push_back(std::move(found));
        }
        return all;
    }).then(this, [this](const std::vector<Found>& all) {
        std::map<QString, QStringList> byBook;
        const int at = activeIndex();
        const QString front = at < 0 ? QString{} : pathToQString(model_.sessions().at(static_cast<std::size_t>(at)).source);
        for (const Found& found : all) {
            const bool isFront = !found.named.isEmpty() && QFileInfo{front}.fileName().compare(found.named, Qt::CaseInsensitive) == 0;
            const QString book = isFront ? front : found.book;
            if (book.isEmpty()) emit commentsWithoutBook(found.named);
            else byBook[book] << found.file;
        }
        for (const auto& [book, comments] : byBook) {
            openLocalPath(book);
            askFor({{QStringLiteral("comments"), comments}});
        }
    });
}

void ReaderController::openRequest(const QString& request) {
    if (isCommentList(request)) return openWithBooks({request});
    if (!request.startsWith(QStringLiteral("file:"))) {
        openLocalPath(request);
        return;
    }
    const QUrl address = QUrl::fromEncoded(request.toLatin1());
    if (!address.isLocalFile()) return;
    openLocalFile(address);
    const QUrlQuery place{address.fragment(QUrl::FullyEncoded)};
    QVariantMap start;
    const auto take = [&](const QString& item, const QString& as) {
        // Links write a word list in quotation marks, with + or %20 between the words.
        QString value = place.queryItemValue(item, QUrl::FullyDecoded);
        if (item == QStringLiteral("search")) value = value.replace(u'+', u' ').remove(u'"');
        if (value = value.trimmed(); !value.isEmpty()) start.insert(as, value);
    };
    take(QStringLiteral("page"), QStringLiteral("label"));
    take(QStringLiteral("search"), QStringLiteral("words"));
    if (!start.isEmpty()) askFor(std::move(start));
}

void ReaderController::lookForFiles(const QStringList& paths) {
    QtConcurrent::run([paths] {
        QStringList gone;
        for (const QString& path : paths) if (!QFileInfo::exists(path)) gone.append(path);
        return gone;
    }).then(this, [this](const QStringList& gone) { emit filesMissing(gone); });
}

void ReaderController::wake() {
    const int at = activeIndex();
    if (restoring_ || at < 0) return;
    const auto& session = model_.sessions().at(static_cast<std::size_t>(at));
    if (asleep_.erase(session.id) == 0) return;
    const auto row = index(at);
    emit dataChanged(row, row, {StatusRole});
    launchOpen(session.id, session.revision, pathToQString(session.source));
}

bool ReaderController::isOpen(const QUrl& file) const {
    const QString path = QDir::cleanPath(file.toLocalFile());
    return std::ranges::any_of(model_.sessions(), [&](const auto& session) {
        return QDir::cleanPath(pathToQString(session.source)).compare(path, Qt::CaseInsensitive) == 0;
    });
}

bool ReaderController::wasRestored(quint64 sessionId) const { return restored_.contains(sessionId); }

QVariantMap ReaderController::takeStart(quint64 sessionId) {
    const auto found = starts_.extract(sessionId);
    return found.empty() ? QVariantMap{} : found.mapped();
}

void ReaderController::openLocalFile(const QUrl& file) {
    if (file.isLocalFile()) beginOpen(QDir::cleanPath(file.toLocalFile()));
}

void ReaderController::closeAt(int index) {
    if (index < 0 || index >= rowCount()) return;
    const int previousActive = activeIndex();
    const int previousCount = rowCount();
    const auto id = model_.sessions().at(static_cast<std::size_t>(index)).id;
    if (const auto held = held_.find(id); held != held_.end()) {
        held->second = true;
        emit closeWaiting(id);
        return;
    }
    closed_.prepend(pathToQString(model_.sessions().at(static_cast<std::size_t>(index)).source));
    if (closed_.size() > 10) closed_.removeLast();
    cancelPending(id);
    sessionPasswords_.erase(id);
    capabilities_.erase(id);
    starts_.erase(id);
    asleep_.erase(id);
    restored_.erase(id);
    unsaved_.erase(id);
    beginRemoveRows({}, index, index);
    const bool closed = model_.close(id);
    Q_ASSERT(closed);
    endRemoveRows();
    if (model_.sessions().empty()) libraryVisible_ = true;
    refreshModel(previousActive, previousCount);
    saveSessions();
    emit closedChanged();
}

void ReaderController::setUnsaved(quint64 sessionId, bool unsaved) {
    const auto& sessions = model_.sessions();
    const auto at = std::ranges::find(sessions, sessionId, &atlas::reader::Session::id);
    if (at == sessions.end() || unsaved == unsaved_.contains(sessionId)) return;
    if (unsaved) unsaved_.insert(sessionId);
    else unsaved_.erase(sessionId);
    const auto row = index(static_cast<int>(at - sessions.begin()));
    emit dataChanged(row, row, {UnsavedRole});
}

void ReaderController::reopenClosed() {
    if (!closed_.isEmpty()) openLocalPath(QString{closed_.front()});
}

void ReaderController::forgetClosed() {
    if (closed_.isEmpty()) return;
    closed_.clear();
    emit closedChanged();
}

void ReaderController::sortDropped(const QList<QUrl>& files) {
    struct Sorted {
        QStringList books, folders, comments, bookmarks;
        int others{};
    };
    QtConcurrent::run([files] {
        Sorted sorted;
        for (const QUrl& file : files) {
            const QString path = file.isLocalFile() ? QDir::cleanPath(file.toLocalFile()) : QString{};
            const QString name = path.toLower();
            const QFileInfo info{path};
            if (path.isEmpty()) ++sorted.others;
            else if (info.isDir()) sorted.folders.append(path);
            else if (!info.isFile()) ++sorted.others;
            else if (isCommentList(name)) sorted.comments.append(path);
            else if (name.endsWith(QStringLiteral(".atlas-bookmarks.json")) || name.endsWith(QStringLiteral(".xml"))) sorted.bookmarks.append(path);
            else {
                // A PDF is one by what it holds, whatever it is called.
                QFile content{path};
                const bool pdf = name.endsWith(QStringLiteral(".pdf"))
                    || (content.open(QIODevice::ReadOnly) && content.read(1024).contains("%PDF-"));
                if (pdf) sorted.books.append(path);
                else ++sorted.others;
            }
        }
        return sorted;
    }).then(this, [this](const Sorted& sorted) {
        emit droppedSorted(sorted.books, sorted.folders, sorted.comments, sorted.bookmarks, sorted.others);
    });
}

void ReaderController::openLinkedPdf(const QString& path, int page) {
    QtConcurrent::run([path] { return QFileInfo{path}.isFile(); }).then(this, [this, path, page](bool found) {
        if (found) openLocalPathAt(path, page);
        else emit linkedPdfMissing(QFileInfo{path}.fileName());
    });
}

void ReaderController::askFileSize(const QString& path) {
    QtConcurrent::run([path] { return static_cast<double>(QFileInfo{path}.size()); }).then(this, [this, path](double bytes) { emit fileSizeKnown(path, bytes); });
}

void ReaderController::holdOpen(quint64 sessionId) { held_.try_emplace(sessionId, false); }

void ReaderController::announceHeld() {
    std::vector<std::uint64_t> ids;
    for (const auto& [id, asked] : held_) ids.push_back(id);
    for (const auto id : ids) emit closeWaiting(id);
}

void ReaderController::cancelClose() {
    for (auto& [id, asked] : held_) asked = false;
    emit closeCancelled();
}

void ReaderController::letClose(quint64 sessionId, bool saved) {
    const auto held = held_.find(sessionId);
    if (held == held_.end()) return;
    const bool close = held->second && saved;
    held_.erase(held);
    if (close) {
        const auto& sessions = model_.sessions();
        const auto at = std::ranges::find(sessions, sessionId, &atlas::reader::Session::id);
        if (at != sessions.end()) closeAt(static_cast<int>(at - sessions.begin()));
    }
    emit released(saved);
}

void ReaderController::closeOthers(int index) {
    if (index < 0 || index >= rowCount()) return;
    closeRight(index);
    closeLeft(index);
}

void ReaderController::closeLeft(int index) {
    if (index <= 0 || index >= rowCount()) return;
    for (int i = index - 1; i >= 0; --i) closeAt(i);
}

void ReaderController::closeRight(int index) {
    if (index < 0 || index >= rowCount()) return;
    for (int i = rowCount() - 1; i > index; --i) closeAt(i);
}

void ReaderController::copyPathAt(int index) const {
    if (index < 0 || index >= rowCount()) return;
    const QString path = pathToQString(model_.sessions().at(static_cast<std::size_t>(index)).source);
    if (auto* clipboard = QGuiApplication::clipboard()) clipboard->setText(QDir::toNativeSeparators(path));
}

void ReaderController::copyText(const QString& text) const {
    if (auto* clipboard = QGuiApplication::clipboard()) clipboard->setText(text);
}

bool ReaderController::openExternalLink(const QString& url) const {
    const QUrl target{url}; // as the question before it reads the address: a space becomes %20
    const QString scheme = target.scheme().toLower();
    if (!target.isValid() || (scheme != QStringLiteral("https") && scheme != QStringLiteral("http") &&
                              scheme != QStringLiteral("mailto"))) {
        return false;
    }
    return QDesktopServices::openUrl(target);
}

void ReaderController::showInFolderAt(int index) const {
    if (index < 0 || index >= rowCount()) return;
    showPathInFolder(pathToQString(model_.sessions().at(static_cast<std::size_t>(index)).source));
}

QVariantList ReaderController::zoomLevels() {
    return {atlas::reader::kZoomLevels.begin(), atlas::reader::kZoomLevels.end()};
}

void ReaderController::showPathInFolder(const QString& path) const {
    if (path.isEmpty() || !QFileInfo::exists(path)) return;
    if (QFileInfo{path}.isDir()) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
        return;
    }
#ifdef Q_OS_WIN
    // Explorer opens the folder with the file selected; nothing is executed.
    QProcess::startDetached(QStringLiteral("explorer.exe"),
                            {QStringLiteral("/select,"), QDir::toNativeSeparators(path)});
#else
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo{path}.absolutePath()));
#endif
}

void ReaderController::retryAt(int index) {
    if (index < 0 || index >= rowCount()) return;
    const int previousActive = activeIndex();
    const auto& session = model_.sessions().at(static_cast<std::size_t>(index));
    const auto id = session.id;
    const QString sourcePath = pathToQString(session.source);
    cancelPending(id);
    const auto revision = model_.reopen(id);
    if (!revision.has_value()) return;
    libraryVisible_ = false;
    emit dataChanged(this->index(index), this->index(index));
    if (previousActive != activeIndex()) emit activeIndexChanged();
    launchOpen(id, *revision, sourcePath);
}

void ReaderController::submitPassword(int index, const QString& password) {
    if (index < 0 || index >= rowCount() || password.isEmpty()) return;
    const auto& session = model_.sessions().at(static_cast<std::size_t>(index));
    if (session.state != atlas::reader::OpenState::passwordRequired) return;

    const int previousActive = activeIndex();
    const auto id = session.id;
    const QString sourcePath = pathToQString(session.source);
    cancelPending(id);
    const auto revision = model_.reopen(id);
    if (!revision.has_value()) return;
    libraryVisible_ = false;
    emit dataChanged(this->index(index), this->index(index));
    if (previousActive != activeIndex()) emit activeIndexChanged();
    launchOpen(id, *revision, sourcePath, password);
}

std::optional<ReaderController::RenderSource> ReaderController::renderSource(qulonglong sessionId) const {
    for (const auto& session : model_.sessions()) {
        if (session.id != sessionId) continue;
        if (session.state != atlas::reader::OpenState::ready) return std::nullopt;
        RenderSource source;
        source.path = pathToQString(session.source);
        source.revision = session.revision;
        source.opening = session.revision - session.saves;
        if (const auto it = sessionPasswords_.find(sessionId); it != sessionPasswords_.end()) {
            source.password = it->second;
        }
        return source;
    }
    return std::nullopt;
}

void ReaderController::closeActive() { closeAt(activeIndex()); }

void ReaderController::closeAll() {
    for (int index = rowCount() - 1; index >= 0; --index) closeAt(index);
}

void ReaderController::showLibrary() {
    if (!libraryVisible_) {
        libraryVisible_ = true;
        emit activeIndexChanged();
        saveSessions();
    }
}

std::uint64_t ReaderController::frontTab() const {
    return activeIndex() < 0 ? 0 : model_.sessions().at(static_cast<std::size_t>(activeIndex())).id;
}

void ReaderController::recentTab(int step) {
    const auto& sessions = model_.sessions();
    const auto open = [&](std::uint64_t id) { return id == 0 || std::ranges::contains(sessions, id, &atlas::reader::Session::id); };
    if (walk_.empty() || !std::ranges::all_of(walk_, open)) {
        endWalk();
        std::erase_if(used_, [&](std::uint64_t id) { return !open(id); });
        // Tabs that were never in front come last, as they stand.
        for (const auto& session : sessions) if (!std::ranges::contains(used_, session.id)) used_.push_back(session.id);
        if (!std::ranges::contains(used_, std::uint64_t{0})) used_.push_back(0);
        walk_ = used_;
        walked_ = 0;
        qGuiApp->installEventFilter(this);
    }
    const auto count = static_cast<std::ptrdiff_t>(walk_.size());
    walked_ = static_cast<std::size_t>(((static_cast<std::ptrdiff_t>(walked_) + step) % count + count) % count);
    const auto id = walk_[walked_];
    if (id == 0) showLibrary();
    else setActiveIndex(static_cast<int>(std::ranges::find(sessions, id, &atlas::reader::Session::id) - sessions.begin()));
}

void ReaderController::endWalk() {
    if (walk_.empty()) return;
    qGuiApp->removeEventFilter(this);
    walk_.clear();
    std::erase(used_, frontTab());
    used_.insert(used_.begin(), frontTab());
}

bool ReaderController::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::ApplicationDeactivate
        || (event->type() == QEvent::KeyRelease && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Control)) endWalk();
    return QAbstractListModel::eventFilter(watched, event);
}

void ReaderController::beginOpen(const QString& sourcePath) {
    const QFileInfo fileInfo{sourcePath};
    const int previousActive = activeIndex();
    const int previousCount = rowCount();
    const std::string key = toUtf8(normalizedSourceKey(sourcePath));
    if (closed_.removeIf([&](const QString& path) { return toUtf8(normalizedSourceKey(path)) == key; }) > 0) emit closedChanged();
    // The other tabs keep their views, comments and running saves.
    const bool isNew = std::ranges::find(model_.sessions(), key, &atlas::reader::Session::sourceKey) == model_.sessions().end();
    if (isNew) beginInsertRows({}, previousCount, previousCount);
    const auto result = model_.beginOpen(toPath(sourcePath), key, toUtf8(fileInfo.completeBaseName()));
    libraryVisible_ = false;
    if (isNew) endInsertRows();
    if (result.needsOpen && restoring_) asleep_.insert(result.sessionId);
    else if (result.needsOpen) launchOpen(result.sessionId, result.revision, sourcePath);
    refreshModel(previousActive, previousCount);
    saveSessions();
}

void ReaderController::launchOpen(
    std::uint64_t sessionId,
    std::uint64_t revision,
    const QString& sourcePath,
    const QString& password) {
    cancelPending(sessionId);

    auto pending = std::make_unique<PendingOpen>();
    pending->sessionId = sessionId;
    pending->revision = revision;
    pending->watcher = std::make_unique<QFutureWatcher<atlas::reader::OpenResult>>();
    auto* watcher = pending->watcher.get();
    connect(watcher, &QFutureWatcherBase::finished, this, [this, sessionId, revision, watcher, password] {
        const auto& sessions = model_.sessions();
        const auto found = std::find_if(sessions.begin(), sessions.end(), [sessionId](const auto& session) {
            return session.id == sessionId;
        });
        const int row = found == sessions.end() ? -1 : static_cast<int>(std::distance(sessions.begin(), found));
        const bool accepted = !watcher->isCanceled() && model_.completeOpen(sessionId, revision, watcher->result());
        if (accepted) {
            if (!password.isEmpty() && watcher->result().state == atlas::reader::OpenState::ready) {
                sessionPasswords_[sessionId] = password;
            } else {
                sessionPasswords_.erase(sessionId);
            }
        }
        if (accepted && row >= 0) {
            emit dataChanged(index(row), index(row));
            saveSessions();
        }
        if (accepted && watcher->result().state == atlas::reader::OpenState::ready) {
            capabilities_.erase(sessionId); // a (re)open accepts the file as it is now
            startCapabilityCheck(sessionId);
        }
        QTimer::singleShot(0, this, [this, sessionId, revision, watcher] {
            const auto pending = pending_.find(sessionId);
            if (pending != pending_.end()
                && pending->second->revision == revision
                && pending->second->watcher.get() == watcher) {
                pending_.erase(pending);
            }
        });
    });
    pending_.emplace(sessionId, std::move(pending));
    watcher->setFuture(QtConcurrent::run([sourcePath, password] { return inspectPdf(sourcePath, password); }));
}

void ReaderController::cancelPending(std::uint64_t sessionId) {
    const auto pending = pending_.find(sessionId);
    if (pending == pending_.end()) return;

    auto retired = std::move(pending->second);
    pending_.erase(pending);
    auto* watcher = retired->watcher.get();
    QObject::disconnect(watcher, nullptr, this, nullptr);
    watcher->cancel();
    retired_.push_back(std::move(retired));

    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher] {
        scheduleRetiredCleanup(watcher);
    });
    if (watcher->isFinished()) scheduleRetiredCleanup(watcher);
}

void ReaderController::scheduleRetiredCleanup(QFutureWatcher<atlas::reader::OpenResult>* watcher) {
    QTimer::singleShot(0, this, [this, watcher] {
        const auto retired = std::find_if(retired_.begin(), retired_.end(), [watcher](const auto& pending) {
            return pending->watcher.get() == watcher;
        });
        if (retired != retired_.end()) retired_.erase(retired);
    });
}

void ReaderController::recheckCapabilities(int index) {
    if (index < 0 || index >= rowCount()) return;
    const auto& session = model_.sessions().at(static_cast<std::size_t>(index));
    if (session.state == atlas::reader::OpenState::ready) startCapabilityCheck(session.id);
}

void ReaderController::lookAgain(int index) {
    if (index < 0 || index >= rowCount()) return;
    const auto& session = model_.sessions().at(static_cast<std::size_t>(index));
    const auto known = capabilities_.find(session.id);
    if (session.state != atlas::reader::OpenState::ready || known == capabilities_.end() || !known->second.baseline.valid()) return;
    if (std::exchange(looking_, true)) return; // a drive that is off answers late
    const auto id = session.id;
    const RevisionStamp baseline = known->second.baseline;
    QtConcurrent::run([path = pathToQString(session.source)] { return FileFactsProbe::stamp(path); })
        .then(this, [this, id, baseline](const RevisionStamp& now) {
            looking_ = false;
            const auto found = capabilities_.find(id);
            // A save of Atlas's own has forgotten the baseline meanwhile.
            if (found == capabilities_.end() || found->second.baseline != baseline) return;
            const QString gone = QStringLiteral("gone");
            const bool wasGone = found->second.map.contains(gone);
            if (now.valid() == wasGone) {
                if (wasGone) found->second.map.remove(gone);
                else found->second.map.insert(gone, true); // the rest still holds for the pages that are open
                const auto& sessions = model_.sessions();
                const auto at = std::ranges::find(sessions, id, &atlas::reader::Session::id);
                const auto row = this->index(static_cast<int>(at - sessions.begin()));
                if (at != sessions.end()) emit dataChanged(row, row, {CapabilityRole});
            }
            // Once for each change: the check reads the whole file.
            RevisionStamp& seen = found->second.seen;
            if (now.valid() && now != (seen.valid() ? seen : baseline)) {
                seen = now;
                startCapabilityCheck(id);
            }
        });
}

void ReaderController::acceptSavedFile(const QString& path) {
    const QString key = normalizedSourceKey(path);
    for (std::size_t row = 0; row < model_.sessions().size(); ++row) {
        const auto& session = model_.sessions().at(row);
        if (normalizedSourceKey(pathToQString(session.source)) != key) continue;
        capabilities_[session.id].seen = {};
        capabilities_[session.id].baseline = {}; // the next check records the saved revision
        if (!model_.markSaved(session.id)) continue;
        startCapabilityCheck(session.id);
        const QModelIndex changed = index(static_cast<int>(row));
        emit dataChanged(changed, changed); // the page view and thumbnails read the new file
    }
}

QString ReaderController::passwordForPath(const QString& path) const {
    const QString key = normalizedSourceKey(path);
    for (const auto& session : model_.sessions()) {
        if (normalizedSourceKey(pathToQString(session.source)) != key) continue;
        const auto found = sessionPasswords_.find(session.id);
        if (found != sessionPasswords_.end()) return found->second;
    }
    return {};
}

void ReaderController::startCapabilityCheck(std::uint64_t sessionId) {
    const auto found = std::find_if(model_.sessions().begin(), model_.sessions().end(),
                                    [sessionId](const auto& session) { return session.id == sessionId; });
    if (found == model_.sessions().end()) return;
    const QString path = pathToQString(found->source);
    const auto passwordIt = sessionPasswords_.find(sessionId);
    const QString password = passwordIt == sessionPasswords_.end() ? QString{} : passwordIt->second;
    auto& state = capabilities_[sessionId];
    const quint64 generation = ++capabilityGeneration_;
    state.generation = generation;
    const RevisionStamp baseline = state.baseline;
    QPointer<ReaderController> self{this};
    // Runs qpdf and file probes off the UI thread; only reads.
    std::erase_if(capabilityJobs_, [](const auto& job) { return job.isFinished(); });
    capabilityJobs_.push_back(QtConcurrent::run([self, sessionId, generation, path, password, baseline] {
        const auto result = checkDocumentCapabilities(path, password, baseline);
        QMetaObject::invokeMethod(qApp, [self, sessionId, generation, result] {
            if (!self) return;
            const auto it = self->capabilities_.find(sessionId);
            if (it == self->capabilities_.end() || it->second.generation != generation) return;
            if (!it->second.baseline.valid()) it->second.baseline = result.stamp;
            it->second.map = capabilityMap(result.assessment, result.pdf);
            const auto& sessions = self->model_.sessions();
            for (std::size_t row = 0; row < sessions.size(); ++row) {
                if (sessions[row].id != sessionId) continue;
                const QModelIndex changed = self->index(static_cast<int>(row));
                emit self->dataChanged(changed, changed, {CapabilityRole});
            }
        }, Qt::QueuedConnection);
    }));
}

void ReaderController::refreshModel(int previousActiveIndex, int previousCount) {
    wake();
    if (previousCount != rowCount()) emit countChanged();
    if (previousActiveIndex != activeIndex()) emit activeIndexChanged();
}

void ReaderController::restoreSessions() {
    QSettings settings{settingsPath(), QSettings::IniFormat};
    restoreEnabled_ = settings.value(QStringLiteral("restoreEnabled"), true).toBool(); // Foxit-style "restore last session", on unless turned off
    if (!restoreEnabled_) return;
    const QStringList sources = settings.value(QStringLiteral("sources")).toStringList();
    const int active = settings.value(QStringLiteral("active"), -1).toInt(); // read before opening rewrites it
    const QString stage = settings.value(QStringLiteral("running")).toString();
    if (!sources.isEmpty()) lastEnd_ = stage == QStringLiteral("starting") ? QStringLiteral("atStart")
                                     : stage.isEmpty() ? QString{} : QStringLiteral("early");
    // A book that ended Atlas would end it again at every start: its tab comes back, the book does not.
    const bool library = settings.value(QStringLiteral("library"), false).toBool() || lastEnd_ == QStringLiteral("atStart");
    restoring_ = true;
    for (const QString& source : sources) beginOpen(source);
    for (const auto& session : model_.sessions()) restored_.insert(session.id);
    if (active >= 0 && active < rowCount()) setActiveIndex(active); // the tab that was in front
    if (library) showLibrary();
    restoring_ = false;
    markRunning(QStringLiteral("starting"));
    settle();
    wake();
}

void ReaderController::markRunning(const QString& stage) const {
    QSettings settings{settingsPath(), QSettings::IniFormat};
    if (stage.isEmpty()) settings.remove(QStringLiteral("running"));
    else settings.setValue(QStringLiteral("running"), stage);
}

void ReaderController::sessionEnds() {
    endsWell();
    if (std::exchange(sessionEnding_, true)) return;
    emit sessionEndingChanged();
}

void ReaderController::endsWell() const { markRunning({}); }

// The first pages are drawn a while after the book is open.
void ReaderController::settle() {
    QTimer::singleShot(15000, this, [this] {
        if (!pending_.empty()) settle();
        else markRunning(QStringLiteral("reading"));
    });
}

void ReaderController::saveSessions() const {
    QDir{}.mkpath(pathToQString(profileDirectory_));
    QSettings settings{settingsPath(), QSettings::IniFormat};
    settings.setValue(QStringLiteral("restoreEnabled"), restoreEnabled_);
    if (!restoreEnabled_) {
        settings.remove(QStringLiteral("sources"));
        return;
    }
    QStringList sources;
    for (const auto& session : model_.sessions()) sources.push_back(pathToQString(session.source));
    settings.setValue(QStringLiteral("sources"), sources);
    settings.setValue(QStringLiteral("active"), model_.activeIndex());
    settings.setValue(QStringLiteral("library"), libraryVisible_);
    settings.sync();
    if (settings.status() != QSettings::NoError) qWarning("Atlas: the open tabs could not be remembered for the next start.");
}

QString ReaderController::settingsPath() const {
    return QDir{pathToQString(profileDirectory_)}.filePath(QStringLiteral("reader-session.ini"));
}

QString ReaderController::normalizedSourceKey(const QString& sourcePath) {
    QString key = QDir::cleanPath(QFileInfo{sourcePath}.absoluteFilePath());
#ifdef _WIN32
    key = key.toCaseFolded();
#endif
    return key;
}

std::filesystem::path ReaderController::toPath(const QString& sourcePath) {
#ifdef _WIN32
    return std::filesystem::path{sourcePath.toStdWString()};
#else
    const auto bytes = sourcePath.toUtf8();
    return std::filesystem::path{std::string{bytes.constData(), static_cast<std::size_t>(bytes.size())}};
#endif
}

} // namespace atlas::app
