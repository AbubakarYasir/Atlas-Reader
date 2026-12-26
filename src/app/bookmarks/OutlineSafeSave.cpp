#include "app/bookmarks/OutlineSafeSave.h"

#include "app/bookmarks/BookmarkService.h"
#include "app/document/DocumentCapabilityCheck.h"
#include "app/document/QpdfAnnotationReader.h"
#include "app/document/QpdfAnnotationWriter.h"
#include "app/document/QpdfOutlineWriter.h"
#include "app/reader/DocumentTextWorker.h"
#include "app/storage/ReplaceFile.h"
#include "core/annotations/AnnotationReconcile.h"
#include "core/document/CapabilityPolicy.h"
#include "core/bookmarks/LocationEnvelope.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPdfDocument>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QLockFile>
#include <QUuid>

#include <algorithm>
#include <limits>
#include <memory>
#include <unordered_map>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace atlas::app {
namespace {

using namespace atlas::bookmarks;

QString utf8(const std::string& text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

QByteArray sha256(const QString& path) {
    QFile file{path};
    if (!file.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash{QCryptographicHash::Sha256};
    if (!hash.addData(&file)) return {};
    return hash.result();
}

QString qpath(const std::filesystem::path& path) {
    const auto text = path.u16string();
    return QString::fromUtf16(text.data(), static_cast<qsizetype>(text.size()));
}

// Keys the plan's items get in the written PDF ("0", "0/1", …), depth first.
std::vector<std::string> plannedKeys(const SavePlan& plan) {
    std::vector<std::string> keys;
    std::vector<int> childCount(plan.items.size(), 0);
    int topCount = 0;
    for (const auto& item : plan.items) {
        const int position = item.parent >= 0 ? childCount[static_cast<std::size_t>(item.parent)]++ : topCount++;
        keys.push_back(item.parent >= 0 ? keys[static_cast<std::size_t>(item.parent)] + "/" + std::to_string(position)
                                        : std::to_string(position));
    }
    return keys;
}

// The outline Qt PDF reads from `path` (independent of the qpdf writer).
std::optional<QVariantList> reopen(const QString& path, const QString& password) {
    QPdfDocument document;
    if (!password.isEmpty()) document.setPassword(password);
    document.load(path);
    if (document.status() != QPdfDocument::Status::Ready) return std::nullopt;
    QFile source{path};
    if (!source.open(QIODevice::ReadOnly)) return std::nullopt;
    return readOutline(document, source.readAll(), password, nullptr, path);
}

bool sameAsPlan(const QVariantList& outline, const SavePlan& plan, const std::vector<std::string>& keys) {
    if (outline.size() != static_cast<qsizetype>(plan.items.size())) return false;
    for (qsizetype i = 0; i < outline.size(); ++i) {
        const QVariantMap entry = outline.at(i).toMap();
        const auto& item = plan.items[static_cast<std::size_t>(i)];
        if (entry.value(QStringLiteral("key")).toString() != utf8(keys[static_cast<std::size_t>(i)]) ||
            entry.value(QStringLiteral("title")).toString() != utf8(item.title))
            return false;
        if (TitleLook{entry.value(QStringLiteral("color")).toUInt(), entry.value(QStringLiteral("bold")).toBool(), entry.value(QStringLiteral("italic")).toBool()} != item.look)
            return false;
        if (const auto uri = uriOf(item.location); uri && entry.value(QStringLiteral("action")).toMap().value(QStringLiteral("target")).toString() != utf8(*uri))
            return false;
        if (const auto place = placeOf(item.location); place && entry.value(QStringLiteral("page")).toInt() != static_cast<int>(place->pageIndex))
            return false;
    }
    return true;
}

// A recovery copy of the original in the profile; the newest three are kept.
QString backup(const QString& source, const std::filesystem::path& root, const std::string& documentId,
               const QByteArray& expectedHash) {
    const QString folder = qpath(root / documentId);
    if (!QDir{}.mkpath(folder)) return {};
    const QString name = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")) +
                         QStringLiteral(".pdf");
    const QString copy = QDir{folder}.filePath(name);
    if (!QFile::copy(source, copy) || sha256(copy) != expectedHash || !flushToDisk(copy)) {
        QFile::remove(copy);
        return {};
    }
    // Pending recovery owns its backup. Retention runs only after success.
    return copy;
}

struct TempFile final {
    QString path;
    ~TempFile() {
        if (!path.isEmpty()) QFile::remove(path);
    }
};

// A name beside `target` for the file being written. It does not end in .pdf, so no
// program takes it for a book. What an ended Atlas left here for this book goes first.
QString nameForWriting(const QFileInfo& target) {
    const QString start = u'.' + target.completeBaseName();
    static const QRegularExpression ours{QStringLiteral("^\\.atlas-(save|copy)-[0-9a-f]{8}\\.(pdf|tmp)(\\.flat\\.(pdf|tmp))?$")};
    const QDir folder{target.absolutePath()};
    const auto old = QDateTime::currentDateTime().addSecs(-3600); // another Atlas may be writing now
    for (const auto& file : folder.entryInfoList(QDir::Files | QDir::Hidden)) {
        if (file.fileName().startsWith(start) && ours.match(file.fileName().mid(start.size())).hasMatch() && file.lastModified() < old)
            QFile::remove(file.filePath());
    }
    return folder.filePath(QStringLiteral("%1.atlas-save-%2.tmp").arg(start).arg(QRandomGenerator::global()->generate(), 8, 16, QLatin1Char('0')));
}

// A file being written beside the reader's book. Its name is noted in the profile, so that
// when Atlas is ended in the middle the next opening of the book takes away that very file.
class WritingFile final {
public:
    WritingFile(const QFileInfo& target, const QString& notes) : path{nameForWriting(target)} {
        if (notes.isEmpty()) return;
        const QString note = QDir{notes}.filePath(QStringLiteral("writing-") + QUuid::createUuid().toString(QUuid::Id128));
        lock_ = std::make_unique<QLockFile>(note + QStringLiteral(".lock")); // held as long as this Atlas is there
        if (!lock_->tryLock(0)) return;
        note_ = note + QStringLiteral(".txt");
        QSaveFile file{note_};
        if (file.open(QIODevice::WriteOnly)) {
            file.write(path.toUtf8());
            file.commit();
        }
    }
    WritingFile(const WritingFile&) = delete;
    WritingFile& operator=(const WritingFile&) = delete;
    ~WritingFile() {
        if (!path.isEmpty()) QFile::remove(path);
        if (!note_.isEmpty()) QFile::remove(note_);
    }

    QString path; // empty once it is the book

private:
    std::unique_ptr<QLockFile> lock_;
    QString note_;
};

void dropUnfinished(const QString& notes) {
    static const QRegularExpression ours{QStringLiteral("^\\..*\\.atlas-save-[0-9a-f]{8}\\.tmp$"), QRegularExpression::DotMatchesEverythingOption};
    for (const auto& note : QDir{notes}.entryInfoList({QStringLiteral("writing-*.txt")}, QDir::Files)) {
        QLockFile lock{QDir{notes}.filePath(note.completeBaseName() + QStringLiteral(".lock"))};
        if (!lock.tryLock(0)) continue; // it is being written now
        QFile file{note.filePath()};
        if (!file.open(QIODevice::ReadOnly) || note.size() > 65536) continue;
        const QString path = QString::fromUtf8(file.readAll());
        file.close();
        if (ours.match(QFileInfo{path}.fileName()).hasMatch()) {
            QFile::remove(path + QStringLiteral(".flat.tmp"));
            QFile::remove(path);
            if (QFileInfo::exists(path)) continue; // in use, or the drive is read-only: next time
        }
        QFile::remove(note.filePath());
    }
}

// Writes the bookmarks and comments into `target` and proves the result by reading
// it back. Empty, or the reason; `written` is every comment the new file has.
QString writeChecked(const SafeSaveInput& input, const BaseSnapshot& base, const QString& qpdf, const QString& target,
                     const std::function<bool(std::string_view)>& step, SafeSaveOutcome& out, PdfAnnotations& written) {
    PdfSourceOutline before = QpdfOutlineWriter::read(qpdf, input.path, input.password);
    if (!before.ok) return QStringLiteral("outlineMismatch");
    int next = before.maxObjectId + 1;
    QString reason;
    QJsonObject objects;
    if (out.plan.hasChanges()) {
        const auto outline = QpdfOutlineWriter::buildObjects(before, base, out.plan, next, &reason);
        if (!outline) return reason == QStringLiteral("unreadableLocation") ? reason : QStringLiteral("outlineMismatch");
        objects = *outline;
    }
    const PdfAnnotations reading = QpdfAnnotationReader::parse(before.json);
    AnnotationSavePlan comments;
    if (input.comments) {
        if (!reading.ok) return QStringLiteral("annotationMismatch");
        comments = QpdfAnnotationWriter::plan(before, reading, input.comments->work);
        if (!comments.refusal.isEmpty()) return comments.refusal;
        const QJsonObject more = QpdfAnnotationWriter::objects(before, reading, comments, next);
        for (auto it = more.begin(); it != more.end(); ++it) objects.insert(it.key(), it.value());
        before.preservation = QpdfOutlineWriter::preservationOf(before, QpdfAnnotationWriter::maskBefore(comments));
        out.commentsAdded = comments.added;
        out.commentsChanged = comments.changed;
        out.commentsRemoved = comments.removed;
    }
    const QString failed = QpdfOutlineWriter::write(qpdf, input.path, input.password,
                                                    QpdfOutlineWriter::updateDocument(before, objects), target);
    if (!failed.isEmpty() || !step("write"))
        return failed == QStringLiteral("validation") ? failed : QStringLiteral("writeFailed");
    PdfSourceOutline after = QpdfOutlineWriter::read(qpdf, target, input.password);
    if (after.ok && input.comments)
        after.preservation = QpdfOutlineWriter::preservationOf(after, QpdfAnnotationWriter::maskAfter(comments));
    const QString verdict = QpdfOutlineWriter::verify(before, after, out.plan);
    if (!verdict.isEmpty() || !step("verify")) return verdict.isEmpty() ? QStringLiteral("validation") : verdict;
    written = QpdfAnnotationReader::parse(after.json);
    if (input.comments) {
        if (const QString wrong = QpdfAnnotationWriter::annotationsDiffer(comments, reading, written); !wrong.isEmpty()) {
            qWarning("Atlas: the saved comments differ (%s)", qPrintable(wrong));
            return QStringLiteral("annotationsDiffer");
        }
    }
    return {};
}

// Turns the comments of `target` into part of its pages, through a second file.
QString flattenChecked(const SafeSaveInput& input, const QString& qpdf, const QString& target, SafeSaveOutcome& out) {
    PdfSourceOutline before = QpdfOutlineWriter::read(qpdf, target, input.password);
    const PdfAnnotations reading = QpdfAnnotationReader::parse(before.json);
    if (!before.ok || !reading.ok) return QStringLiteral("annotationMismatch");
    int next = before.maxObjectId + 1;
    const auto flat = QpdfAnnotationWriter::flatten(before, reading, next);
    out.commentsFlattened = flat.count;
    if (flat.count == 0) return QStringLiteral("nothingToFlatten");
    TempFile second{target + QStringLiteral(".flat.tmp")};
    const QString failed = QpdfOutlineWriter::write(qpdf, target, input.password,
                                                    QpdfOutlineWriter::updateDocument(before, flat.objects), second.path);
    if (!failed.isEmpty()) return failed == QStringLiteral("validation") ? failed : QStringLiteral("writeFailed");
    PdfSourceOutline after = QpdfOutlineWriter::read(qpdf, second.path, input.password);
    if (!after.ok) return QStringLiteral("validation");
    before.preservation = QpdfOutlineWriter::preservationOf(before, flat.before);
    after.preservation = QpdfOutlineWriter::preservationOf(after, flat.after);
    if (const QString verdict = QpdfOutlineWriter::verify(before, after, out.plan); !verdict.isEmpty()) return verdict;
    if (!replaceFile(target, second.path)) return QStringLiteral("writeFailed");
    second.path.clear();
    return {};
}

} // namespace

SaveRecovery recoverOutlineSave(SqliteBookmarkOverlay& store, const QString& path,
                               const std::string& documentId, const std::filesystem::path& backupRoot) {
    const QString folder = qpath(backupRoot / documentId);
    const QString journal = QDir{folder}.filePath(QStringLiteral("pending-save.json"));
    dropUnfinished(folder);
    if (!QFileInfo::exists(journal)) return SaveRecovery::none;
    QLockFile lock{QDir{folder}.filePath(QStringLiteral("save.lock"))};
    if (!lock.tryLock(0)) return SaveRecovery::required;
    QFile file{journal};
    if (!file.open(QIODevice::ReadOnly) || file.size() > 16384) return SaveRecovery::required;
    const auto record = QJsonDocument::fromJson(file.readAll()).object();
    file.close();
    // The book may have been moved since: its record and the fingerprints say which file this is, not the path.
    if (record.value("schema").toInt() != 1 || record.value("document").toString() != utf8(documentId)) return SaveRecovery::required;
    const QByteArray original = QByteArray::fromHex(record.value("original").toString().toLatin1());
    const QByteArray replacement = QByteArray::fromHex(record.value("replacement").toString().toLatin1());
    if (original.size() != 32) return SaveRecovery::required;
    // A save interrupted before its replacement was hashed (e.g. the drive was
    // unplugged) has no replacement fingerprint; the original can still be proven.
    const bool knownReplacement = replacement.size() == 32;
    if (!replacement.isEmpty() && !knownReplacement) return SaveRecovery::required;
    bool validRevision = false;
    const auto revision = record.value("revision").toString().toLongLong(&validRevision);
    if (!validRevision || revision < 0 || revision == std::numeric_limits<qint64>::max()) return SaveRecovery::required;
    const auto snapshot = store.load(documentId);
    const QByteArray current = sha256(path);
    if (knownReplacement && current == replacement && snapshot.revision == revision + 1 && snapshot.base &&
        snapshot.base->sourceRevision == fileRevision(path)) {
        return QFile::remove(journal) ? SaveRecovery::completed : SaveRecovery::required;
    }
    if (snapshot.revision != revision) return SaveRecovery::required;
    if (current == original)
        return QFile::remove(journal) ? SaveRecovery::completed : SaveRecovery::required;
    if (!knownReplacement || current != replacement) return SaveRecovery::required; // preserve external edits
    const QString name = record.value("backup").toString();
    if (name.isEmpty() || QFileInfo{name}.fileName() != name) return SaveRecovery::required;
    const QString source = QDir{folder}.filePath(name);
    if (sha256(source) != original) return SaveRecovery::required;
    WritingFile restored{QFileInfo{path}, folder};
    if (!QFile::copy(source, restored.path) || sha256(restored.path) != original ||
        sha256(path) != replacement || !replaceFile(path, restored.path) || sha256(path) != original)
        return SaveRecovery::required;
    restored.path.clear();
    return QFile::remove(journal) ? SaveRecovery::restored : SaveRecovery::required;
}

QString resolveSaveRecovery(SqliteBookmarkOverlay& store, const QString& path, const std::string& documentId,
                            const std::filesystem::path& backupRoot, RecoveryChoice choice, const QString& password) {
    const QString folder = qpath(backupRoot / documentId);
    const QString journal = QDir{folder}.filePath(QStringLiteral("pending-save.json"));
    if (!QFileInfo::exists(journal)) return QStringLiteral("noJournal");
    QLockFile lock{QDir{folder}.filePath(QStringLiteral("save.lock"))};
    if (!lock.tryLock(0)) return QStringLiteral("busy");
    const auto settle = [&journal, &folder](const char* outcome) {
        const QString resolved = QDir{folder}.filePath(
            QStringLiteral("resolved-") +
            QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")) + QStringLiteral(".json"));
        return QFile::rename(journal, resolved) ? QString::fromLatin1(outcome) : QStringLiteral("replaceFailed");
    };
    if (choice == RecoveryChoice::keepCurrent) {
        lock.unlock();
        return keepCurrentAfterRecovery(path, password, documentId, backupRoot)
            ? QStringLiteral("kept") : QStringLiteral("copyFailed");
    }

    QFile file{journal};
    if (!file.open(QIODevice::ReadOnly) || file.size() > 16384) return QStringLiteral("backupMissing");
    const auto record = QJsonDocument::fromJson(file.readAll()).object();
    file.close();
    const QByteArray original = QByteArray::fromHex(record.value("original").toString().toLatin1());
    const QString name = record.value("backup").toString();
    bool validRevision = false;
    const auto revision = record.value("revision").toString().toLongLong(&validRevision);
    if (record.value("schema").toInt() != 1 ||
        record.value("document").toString() != utf8(documentId) || original.size() != 32 || name.isEmpty() ||
        QFileInfo{name}.fileName() != name)
        return QStringLiteral("backupMissing");
    const QString source = QDir{folder}.filePath(name);
    if (sha256(source) != original || !reopen(source, password)) return QStringLiteral("backupMissing");
    if (!validRevision || store.load(documentId).revision != revision) return QStringLiteral("notSafe");
    const QByteArray current = sha256(path);
    if (current == original) return settle("restored"); // already the original
    // Keep what is there now before replacing it.
    const QDir archive{QDir{folder}.filePath(QStringLiteral("restored-") + QUuid::createUuid().toString(QUuid::Id128))};
    if (current.isEmpty() || !QDir{}.mkpath(archive.path()) ||
        !QFile::copy(path, archive.filePath(QStringLiteral("displaced-current.pdf"))) ||
        sha256(archive.filePath(QStringLiteral("displaced-current.pdf"))) != current ||
        !QFile::copy(source, archive.filePath(QStringLiteral("before-save.pdf"))) ||
        sha256(archive.filePath(QStringLiteral("before-save.pdf"))) != original ||
        !QFile::copy(journal, archive.filePath(QStringLiteral("resolution-source.json")))) return QStringLiteral("copyFailed");
    WritingFile restored{QFileInfo{path}, folder};
    if (!QFile::copy(source, restored.path) || sha256(restored.path) != original) return QStringLiteral("copyFailed");
    if (sha256(path) != current || !replaceFile(path, restored.path) || sha256(path) != original)
        return QStringLiteral("replaceFailed");
    restored.path.clear();
    return settle("restored");
}

bool keepCurrentAfterRecovery(const QString& path, const QString& password,
                              const std::string& documentId, const std::filesystem::path& backupRoot,
                              const SafeSaveFault& fault) {
    const QDir folder{qpath(backupRoot / documentId)};
    QLockFile lock{folder.filePath(QStringLiteral("save.lock"))};
    if (!lock.tryLock(0)) return false;
    QFile journal{folder.filePath(QStringLiteral("pending-save.json"))};
    if (!journal.open(QIODevice::ReadOnly) || journal.size() > 16384) return false;
    const QByteArray bytes = journal.readAll();
    const auto record = QJsonDocument::fromJson(bytes).object();
    journal.close();
    const QString name = record.value("backup").toString();
    const QByteArray original = QByteArray::fromHex(record.value("original").toString().toLatin1());
    if (record.value("schema").toInt() != 1 || record.value("document").toString() != utf8(documentId) || original.size() != 32 ||
        name.isEmpty() || QFileInfo{name}.fileName() != name)
        return false;
    // A lost or damaged backup can't be put back, but it must not block saving for ever.
    const bool backupIntact = sha256(folder.filePath(name)) == original;
    const QByteArray current = sha256(path);
    if (current.size() != 32 || !reopen(path, password)) return false;
    // Subdirectories are deliberately outside ordinary successful-save retention.
    // A failed attempt also retains its copies for inspection, never deletes them.
    const QDir archive{folder.filePath(QStringLiteral("resolved-") + QUuid::createUuid().toString(QUuid::Id128))};
    if (!QDir{}.mkpath(archive.path())) return false;
    const QString originalCopy = archive.filePath(QStringLiteral("before-save.pdf"));
    const QString currentCopy = archive.filePath(QStringLiteral("kept-current.pdf"));
    if ((backupIntact && (!QFile::copy(folder.filePath(name), originalCopy) || sha256(originalCopy) != original)) ||
        !QFile::copy(path, currentCopy) || sha256(currentCopy) != current) return false;
    QJsonObject resolution = record;
    resolution.insert(QStringLiteral("resolution"), QStringLiteral("owner-kept-current"));
    resolution.insert(QStringLiteral("backupIntact"), backupIntact);
    resolution.insert(QStringLiteral("keptHash"), QString::fromLatin1(current.toHex()));
    QSaveFile receipt{archive.filePath(QStringLiteral("resolution.json"))};
    const QByteArray receiptBytes = QJsonDocument{resolution}.toJson();
    if (!receipt.open(QIODevice::WriteOnly) || receipt.write(receiptBytes) != receiptBytes.size() || !receipt.commit())
        return false;
    if ((fault && !fault("beforeRecoveryResolution")) || sha256(path) != current) return false;
    // Recheck the pending record too: a failed/changed record never clears a hold.
    if (!journal.open(QIODevice::ReadOnly) || journal.readAll() != bytes) return false;
    journal.close();
    return journal.remove();
}

SafeSaveOutcome saveOutlineCopy(const SafeSaveInput& input, const QString& target, const SafeSaveFault& fault) {
    SafeSaveOutcome out;
    const auto fail = [&out](const QString& reason) {
        out.ok = false;
        out.reason = reason;
        return out;
    };
    const auto step = [&fault](std::string_view name) { return !fault || fault(name); };
    std::vector<const BookmarkNode*> inOrder;
    for (const auto& node : input.nodes) inOrder.push_back(&node);
    const BaseSnapshot base = input.base.value_or(BaseSnapshot{fileRevision(input.path), {}});
    out.plan = planOutlineSave(inOrder, base, input.options);
    if (!out.plan.refusal.empty()) return fail(utf8(out.plan.refusal));
    const QFileInfo targetInfo{target};
    std::error_code identityError;
    const bool sameObject = std::filesystem::equivalent(
        std::filesystem::path{target.toStdU16String()}, std::filesystem::path{input.path.toStdU16String()}, identityError);
    if (target.isEmpty() || sameObject || targetInfo.absoluteFilePath() == QFileInfo{input.path}.absoluteFilePath())
        return fail(QStringLiteral("sameFile"));
    const bool targetExisted = targetInfo.exists();
    const QByteArray targetHash = targetExisted ? sha256(target) : QByteArray{};
    if (targetExisted && targetHash.isEmpty()) return fail(QStringLiteral("replaceFailed"));
    const QByteArray sourceHash = sha256(input.path);
    if (sourceHash.isEmpty()) return fail(QStringLiteral("changedOutside"));
    if (input.base && input.base->sourceRevision != fileRevision(input.path)) return fail(QStringLiteral("changedOutside"));
    if (input.comments && !input.comments->work.refusal.empty()) return fail(utf8(input.comments->work.refusal));
    if (input.comments && input.comments->work.sourceRevision != fileRevision(input.path)) return fail(QStringLiteral("changedOutside"));
    const bool commentWork = input.flatten || (input.comments && (!input.comments->work.creations.empty()
                             || !input.comments->work.overrides.empty() || !input.comments->work.deletions.empty()));

    // The PDF's own security decides; the file being read-only, in use, signed
    // or certified does not (the copy is a new file).
    using R = document::CapabilityReason;
    const auto capabilities = checkDocumentCapabilities(input.path, input.password, {});
    for (const auto reason : capabilities.assessment.reasons) {
        switch (reason) {
        case R::fileReadOnly:
        case R::folderReadOnly:
        case R::sharingLocked:
        case R::signatures:
        case R::certified:
            break;
        case R::annotationsNotPermitted:
            if (commentWork) return fail(QStringLiteral("notPermitted"));
            break;
        case R::outlineNotPermitted:
            if (out.plan.hasChanges()) return fail(QStringLiteral("notPermitted"));
            break;
        default:
            return fail(QStringLiteral("notPermitted"));
        }
    }
    const QString qpdf = input.qpdf.isEmpty() ? QpdfInspector::locate() : input.qpdf;
    if (qpdf.isEmpty()) return fail(QStringLiteral("qpdfUnavailable"));
    const QStorageInfo volume{targetInfo.absolutePath()};
    if (!step("space") ||
        (volume.bytesAvailable() >= 0 && volume.bytesAvailable() < 2 * QFileInfo{input.path}.size() + (4 << 20)))
        return fail(QStringLiteral("diskFull"));

    QString notes;
    if (!input.backupRoot.empty()) {
        notes = qpath(input.backupRoot / input.documentId);
        if (!QDir{}.mkpath(notes)) notes.clear();
        else dropUnfinished(notes);
    }
    WritingFile temp{targetInfo, notes};
    {
        QFile probe{temp.path};
        if (!probe.open(QIODevice::WriteOnly)) {
            temp.path.clear();
            return fail(QStringLiteral("folderReadOnly"));
        }
    }
    PdfAnnotations savedComments;
    if (const QString wrong = writeChecked(input, base, qpdf, temp.path, step, out, savedComments); !wrong.isEmpty()) return fail(wrong);
    if (input.flatten) {
        if (const QString wrong = flattenChecked(input, qpdf, temp.path, out); !wrong.isEmpty()) return fail(wrong);
    }
    const auto reread = reopen(temp.path, input.password);
    if (!reread || !sameAsPlan(*reread, out.plan, plannedKeys(out.plan)) || !step("reopen")) return fail(QStringLiteral("reopenDiffers"));
    // Confirmation does not authorize overwriting a destination changed while
    // qpdf was running. Preserve both files if either revision has changed.
    if (!step("beforeCopyReplace") || sha256(input.path) != sourceHash ||
        QFileInfo::exists(target) != targetExisted || (targetExisted && sha256(target) != targetHash))
        return fail(QStringLiteral("changedDuringSave"));
    // Into place under the chosen name (the file dialog already confirmed any overwrite).
    if (QFileInfo::exists(target) ? !replaceFile(target, temp.path)
                                  : !flushToDisk(temp.path) || !QFile::rename(temp.path, target))
        return fail(QStringLiteral("replaceFailed"));
    temp.path.clear();
    out.disposition = SaveDisposition::saved;
    out.ok = true;
    out.sourceRevision = fileRevision(target);
    return out;
}

SafeSaveOutcome saveOutlineSafely(SqliteBookmarkOverlay& store, const SafeSaveInput& input, const SafeSaveFault& fault) {
    SafeSaveOutcome out;
    const auto fail = [&out](const QString& reason) {
        out.ok = false;
        out.reason = reason;
        if (reason == QStringLiteral("recoveryRequired")) out.disposition = SaveDisposition::recoveryRequired;
        return out;
    };
    const auto step = [&fault](std::string_view name) { return !fault || fault(name); };

    const auto recovery = recoverOutlineSave(store, input.path, input.documentId, input.backupRoot);
    if (recovery == SaveRecovery::required) return fail(QStringLiteral("recoveryRequired"));
    if (recovery == SaveRecovery::restored) {
        out.disposition = SaveDisposition::restored;
        return fail(QStringLiteral("replaceUnverified"));
    }
    const QString recoveryFolder = qpath(input.backupRoot / input.documentId);
    if (!QDir{}.mkpath(recoveryFolder)) return fail(QStringLiteral("backupFailed"));
    QLockFile saveLock{QDir{recoveryFolder}.filePath(QStringLiteral("save.lock"))};
    // Held by another save of this book: settle that first. Could not be created
    // at all (full, read-only or missing backup drive): nothing happened yet, so
    // report the backup problem rather than an interrupted save.
    if (!saveLock.tryLock(0))
        return fail(saveLock.error() == QLockFile::LockFailedError ? "recoveryRequired" : "backupFailed");
    const QString journal = QDir{recoveryFolder}.filePath(QStringLiteral("pending-save.json"));
    if (QFileInfo::exists(journal)) return fail(QStringLiteral("recoveryRequired"));

    // 1. Plan.
    std::vector<const BookmarkNode*> inOrder;
    inOrder.reserve(input.nodes.size());
    for (const auto& node : input.nodes) inOrder.push_back(&node);
    const BaseSnapshot base = input.base.value_or(BaseSnapshot{fileRevision(input.path), {}});
    out.plan = planOutlineSave(inOrder, base, input.options);
    if (!out.plan.refusal.empty()) return fail(utf8(out.plan.refusal));
    const bool commentWork = input.comments && (!input.comments->work.creations.empty() || !input.comments->work.overrides.empty()
                                                || !input.comments->work.deletions.empty());
    if (!out.plan.hasChanges() && !commentWork) return fail(QStringLiteral("nothingToSave"));
    if (input.comments && !input.comments->work.refusal.empty()) return fail(utf8(input.comments->work.refusal));

    // 2. Preflight.
    const QFileInfo info{input.path};
    if (!info.exists()) return fail(QStringLiteral("changedOutside"));
    if (input.base && input.base->sourceRevision != fileRevision(input.path)) return fail(QStringLiteral("changedOutside"));
    if (input.comments && input.comments->work.sourceRevision != fileRevision(input.path)) return fail(QStringLiteral("changedOutside"));
    // A PDF's own permissions can allow comments and not bookmarks, or the other way.
    const auto permitted = checkDocumentCapabilities(input.path, input.password, {}).assessment.capabilities;
    if ((out.plan.hasChanges() && !permitted.canEmbedOutline) || (commentWork && !permitted.canEmbedAnnotations))
        return fail(QStringLiteral("notPermitted"));
    const QStorageInfo volume{info.absolutePath()};
    if (!step("space") || (volume.bytesAvailable() >= 0 && volume.bytesAvailable() < 2 * info.size() + (4 << 20)))
        return fail(QStringLiteral("diskFull"));
    const QString qpdf = input.qpdf.isEmpty() ? QpdfInspector::locate() : input.qpdf;
    if (qpdf.isEmpty()) return fail(QStringLiteral("qpdfUnavailable"));
    const QByteArray originalHash = sha256(input.path);
    if (originalHash.isEmpty()) return fail(QStringLiteral("changedOutside"));
    const std::string originalRevision = fileRevision(input.path);

    // 3. Write a temporary file beside the original (same volume, so the
    //    replace is one rename) and check it.
    WritingFile temp{info, recoveryFolder};
    {
        QFile probe{temp.path};
        if (!probe.open(QIODevice::WriteOnly)) {
            temp.path.clear();
            return fail(QStringLiteral("folderReadOnly"));
        }
    }
    PdfAnnotations savedComments;
    if (const QString wrong = writeChecked(input, base, qpdf, temp.path, step, out, savedComments); !wrong.isEmpty()) return fail(wrong);

    // 4. It was checked by qpdf's reading; now reopen it with Qt PDF (independent of the writer).
    const auto keys = plannedKeys(out.plan);
    const auto reread = reopen(temp.path, input.password);
    if (!reread || !sameAsPlan(*reread, out.plan, keys) || !step("reopen")) return fail(QStringLiteral("reopenDiffers"));

    // 5. Recovery backup, then make sure nobody changed the original meanwhile.
    out.backupPath = backup(input.path, input.backupRoot, input.documentId, originalHash);
    if (out.backupPath.isEmpty() || !step("backup")) return fail(QStringLiteral("backupFailed"));
    if (sha256(input.path) != originalHash || fileRevision(input.path) != originalRevision || !step("beforeReplace"))
        return fail(QStringLiteral("changedDuringSave"));

    // 6. Replace in one step and prove the result is the verified file.
    const QByteArray verifiedHash = sha256(temp.path);
    if (verifiedHash.size() != 32 || !step("replacementHash")) return fail(QStringLiteral("validation"));
    // Bookmarks edited since this save was prepared: stop while the PDF is untouched.
    try {
        if (store.load(input.documentId).revision != input.overlayRevision) return fail(QStringLiteral("overlayChanged"));
        if (input.comments && input.comments->store != nullptr
            && input.comments->store->load(input.documentId).stored.revision != input.comments->work.revision)
            return fail(QStringLiteral("overlayChanged"));
    } catch (const std::exception&) {
        return fail(QStringLiteral("validation"));
    }
    QJsonObject record{{"schema", 1}, {"operation", QUuid::createUuid().toString(QUuid::Id128)},
        {"document", utf8(input.documentId)}, {"path", QFileInfo{input.path}.absoluteFilePath()},
        {"original", QString::fromLatin1(originalHash.toHex())},
        {"replacement", QString::fromLatin1(verifiedHash.toHex())},
        {"backup", QFileInfo{out.backupPath}.fileName()},
        {"revision", QString::number(input.overlayRevision)}, {"phase", "prepared"}};
    const auto recordPhase = [&](const QString& phase) {
        record.insert(QStringLiteral("phase"), phase);
        QSaveFile journalFile{journal};
        const QByteArray journalBytes = QJsonDocument{record}.toJson(QJsonDocument::Compact);
        return journalFile.open(QIODevice::WriteOnly) && journalFile.write(journalBytes) == journalBytes.size() &&
               journalFile.commit();
    };
    if (!recordPhase(QStringLiteral("prepared"))) return fail(QStringLiteral("backupFailed"));
    if (!step("journalPrepared")) return fail(QStringLiteral("recoveryRequired"));
    if (sha256(input.path) != originalHash || fileRevision(input.path) != originalRevision)
        return fail(QStringLiteral("recoveryRequired"));
    if (!step("replace") || !replaceFile(input.path, temp.path)) {
        if (sha256(input.path) != originalHash) {
            out.pdfChanged = true;
            return fail(QStringLiteral("recoveryRequired"));
        }
        QFile::remove(journal);
        return fail(QStringLiteral("replaceFailed"));
    }
    temp.path.clear(); // it is the PDF now
    out.pdfChanged = true;
    // Never remove the current PDF before a verified recovery copy is ready.
    // If another writer changed it, preserve that version for explicit recovery.
    const auto restore = [&](const QString& reason) {
        WritingFile recovery{QFileInfo{input.path}, recoveryFolder};
        if (sha256(input.path) != verifiedHash || !step("restore") ||
            !QFile::copy(out.backupPath, recovery.path) || sha256(recovery.path) != originalHash ||
            sha256(input.path) != verifiedHash ||
            !replaceFile(input.path, recovery.path) || sha256(input.path) != originalHash) {
            return fail(QStringLiteral("recoveryRequired"));
        }
        recovery.path.clear();
        if (!step("afterRestore")) return fail(QStringLiteral("recoveryRequired"));
        out.pdfChanged = false;
        out.disposition = SaveDisposition::restored;
        if (!QFile::remove(journal)) return fail(QStringLiteral("recoveryRequired"));
        return fail(reason);
    };
    if (!recordPhase(QStringLiteral("replaced")) || sha256(input.path) != verifiedHash || !step("afterReplace")) {
        return restore(QStringLiteral("replaceUnverified"));
    }

    // 7. Re-read the saved PDF the way Atlas opens books, then commit the overlay.
    out.sourceRevision = fileRevision(input.path);
    const auto finalOutline = reopen(input.path, input.password);
    const auto newBase = finalOutline ? baseFromOutline(*finalOutline, out.sourceRevision) : std::nullopt;
    if (!finalOutline || !newBase || !sameAsPlan(*finalOutline, out.plan, keys) || !step("reindex"))
        return restore(QStringLiteral("replaceUnverified"));
    std::unordered_map<std::string, const BaseNode*> newByKey;
    for (const auto& node : newBase->nodes) newByKey.emplace(node.key, &node);

    SaveCommit commit;
    commit.base = *newBase;
    commit.proof = {true, true, true, true, out.sourceRevision};
    std::unordered_map<std::string, std::size_t> planIndex;
    for (std::size_t i = 0; i < out.plan.items.size(); ++i) planIndex.emplace(out.plan.items[i].nodeId, i);
    std::vector<std::uint32_t> nextPosition(out.plan.items.size() + 1, 0); // [parent + 1]
    for (const auto& node : input.nodes) {
        const auto found = planIndex.find(node.id);
        if (found == planIndex.end()) {
            commit.removed.push_back(node.id); // hidden, removed from the PDF
            continue;
        }
        const auto& item = out.plan.items[found->second];
        const BaseNode* written = newByKey.at(keys[found->second]);
        BookmarkNode next = node;
        next.parentId = item.parent >= 0 ? std::optional<std::string>{out.plan.items[static_cast<std::size_t>(item.parent)].nodeId}
                                         : std::nullopt;
        next.position = nextPosition[static_cast<std::size_t>(item.parent + 1)]++;
        next.baseKey = written->key;
        if (item.hidden) {
            next.state = StorageState::locallyHidden; // still hidden; its local fields stay as they were
        } else {
            next.title = written->title;              // exactly what the PDF now holds
            next.location = written->location;
            next.look = written->look;
            next.state = StorageState::embedded;
        }
        next.conflict.reset();
        commit.nodes.push_back(std::move(next));
    }
    try {
        if (!step("commitOverlay")) return restore(QStringLiteral("replaceUnverified"));
        out.overlayRevision = store.commitSave(input.documentId, input.overlayRevision, commit);
    } catch (const OverlayRevisionConflict&) {
        return restore(QStringLiteral("replaceUnverified"));
    } catch (const std::exception&) {
        return restore(QStringLiteral("replaceUnverified"));
    }
    if (input.comments && input.comments->store != nullptr) {
        // The PDF has them now. Should this fail, opening the book does the same from
        // the file: each comment is found there by the name Atlas gave it.
        try {
            auto& comments = *input.comments->store;
            const auto stored = comments.load(input.documentId);
            auto merged = annotations::reconcile(stored.stored, savedComments.annotations, [] {
                return QUuid::createUuid().toString(QUuid::Id128).toStdString();
            });
            if (step("commitComments"))
                comments.replace(input.documentId, stored.stored.revision,
                                 {std::move(merged.annotations), std::move(merged.pdfVersions),
                                  {out.sourceRevision, savedComments.fileId, savedComments.pageCount}, {}});
        } catch (const std::exception& error) {
            qWarning("Atlas: the comments are saved, but noting it failed: %s", error.what());
        }
    }
    if (!recordPhase(QStringLiteral("committed")) || !step("afterOverlayCommit")) return fail(QStringLiteral("recoveryRequired"));
    if (!QFile::remove(journal)) return fail(QStringLiteral("recoveryRequired"));
    QDir backups{recoveryFolder};
    const auto copies = backups.entryList({QStringLiteral("*.pdf")}, QDir::Files, QDir::Name | QDir::Reversed);
    for (qsizetype i = 3; i < copies.size(); ++i) backups.remove(copies.at(i));
    out.outline = *finalOutline;
    out.disposition = SaveDisposition::saved;
    out.ok = true;
    return out;
}

} // namespace atlas::app
