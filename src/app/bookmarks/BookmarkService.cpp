#include "app/bookmarks/BookmarkService.h"

#include "app/bookmarks/OutlineSafeSave.h"
#include "app/document/PdfFileId.h"
#include "app/index/NativeFileIdentityProvider.h"
#include "app/index/SqliteLibraryIndex.h"
#include "core/bookmarks/Reconcile.h"
#include "core/bookmarks/LocationEnvelope.h"

#include <QDateTime>
#include <QFileInfo>
#include <QMetaObject>
#include <QMutex>
#include <QSemaphore>
#include <QUuid>
#include <QVariantMap>

#include <algorithm>
#include <cmath>

namespace atlas::app {

namespace {

[[nodiscard]] std::string toUtf8(const QString& text) {
    const QByteArray bytes = text.toUtf8();
    return {bytes.constData(), static_cast<std::size_t>(bytes.size())};
}

[[nodiscard]] std::string newDocumentId() { return QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString(); }

[[nodiscard]] std::filesystem::path toPath(const QString& path) {
    return std::filesystem::path{reinterpret_cast<const char16_t*>(path.utf16()),
                                 reinterpret_cast<const char16_t*>(path.utf16()) + path.size()};
}

} // namespace

std::optional<bookmarks::BaseSnapshot> baseFromOutline(const QVariantList& outline,
                                                       const std::string& sourceRevision) {
    bookmarks::BaseSnapshot base;
    base.sourceRevision = sourceRevision;
    base.nodes.reserve(static_cast<std::size_t>(outline.size()));
    for (const QVariant& item : outline) {
        const QVariantMap entry = item.toMap();
        if (entry.value(QStringLiteral("outlineUnsupported")).toBool()) return std::nullopt;
        bookmarks::BaseNode node;
        node.key = toUtf8(entry.value(QStringLiteral("key")).toString());
        const QString parentKey = entry.value(QStringLiteral("parentKey")).toString();
        if (!parentKey.isEmpty()) node.parentKey = toUtf8(parentKey);
        node.position = static_cast<std::uint32_t>(std::max(0, entry.value(QStringLiteral("position")).toInt()));
        node.title = toUtf8(entry.value(QStringLiteral("title")).toString());
        const int page = entry.value(QStringLiteral("page")).toInt();
        if (page >= 0) {
            bookmarks::LocationEnvelope envelope;
            envelope.pdf.pageIndex = static_cast<std::uint32_t>(page);
            if (entry.value(QStringLiteral("hasPoint")).toBool()) {
                envelope.pdf.kind = bookmarks::DestinationKind::xyz;
                envelope.pdf.left = std::clamp(entry.value(QStringLiteral("fx")).toDouble(), 0.0, 1.0);
                envelope.pdf.top = std::clamp(entry.value(QStringLiteral("fy")).toDouble(), 0.0, 1.0);
                const double zoom = entry.value(QStringLiteral("zoom")).toDouble();
                if (std::isfinite(zoom) && zoom > 0.0 && zoom <= 64.0) envelope.pdf.zoom = zoom;
            } else {
                envelope.pdf.kind = bookmarks::DestinationKind::fit;
            }
            node.location = bookmarks::encodeLocation(envelope);
        } else if (const auto action = entry.value(QStringLiteral("action")).toMap(); action.value(QStringLiteral("kind")).toString() == QStringLiteral("uri")) {
            node.location = bookmarks::encodeUri(toUtf8(action.value(QStringLiteral("target")).toString()));
        }
        node.look = {entry.value(QStringLiteral("color")).toUInt(), entry.value(QStringLiteral("bold")).toBool(), entry.value(QStringLiteral("italic")).toBool()};
        base.nodes.push_back(std::move(node));
    }
    if (!bookmarks::validateBase(base).empty()) return std::nullopt;
    return base;
}

struct BookmarkService::Storage final {
    std::filesystem::path databasePath;
    std::unique_ptr<index::SqliteLibraryIndex> library;
    std::unique_ptr<bookmarks::SqliteBookmarkOverlay> overlay;
    std::unique_ptr<annotations::SqliteAnnotationStore> comments; // for saving them with the bookmarks

    // Opened on first use, on the worker thread. The library index opens first
    // so the profile is migrated before the overlay checks its schema.
    void ensureOpen() {
        if (!library) library = std::make_unique<index::SqliteLibraryIndex>(databasePath);
        if (!overlay) overlay = std::make_unique<bookmarks::SqliteBookmarkOverlay>(databasePath);
        if (!comments) comments = std::make_unique<annotations::SqliteAnnotationStore>(databasePath);
    }

    // The one book this very file was, when no file is left at its old place.
    [[nodiscard]] std::string movedBook(const std::string& identity) const {
        std::string found;
        for (const auto& location : library->locationsByFilesystemIdentity(identity)) {
            std::error_code error;
            if (std::filesystem::exists(location.source, error)) return {};
            if (!found.empty() && found != location.documentId) return {};
            found = location.documentId;
        }
        return found;
    }

    [[nodiscard]] bool hasLocalWork(const std::string& documentId) const {
        const auto nodes = overlay->load(documentId).nodes;
        if (std::any_of(nodes.begin(), nodes.end(), [](const bookmarks::BookmarkNode& node) {
                return node.state != bookmarks::StorageState::embedded || !node.description.empty() || !node.tags.empty();
            })) return true;
        const auto stored = comments->load(documentId).stored.annotations;
        return std::any_of(stored.begin(), stored.end(), [](const annotations::Annotation& a) {
            return a.state != annotations::StorageState::embedded;
        });
    }

    [[nodiscard]] bool anotherBook(const std::string& documentId, const std::string& revision,
                                   const bookmarks::SqliteBookmarkOverlay::SourceFacts& facts,
                                   const std::optional<bookmarks::BaseSnapshot>& now) const {
        const auto before = overlay->load(documentId).base;
        if (!before || before->sourceRevision == revision) return false;
        const auto known = overlay->sourceFacts(documentId);
        return bookmarks::looksLikeAnotherBook({known.fileId, known.pageCount, &*before},
                                               {facts.fileId, facts.pageCount, now ? &*now : nullptr});
    }

    // Two folders, one inside the other, once made two records of one file. The one
    // with the reader's work stays; with work in both, neither may be dropped.
    void keepOneRecord(std::vector<std::string>& documents, const std::filesystem::path& source) const {
        std::vector<std::string> worked;
        for (const auto& id : documents) if (hasLocalWork(id)) worked.push_back(id);
        if (worked.size() > 1) return;
        const std::string keep = worked.empty() ? documents.front() : worked.front();
        library->keepOneRecord(keep, source);
        documents = {keep};
    }

    [[nodiscard]] BookmarkOpenResult openBook(const QString& path, const QVariantList& outline, int pageCount, OpenChoice choice);
};

BookmarkService::BookmarkService(std::filesystem::path databasePath, QObject* parent)
    : QObject(parent), storage_(std::make_shared<Storage>()) {
    storage_->databasePath = std::move(databasePath);
    thread_.setObjectName(QStringLiteral("atlas-bookmarks"));
    worker_ = new QObject;
    worker_->moveToThread(&thread_);
    connect(&thread_, &QThread::finished, worker_, &QObject::deleteLater);
    thread_.start();
}

BookmarkService::~BookmarkService() {
    // Let queued writes finish (research is never dropped on exit), then close
    // the database on the thread that opened it.
    post([](Storage& storage) {
        storage.comments.reset();
        storage.overlay.reset();
        storage.library.reset();
    });
    waitForIdle();
    thread_.quit();
    thread_.wait();
}

void BookmarkService::post(std::function<void(Storage&)> job) {
    QMetaObject::invokeMethod(
        worker_, [shared = storage_, task = std::move(job)] { task(*shared); }, Qt::QueuedConnection);
}

void BookmarkService::exchangeWork(std::function<void()> work) {
    post([task = std::move(work)](Storage&) { task(); });
}

void BookmarkService::waitForIdle() {
    QSemaphore done;
    post([&done](Storage&) { done.release(); });
    done.acquire();
}

void BookmarkService::open(const QString& path, const QVariantList& outline, int pageCount, QObject* receiver,
                           std::function<void(BookmarkOpenResult)> done, OpenChoice choice) {
    QPointer<QObject> target{receiver};
    QPointer<BookmarkService> self{this};
    post([path, outline, pageCount, target, self, choice, callback = std::move(done)](Storage& storage) mutable {
        BookmarkOpenResult result;
        try {
            storage.ensureOpen();
            result = storage.openBook(path, outline, pageCount, choice);
        } catch (const std::exception&) {
            result = {};
            result.status = BookmarkOpenResult::Status::storageError;
            result.base = baseFromOutline(outline, fileRevision(path));
        }
        QMetaObject::invokeMethod(
            self.data(),
            [target, reply = std::move(callback), answer = std::move(result)]() mutable {
                if (target) reply(std::move(answer));
            },
            Qt::QueuedConnection);
    });
}

BookmarkOpenResult BookmarkService::Storage::openBook(const QString& path, const QVariantList& outline, int pageCount,
                                                      OpenChoice choice) {
    using Status = BookmarkOpenResult::Status;
    BookmarkOpenResult result;
    const std::string revision = fileRevision(path);
    result.base = baseFromOutline(outline, revision);

    // Which book is it?
    const auto source = toPath(path);
    const auto identity = index::NativeFileIdentityProvider{}.inspect(source).identity;
    auto documents = library->documentsAtPath(source);
    if (documents.empty() && QFileInfo{path}.isFile()) {
        if (const auto moved = movedBook(identity); !moved.empty()) {
            library->moveBook(moved, source, identity);
            documents = {moved};
        } else {
            // Any PDF the reader opens is a book: it is remembered by itself,
            // without asking for its folder, so bookmarks work straight away.
            documents = {newDocumentId()};
            library->registerOpenedFile(documents.front(), source, identity);
        }
    }
    if (documents.size() > 1) keepOneRecord(documents, source);
    if (documents.size() != 1) {
        result.status = documents.empty() ? Status::notInLibrary : Status::ambiguous;
        return result;
    }
    result.documentId = documents.front();

    const auto recovery = recoverOutlineSave(*overlay, path, result.documentId, databasePath.parent_path() / "backups");
    if (recovery == SaveRecovery::required || recovery == SaveRecovery::restored) {
        result.snapshot = overlay->load(result.documentId);
        result.status = recovery == SaveRecovery::required ? Status::recoveryRequired : Status::recoveredReopen;
        return result;
    }

    // Is it still that book?
    const bookmarks::SqliteBookmarkOverlay::SourceFacts facts{pdfFileId(path), pageCount};
    bool followPdf = choice == OpenChoice::followPdf;
    if (!followPdf && anotherBook(result.documentId, revision, facts, result.base)) {
        if (choice == OpenChoice::anotherBook) {
            const std::string fresh = newDocumentId();
            library->separateBook(result.documentId, source, fresh, identity);
            result.documentId = fresh;
        } else if (hasLocalWork(result.documentId)) {
            result.status = Status::differentBook;
            result.documentId.clear();
            return result;
        } else {
            followPdf = true; // nothing of the reader's could be lost
        }
    }
    library->noteFileIdentity(result.documentId, source, identity);
    library->recordOpened(result.documentId, QDateTime::currentMSecsSinceEpoch());
    if (!outline.isEmpty() && !result.base) {
        result.status = Status::outlineUnsupported;
        return result;
    }

    // What changed in the PDF's own bookmarks since?
    if (result.base && !result.base->sourceRevision.empty()) {
        result.adoption = overlay->adoptBase(result.documentId, *result.base);
    }
    result.snapshot = overlay->load(result.documentId);
    if (result.adoption == bookmarks::BaseAdoption::needsReconcile && result.snapshot.base) {
        auto merged = bookmarks::reconcile(result.documentId, result.snapshot.nodes, *result.snapshot.base, *result.base);
        const auto embedded = std::ranges::count(result.snapshot.nodes, bookmarks::StorageState::embedded, &bookmarks::BookmarkNode::state);
        // Dropping most of the PDF's bookmarks may be a reading
        // problem, not an edit: wait for the reader's go-ahead.
        const bool large = merged.removedFromPdf > 0 && static_cast<std::ptrdiff_t>(merged.removedFromPdf * 2) > embedded;
        if (!merged.refusal.empty()) {
            result.reconciled.held = "cannotMerge";
        } else if (large && !followPdf) {
            result.reconciled.held = "largeRemoval";
            result.reconciled.removed = static_cast<int>(merged.removedFromPdf);
        } else {
            overlay->commitReconcile(result.documentId, result.snapshot.revision,
                                     {*result.base, std::move(merged.nodes), std::move(merged.removed)});
            result.reconciled = {true, static_cast<int>(merged.added), static_cast<int>(merged.updated),
                                 static_cast<int>(merged.removedFromPdf), static_cast<int>(merged.conflicts), {}};
            result.adoption = bookmarks::BaseAdoption::unchanged;
            result.snapshot = overlay->load(result.documentId);
        }
    }
    overlay->noteSourceFacts(result.documentId, facts);
    result.status = Status::editable;
    return result;
}

void BookmarkService::save(SafeSaveInput input, QObject* receiver, std::function<void(SafeSaveOutcome)> done) {
    QPointer<QObject> target{receiver};
    QPointer<BookmarkService> self{this};
    if (passwordSource_) input.password = passwordSource_(input.path);
    post([request = std::move(input), target, self, callback = std::move(done)](Storage& storage) mutable {
        SafeSaveOutcome outcome;
        try {
            storage.ensureOpen();
            request.backupRoot = storage.databasePath.parent_path() / "backups";
            if (request.comments) {
                request.comments->store = storage.comments.get();
            }
            outcome = saveOutlineSafely(*storage.overlay, request);
            if (outcome.pdfChanged) {
                // The saved PDF is a new file to Windows; the library must still know it.
                const auto source = toPath(request.path);
                storage.library->noteFileIdentity(request.documentId, source, index::NativeFileIdentityProvider{}.inspect(source).identity);
            }
        } catch (const std::exception&) {
            outcome.reason = QStringLiteral("storageError");
            const auto journal = request.backupRoot / request.documentId / "pending-save.json";
            if (QFileInfo::exists(QString::fromStdU16String(journal.u16string()))) {
                // An exception after replacement must not masquerade as an unchanged file.
                outcome.reason = QStringLiteral("recoveryRequired");
                outcome.disposition = SaveDisposition::recoveryRequired;
                outcome.pdfChanged = true; // refresh the reader; its cached bytes may be stale
            }
        }
        request.password.fill(u'\0'); // as far as Qt allows: the copy dies here
        QMetaObject::invokeMethod(
            self.data(),
            [target, reply = std::move(callback), answer = std::move(outcome)]() mutable {
                if (target) reply(std::move(answer));
            },
            Qt::QueuedConnection);
    });
}

void BookmarkService::resolveRecovery(const QString& path, const std::string& documentId, RecoveryChoice choice,
                                      QObject* receiver, std::function<void(QString)> done) {
    QPointer<QObject> target{receiver};
    QPointer<BookmarkService> self{this};
    QString password = passwordSource_ ? passwordSource_(path) : QString{};
    post([path, documentId, choice, password, target, self, callback = std::move(done)](Storage& storage) mutable {
        QString result;
        try {
            storage.ensureOpen();
            result = resolveSaveRecovery(*storage.overlay, path, documentId,
                                         storage.databasePath.parent_path() / "backups", choice, password);
        } catch (const std::exception&) {
            result = QStringLiteral("storageError");
        }
        password.fill(u'\0');
        QMetaObject::invokeMethod(
            self.data(),
            [target, reply = std::move(callback), result]() mutable {
                if (target) reply(result);
            },
            Qt::QueuedConnection);
    });
}

QString BookmarkService::backupFolder(const std::string& documentId) const {
    const auto folder = storage_->databasePath.parent_path() / "backups" / documentId;
    return QString::fromStdU16String(folder.u16string());
}

void BookmarkService::saveCopy(SafeSaveInput input, QString target, QObject* receiver,
                               std::function<void(SafeSaveOutcome)> done) {
    QPointer<QObject> target_{receiver};
    QPointer<BookmarkService> self{this};
    if (passwordSource_) input.password = passwordSource_(input.path);
    post([request = std::move(input), target, target_, self, callback = std::move(done)](Storage&) mutable {
        SafeSaveOutcome outcome;
        try {
            outcome = saveOutlineCopy(request, target);
        } catch (const std::exception&) {
            outcome.reason = QStringLiteral("writeFailed");
        }
        request.password.fill(u'\0');
        QMetaObject::invokeMethod(
            self.data(),
            [target_, reply = std::move(callback), answer = std::move(outcome)]() mutable {
                if (target_) reply(std::move(answer));
            },
            Qt::QueuedConnection);
    });
}

void BookmarkService::write(const std::string& documentId, std::int64_t expectedRevision,
                            bookmarks::OverlayChangeSet change, QObject* receiver,
                            std::function<void(BookmarkWriteResult)> done) {
    QPointer<QObject> target{receiver};
    QPointer<BookmarkService> self{this};
    post([documentId, expectedRevision, changes = std::move(change), target, self,
          callback = std::move(done)](Storage& storage) mutable {
        BookmarkWriteResult result;
        try {
            storage.ensureOpen();
            result.revision = storage.overlay->apply(documentId, expectedRevision, changes);
            result.ok = true;
        } catch (const bookmarks::OverlayRuleViolation& violation) {
            result.reason = violation.reason();
        } catch (const bookmarks::OverlayRevisionConflict&) {
            result.reason = "revisionConflict";
        } catch (const std::exception&) {
            result.reason = "storageError";
        }
        QMetaObject::invokeMethod(
            self.data(),
            [target, reply = std::move(callback), answer = std::move(result)]() mutable {
                if (target) reply(std::move(answer));
            },
            Qt::QueuedConnection);
    });
}

void BookmarkService::reload(const std::string& documentId, QObject* receiver,
                             std::function<void(std::optional<bookmarks::OverlaySnapshot>)> done) {
    QPointer<QObject> target{receiver};
    QPointer<BookmarkService> self{this};
    post([documentId, target, self, callback = std::move(done)](Storage& storage) mutable {
        std::optional<bookmarks::OverlaySnapshot> snapshot;
        try {
            storage.ensureOpen();
            snapshot = storage.overlay->load(documentId);
        } catch (const std::exception&) {
        }
        QMetaObject::invokeMethod(
            self.data(),
            [target, reply = std::move(callback), answer = std::move(snapshot)]() mutable {
                if (target) reply(std::move(answer));
            },
            Qt::QueuedConnection);
    });
}

} // namespace atlas::app
