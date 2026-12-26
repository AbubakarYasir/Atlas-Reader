#pragma once

// N6.3: the one place that touches annotation storage. Its worker thread owns the
// store and reads PDFs with qpdf; every request runs there in order and answers on
// the thread that owns the service (the UI thread). Drawing never waits for it.

#include "app/annotations/SqliteAnnotationStore.h"
#include "core/annotations/AnnotationReconcile.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QThread>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

namespace atlas::app {

struct AnnotationOpenResult final {
    enum class Status : std::uint8_t {
        ready,             // everything is known and may be edited
        pdfUnread,         // the PDF's own annotations could not be read; Atlas's are here
        storageError,      // the profile could not be read: nothing may be edited
    };
    Status status{Status::storageError};
    QString error; // stable reason with pdfUnread
    annotations::StoredAnnotations stored;
    std::size_t added{}, updated{}, removed{}, returned{}, conflicts{}, left{}, unplaced{}; // since the last reading (ReconcileResult)
    std::size_t setAside{}; // damaged ones that are not shown
};

struct AnnotationWriteResult final {
    bool ok{false};
    std::int64_t revision{};
    std::string reason; // rule name, "revisionConflict" or "storageError"
};

class AnnotationService final : public QObject {
    Q_OBJECT

public:
    explicit AnnotationService(std::filesystem::path databasePath, QObject* parent = nullptr);
    ~AnnotationService() override;
    AnnotationService(const AnnotationService&) = delete;
    AnnotationService& operator=(const AnnotationService&) = delete;

    // Each callback runs on this object's thread, and only while `receiver` exists.
    // Reads the PDF only when it changed since the last time. BookmarkService::open
    // has already settled which book the file is.
    void open(const QString& path, const std::string& documentId, QObject* receiver,
              std::function<void(AnnotationOpenResult)> done);
    void write(const std::string& documentId, std::int64_t expectedRevision, annotations::AnnotationChange change,
               QObject* receiver, std::function<void(AnnotationWriteResult)> done);
    // The last write of a closing book: nobody waits for the answer. One earlier
    // write may still be on its way, so the store may be one revision further.
    void flush(const std::string& documentId, std::int64_t revision, annotations::AnnotationChange change);
    void resolve(const std::string& documentId, std::vector<std::string> ids, annotations::ConflictChoice choice,
                 QObject* receiver, std::function<void(AnnotationOpenResult)> done);

    [[nodiscard]] QString passwordFor(const QString& path) const { return passwordSource_ ? passwordSource_(path) : QString{}; }
    void setPasswordSource(std::function<QString(const QString& path)> source) { passwordSource_ = std::move(source); }
    void waitForIdle(); // until every queued request has finished (tests and shutdown)

private:
    struct Storage;
    void post(std::function<void(Storage&)> job);
    template <typename Result>
    void answer(const QPointer<QObject>& receiver, std::function<void(Result)> done, Result result);

    QThread thread_;
    QObject* worker_{}; // lives on thread_
    std::function<QString(const QString& path)> passwordSource_;
    std::shared_ptr<Storage> storage_;
};

} // namespace atlas::app
