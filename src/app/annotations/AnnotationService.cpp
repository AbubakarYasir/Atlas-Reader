#include "app/annotations/AnnotationService.h"

#include "app/document/DocumentCapabilityCheck.h"
#include "app/document/FileRevision.h"
#include "app/document/QpdfAnnotationReader.h"
#include "app/index/SqliteLibraryIndex.h"

#include <QMetaObject>
#include <QSemaphore>
#include <QUuid>

#include <algorithm>
#include <exception>
#include <map>
#include <string>
#include <utility>

namespace atlas::app {

using namespace annotations;

struct AnnotationService::Storage final {
    std::filesystem::path databasePath;
    std::unique_ptr<SqliteAnnotationStore> store;

    SqliteAnnotationStore& open() {
        if (!store) {
            // Opening the library index first brings the profile to the current schema.
            index::SqliteLibraryIndex{databasePath};
            store = std::make_unique<SqliteAnnotationStore>(databasePath);
        }
        return *store;
    }
};

namespace {

std::string newId() { return QUuid::createUuid().toString(QUuid::Id128).toStdString(); }

// One damaged row does not take the others along. Returns how many comments are not shown for it.
std::size_t setDamagedAside(SqliteAnnotationStore& store, const std::string& documentId, StoreSnapshot& snapshot) {
    std::vector<std::string> rows = snapshot.damaged;
    std::vector<std::string> versions = snapshot.damagedVersions;
    std::vector<std::string> samePlace;
    for (const auto& rejected : AnnotationEditor{documentId}.load(snapshot.stored).rejected) {
        (rejected.inPdfVersions ? versions : rejected.reason == "duplicateOrder" ? samePlace : rows).push_back(rejected.id);
    }
    if (rows.empty() && versions.empty() && samePlace.empty()) return 0;
    store.setAside(documentId, rows, versions, samePlace);
    snapshot = store.load(documentId);
    return rows.size();
}

AnnotationOpenResult openBook(SqliteAnnotationStore& store, const QString& path, const std::string& documentId,
                              const QString& password) {
    using Status = AnnotationOpenResult::Status;
    AnnotationOpenResult result;
    StoreSnapshot snapshot = store.load(documentId);
    result.setAside = setDamagedAside(store, documentId, snapshot);
    const std::string revision = fileRevision(path);
    if (!revision.empty() && snapshot.source.revision == revision
        && snapshot.source.readerVersion == QpdfAnnotationReader::version) {
        result.stored = std::move(snapshot.stored);
        result.status = Status::ready;
        return result;
    }
    const PdfAnnotations pdf = QpdfAnnotationReader::read(QpdfInspector::locate(), path, password);
    if (!pdf.ok || revision.empty() || fileRevision(path) != revision) { // changed while it was read
        result.error = pdf.ok ? QStringLiteral("changedWhileReading") : pdf.error;
        result.stored = std::move(snapshot.stored);
        result.status = Status::pdfUnread;
        return result;
    }
    ReconcileResult merged = reconcile(snapshot.stored, pdf.annotations, newId, {snapshot.source.pageCount, pdf.pageCount});
    const auto stored = store.replace(documentId, snapshot.stored.revision,
                                      {merged.annotations, merged.pdfVersions, {revision, pdf.fileId, pdf.pageCount, QpdfAnnotationReader::version}, {}});
    result.stored = {std::move(merged.annotations), std::move(merged.pdfVersions), revision, stored};
    result.added = merged.added;
    result.updated = merged.updated;
    result.removed = merged.removed;
    result.returned = merged.returned;
    result.conflicts = merged.conflicts;
    result.left = merged.left;
    result.unplaced = merged.unplaced;
    result.status = Status::ready;
    return result;
}

// Two documents on the same file number their new comments alike. Later ones go on
// top of what is stored, in the order they had.
AnnotationChange onTop(const SqliteAnnotationStore& store, const std::string& documentId, AnnotationChange change) {
    std::map<std::pair<std::uint32_t, decltype(Annotation::order)>, std::string> places;
    std::map<std::uint32_t, decltype(Annotation::order)> highest;
    for (const Annotation& a : store.load(documentId).stored.annotations) {
        places.insert_or_assign({a.page, a.order}, a.id);
        highest[a.page] = std::max(highest[a.page], a.order);
    }
    std::ranges::sort(change.upserts, {}, &Annotation::order);
    for (Annotation& a : change.upserts) {
        const auto [place, free] = places.try_emplace({a.page, a.order}, a.id);
        if (!free && place->second != a.id) a.order = highest[a.page] + 1;
        highest[a.page] = std::max(highest[a.page], a.order);
    }
    return change;
}

AnnotationWriteResult writeChange(SqliteAnnotationStore& store, const std::string& documentId, std::int64_t expected,
                                  const AnnotationChange& change, bool mayMove = true) {
    AnnotationWriteResult result;
    try {
        result.revision = store.apply(documentId, expected, change);
        result.ok = true;
    } catch (const StoreRuleViolation& violation) {
        result.reason = violation.reason();
        if (mayMove && result.reason == "duplicateOrder")
            return writeChange(store, documentId, expected, onTop(store, documentId, change), false);
    } catch (const StoreRevisionConflict&) {
        result.reason = "revisionConflict";
        result.revision = store.load(documentId).stored.revision;
    } catch (const std::exception&) {
        result.reason = "storageError";
    }
    return result;
}

} // namespace

AnnotationService::AnnotationService(std::filesystem::path databasePath, QObject* parent)
    : QObject(parent), storage_(std::make_shared<Storage>()) {
    storage_->databasePath = std::move(databasePath);
    thread_.setObjectName(QStringLiteral("atlas-annotations"));
    worker_ = new QObject;
    worker_->moveToThread(&thread_);
    connect(&thread_, &QThread::finished, worker_, &QObject::deleteLater);
    thread_.start();
}

AnnotationService::~AnnotationService() {
    post([](Storage& storage) { storage.store.reset(); }); // after every queued write
    thread_.requestInterruption(); // a PDF still being read is read at the next opening
    waitForIdle();
    thread_.quit();
    thread_.wait();
}

void AnnotationService::post(std::function<void(Storage&)> job) {
    QMetaObject::invokeMethod(
        worker_, [shared = storage_, task = std::move(job)] { task(*shared); }, Qt::QueuedConnection);
}

void AnnotationService::waitForIdle() {
    QSemaphore done;
    post([&done](Storage&) { done.release(); });
    done.acquire();
}

// Called on the worker. The destructor waits for the worker, so `this` is alive.
template <typename Result>
void AnnotationService::answer(const QPointer<QObject>& receiver, std::function<void(Result)> done, Result result) {
    QMetaObject::invokeMethod(
        this,
        [receiver, reply = std::move(done), value = std::move(result)]() mutable {
            if (receiver) reply(std::move(value));
        },
        Qt::QueuedConnection);
}

void AnnotationService::open(const QString& path, const std::string& documentId, QObject* receiver,
                             std::function<void(AnnotationOpenResult)> done) {
    QString password = passwordSource_ ? passwordSource_(path) : QString{};
    post([this, path, documentId, password, target = QPointer<QObject>{receiver},
          callback = std::move(done)](Storage& storage) mutable {
        AnnotationOpenResult result;
        try {
            result = openBook(storage.open(), path, documentId, password);
        } catch (const std::exception&) {
            result = {};
        }
        password.fill(u'\0');
        answer<AnnotationOpenResult>(target, std::move(callback), std::move(result));
    });
}

void AnnotationService::write(const std::string& documentId, std::int64_t expectedRevision, AnnotationChange change,
                              QObject* receiver, std::function<void(AnnotationWriteResult)> done) {
    post([this, documentId, expectedRevision, change = std::move(change), target = QPointer<QObject>{receiver},
          callback = std::move(done)](Storage& storage) mutable {
        AnnotationWriteResult result;
        try {
            result = writeChange(storage.open(), documentId, expectedRevision, change);
        } catch (const std::exception&) {
            result.reason = "storageError";
        }
        answer<AnnotationWriteResult>(target, std::move(callback), std::move(result));
    });
}

void AnnotationService::flush(const std::string& documentId, std::int64_t revision, AnnotationChange change) {
    post([documentId, revision, change = std::move(change)](Storage& storage) {
        try {
            auto& store = storage.open();
            auto last = writeChange(store, documentId, revision, change);
            if (last.reason == "revisionConflict") last = writeChange(store, documentId, last.revision, change);
            if (!last.ok) qWarning("Atlas: the last comments of a closed book were not stored: %s", last.reason.c_str());
        } catch (const std::exception&) {
            qWarning("Atlas: the last comments of a closed book were not stored.");
        }
    });
}

void AnnotationService::resolve(const std::string& documentId, std::vector<std::string> ids, ConflictChoice choice,
                                QObject* receiver, std::function<void(AnnotationOpenResult)> done) {
    post([this, documentId, ids = std::move(ids), choice, target = QPointer<QObject>{receiver},
          callback = std::move(done)](Storage& storage) mutable {
        AnnotationOpenResult result;
        try {
            auto& store = storage.open();
            StoreSnapshot snapshot = store.load(documentId);
            std::vector<std::string> dropped;
            bool any = false;
            StoredAnnotations now = snapshot.stored;
            for (const std::string& id : ids) {
                auto settled = resolveConflict(now, id, choice);
                if (!settled.ok) continue;
                any = true;
                now = std::move(settled.stored);
                if (settled.dropped) dropped.push_back(id);
            }
            if (any)
                store.replace(documentId, snapshot.stored.revision,
                              {std::move(now.annotations), std::move(now.pdfVersions), snapshot.source, std::move(dropped)});
            result.stored = store.load(documentId).stored;
            result.status = AnnotationOpenResult::Status::ready;
        } catch (const std::exception&) {
            result = {};
        }
        answer<AnnotationOpenResult>(target, std::move(callback), std::move(result));
    });
}

} // namespace atlas::app
