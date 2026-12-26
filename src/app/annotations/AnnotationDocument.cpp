#include "app/annotations/AnnotationDocument.h"

#include "app/annotations/AnnotationStyle.h"
#include "app/annotations/CommentImport.h"
#include "app/document/DocumentCapabilityCheck.h"
#include "app/document/FileRevision.h"
#include "app/document/QpdfAnnotationReader.h"
#include "core/annotations/ReadingOrder.h"

#include <QClipboard>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMimeData>
#include <QRectF>
#include <QUrl>
#include <QtConcurrentRun>
#include <QDateTime>
#include <QUuid>

#include <algorithm>
#include <cmath>
#include <deque>
#include <iterator>
#include <map>
#include <set>
#include <unordered_map>
#include <utility>

namespace atlas::app {

using namespace annotations;

namespace {

constexpr int retryMs = 5000;
constexpr double duplicateOffsetPoints = 12.0;

std::string newId() { return QUuid::createUuid().toString(QUuid::Id128).toStdString(); }

// What was copied last, in any open book, and how often it was pasted. The system's
// clipboard has `mark` and the words of the comments, so it knows which copy is the newest.
struct Copied final {
    std::vector<Annotation> annotations;
    int pasted{};
    QByteArray mark;
};
Copied& copied() {
    static Copied last;
    return last;
}
const QString markFormat = QStringLiteral("application/x-atlas-comments");

std::string utf8(const QString& text) {
    const QByteArray bytes = text.toUtf8();
    return {bytes.constData(), static_cast<std::size_t>(bytes.size())};
}

QString qs(const std::string& text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

} // namespace

AnnotationDocument::AnnotationDocument(QObject* parent) : QObject(parent) {
    retry_.setSingleShot(true);
    retry_.setInterval(retryMs);
    connect(&retry_, &QTimer::timeout, this, &AnnotationDocument::retryStore);
    connect(this, &AnnotationDocument::changed, this, &AnnotationDocument::selectionInfoChanged);
    connect(this, &AnnotationDocument::selectionChanged, this, &AnnotationDocument::selectionInfoChanged);
    connect(this, &AnnotationDocument::statusChanged, this, &AnnotationDocument::selectionInfoChanged);
}

AnnotationDocument::~AnnotationDocument() { flush(); }

void AnnotationDocument::setService(AnnotationService* service) {
    if (service_ == service) return;
    detach();
    service_ = service;
    emit serviceChanged();
}

int AnnotationDocument::count() const { return static_cast<int>(editor_.all().size()); }

int AnnotationDocument::unsavedCount() const {
    const auto all = editor_.all(true);
    return static_cast<int>(std::count_if(all.begin(), all.end(), [](const Annotation* a) { return a->state != StorageState::embedded; }));
}

int AnnotationDocument::conflictCount() const {
    const auto all = editor_.all();
    return static_cast<int>(std::count_if(all.begin(), all.end(), [](const Annotation* a) { return a->state == StorageState::conflict; }));
}

int AnnotationDocument::leftCount() const {
    const auto all = editor_.all();
    return static_cast<int>(std::count_if(all.begin(), all.end(), [this](const Annotation* a) {
        return a->state == StorageState::conflict && editor_.pdfVersion(a->id) == nullptr;
    }));
}

QStringList AnnotationDocument::selection() const {
    QStringList ids;
    for (const auto& id : selection_) ids << QString::fromStdString(id);
    return ids;
}

void AnnotationDocument::setStatus(const QString& status, const QString& reason) {
    if (status_ == status && statusReason_ == reason) return;
    status_ = status;
    statusReason_ = reason;
    emit statusChanged();
    emit historyChanged();
}

void AnnotationDocument::attach(const QString& path, const QString& documentId) {
    const std::string id = documentId.toStdString();
    if (path == path_ && id == documentId_ && (reopen_ || status_ != QStringLiteral("storageError"))) {
        // Another program may have saved the file while it was open here.
        if (status_ != QStringLiteral("ready") || editor_.sourceRevision() == fileRevision(path)) return;
    }
    detach();
    if (!service_ || id.empty()) return;
    path_ = path;
    documentId_ = id;
    setStatus(QStringLiteral("loading"));
    service_->open(path_, documentId_, this, [this, asked = generation_](AnnotationOpenResult result) {
        if (asked == generation_) opened(std::move(result));
    });
}

void AnnotationDocument::detach() {
    flush();
    ++generation_;
    writing_ = false;
    saveReady_ = {};
    later_.clear();
    afterSave_ = false;
    reopen_ = false;
    storedRevision_.reset();
    retry_.stop();
    const QSet<int> pages = pagesOf([this] {
        std::vector<std::string> ids;
        for (const auto& [id, page] : pageOf_) ids.push_back(id);
        return ids;
    }());
    editor_ = AnnotationEditor{""};
    pageOf_.clear();
    path_.clear();
    documentId_.clear();
    select({});
    notStored_ = false;
    emit storedChanged();
    setStatus(QStringLiteral("none"));
    if (!pages.isEmpty()) emit pagesChanged(pages);
    setProperty("unplacedCount", 0);
    setProperty("damagedCount", 0);
    emit changed();
}

void AnnotationDocument::opened(AnnotationOpenResult result) {
    using Status = AnnotationOpenResult::Status;
    const bool ownSave = std::exchange(afterSave_, false);
    AnnotationEditor editor{documentId_};
    // Until the saved PDF is read, the stored list still calls its comments unsaved.
    const bool unread = result.status == Status::storageError || (ownSave && result.status == Status::pdfUnread);
    if (unread || !editor.load(std::move(result.stored)).ok) {
        if (ownSave) {
            // They are in the PDF now, and its pages show them. Drawing the old list
            // over those pages would show every comment twice.
            QSet<int> pages;
            for (const auto& [id, page] : pageOf_) pages.insert(page);
            editor_ = AnnotationEditor{documentId_};
            pageOf_.clear();
            select({});
            emit pagesChanged(pages);
            emit historyChanged();
            emit changed();
            reopen_ = true;
            retry_.start();
            if (!later_.empty()) setNotStored(true);
        }
        setStatus(QStringLiteral("storageError"), unread ? QString{} : QStringLiteral("damaged"));
        continueSave();
        return;
    }
    reopen_ = false;
    editor.setClock([] { return utf8(QDateTime::currentDateTimeUtc().toString(Qt::ISODate)); });
    QSet<int> pages;
    for (const auto& [id, page] : pageOf_) pages.insert(page);
    editor_ = std::move(editor);
    pageOf_.clear();
    for (const Annotation* a : editor_.all(true)) {
        pageOf_.emplace(a->id, static_cast<int>(a->page));
        pages.insert(static_cast<int>(a->page));
    }
    std::erase_if(selection_, [this](const std::string& id) { return editor_.find(id) == nullptr; });
    switch (result.status) {
    case Status::ready: setStatus(QStringLiteral("ready")); break;
    case Status::pdfUnread: setStatus(QStringLiteral("pdfUnread"), result.error); break;
    case Status::storageError: break;
    }
    emit pagesChanged(pages);
    emit selectionChanged();
    emit historyChanged();
    emit changed();
    if (!ownSave && result.updated + result.removed + result.returned + result.conflicts > 0) {
        emit pdfFollowed(static_cast<int>(result.added), static_cast<int>(result.updated + result.returned),
                         static_cast<int>(result.removed), static_cast<int>(result.conflicts), static_cast<int>(result.left));
    }
    if (result.setAside > 0) setProperty("damagedCount", static_cast<int>(result.setAside));
    if (result.unplaced > 0) setProperty("unplacedCount", static_cast<int>(result.unplaced));
    doLater();
    if (later_.empty() && !editor_.hasUnstored()) setNotStored(false);
    continueSave();
}

QSet<int> AnnotationDocument::pagesOf(const std::vector<std::string>& ids) const {
    QSet<int> pages;
    for (const auto& id : ids) {
        if (const auto found = pageOf_.find(id); found != pageOf_.end()) pages.insert(found->second);
    }
    return pages;
}

bool AnnotationDocument::finish(const EditResult& result) {
    if (!result.ok) {
        if (result.reason != "noChange") emit refused(QString::fromStdString(result.reason));
        return false;
    }
    for (const auto& id : result.ids) {
        if (const Annotation* a = editor_.find(id)) pageOf_.insert_or_assign(id, static_cast<int>(a->page));
    }
    const auto gone = [this](const std::string& id) { return !isHere(id); };
    if (std::erase_if(selection_, gone) > 0) emit selectionChanged();
    emit pagesChanged(pagesOf(result.ids));
    emit historyChanged();
    emit changed();
    store();
    return true;
}

void AnnotationDocument::store() {
    if (writing_ || dragging_ || !service_ || documentId_.empty() || !editor_.hasUnstored()) return;
    AnnotationChange change = editor_.unstored();
    const auto sequence = change.sequence;
    writing_ = true;
    emit storedChanged();
    const auto expected = storedRevision_.value_or(editor_.revision());
    service_->write(documentId_, expected, std::move(change), this,
                    [this, sequence, expected, asked = generation_](const AnnotationWriteResult& result) {
        if (asked != generation_) return;
        writing_ = false;
        if (result.reason == "revisionConflict" && result.revision > expected) {
            // The same file is open under another path. Each comment is stored whole,
            // so these go on top of what the other one wrote.
            storedRevision_ = result.revision;
            store();
            return;
        }
        const bool failed = !result.ok;
        if (result.ok) {
            editor_.confirm(sequence, result.revision);
            storedRevision_.reset();
        }
        if (failed || !editor_.hasUnstored()) setNotStored(failed);
        emit storedChanged();
        if (failed) retry_.start();
        else store(); // what was drawn meanwhile
        continueSave();
    });
}

void AnnotationDocument::setNotStored(bool failed) {
    if (notStored_ == failed) return;
    notStored_ = failed;
    emit storedChanged();
}

void AnnotationDocument::retryStore() {
    if (reopen_) reopenSaved();
    else store();
}

void AnnotationDocument::finishDrawing() {
    emit aboutToSave();
    sendDrafts();
}

void AnnotationDocument::setDraft(const QString& id, const QString& text) {
    if (drafts_.value(id) == text) return;
    if (text.isEmpty()) drafts_.remove(id);
    else drafts_.insert(id, text);
    emit draftChanged(id);
}

void AnnotationDocument::sendDrafts() {
    const auto drafts = std::exchange(drafts_, {});
    for (auto draft = drafts.cbegin(); draft != drafts.cend(); ++draft) {
        reply(draft.key(), *draft);
        emit draftChanged(draft.key());
    }
}

void AnnotationDocument::flush() {
    dragging_ = false;
    if (editor_.isErasing()) editor_.cancelErase();
    for (const auto drafts = std::exchange(drafts_, {}); const auto& [id, words] : drafts.asKeyValueRange()) {
        const Annotation* parent = editable() ? editor_.find(utf8(id)) : nullptr;
        if (parent != nullptr && !words.trimmed().isEmpty()) static_cast<void>(editor_.add(answerTo(*parent, words)));
    }
    if (service_ && !documentId_.empty() && editor_.hasUnstored()) {
        service_->flush(documentId_, editor_.revision(), editor_.unstored());
    }
}

bool AnnotationDocument::allowed() {
    if (isSaving()) emit refused(QStringLiteral("saving"));
    return editable();
}

void AnnotationDocument::joinSteps(double mark) {
    editor_.joinSteps(static_cast<std::uint64_t>(mark));
    emit historyChanged();
}

bool AnnotationDocument::undo() { return allowed() && step(editor_.undo()); }
bool AnnotationDocument::redo() { return allowed() && step(editor_.redo()); }

bool AnnotationDocument::backToPdf() {
    if (!allowed()) return false;
    const EditResult result = editor_.revert();
    if (result.reason == "noChange") return false;
    select({});
    return finish(result);
}

bool AnnotationDocument::step(const EditResult& result) {
    if (!finish(result)) return false;
    if (const QSet<int> pages = pagesOf(result.ids); !pages.isEmpty()) emit stepped(*std::min_element(pages.begin(), pages.end()));
    return true;
}

void AnnotationDocument::setShowAll(bool show) {
    if (showAll_ == show) return;
    showAll_ = show;
    if (!show) select({});
    emit showAllChanged();
}

// What is drawn while comments are hidden would vanish as the pen is lifted.
void AnnotationDocument::showNew() {
    if (showAll_) return;
    setShowAll(true);
    emit shownForNew();
}

QVariantMap AnnotationDocument::selectionInfo() const {
    std::vector<const Annotation*> found;
    for (const auto& id : selection_) {
        if (const Annotation* a = editor_.find(id)) found.push_back(a);
    }
    if (found.empty()) return {};
    const Annotation& first = *found.front();
    const std::string_view shown = shownKindName(first);
    std::set<std::string> units; // a group counts as one
    std::set<std::string> movable;
    for (const Annotation* a : found) {
        const std::string& unit = a->group.empty() ? a->id : a->group;
        units.insert(unit);
        if (!followsWords(a->kind)) movable.insert(unit);
    }
    const auto all = [&found](auto&& test) { return std::all_of(found.begin(), found.end(), [&](const Annotation* a) { return test(*a); }); };
    QVariantMap out = styleOf(first);
    for (const Annotation* a : found) {
        const QVariantMap look = styleOf(*a);
        out.removeIf([&look](const QVariantMap::iterator& key) { return !look.contains(key.key()); });
    }
    out.insert({
        {QStringLiteral("count"), static_cast<int>(found.size())},
        {QStringLiteral("kind"), all([&](const Annotation& a) { return shownKindName(a) == shown; }) ? QString::fromLatin1(shown.data(), static_cast<qsizetype>(shown.size())) : QString{}},
        {QStringLiteral("page"), all([&](const Annotation& a) { return a.page == first.page; }) ? static_cast<int>(first.page) : -1},
        {QStringLiteral("contents"), qs(first.contents)},
        {QStringLiteral("onWords"), all([](const Annotation& a) { return !a.quads.empty(); })},
        {QStringLiteral("markup"), all([](const Annotation& a) { return isTextMarkup(a.kind); })},
        {QStringLiteral("movable"), static_cast<int>(movable.size())},
        {QStringLiteral("units"), static_cast<int>(units.size())},
        {QStringLiteral("grouped"), std::ranges::any_of(found, [](const Annotation* a) { return !a->group.empty(); })},
        {QStringLiteral("locked"), std::ranges::any_of(found, [](const Annotation* a) { return a->locked; })},
        {QStringLiteral("lockable"), canEdit() && all([](const Annotation& a) { return a.state != StorageState::conflict; })},
        {QStringLiteral("removable"), canEdit() && all([](const Annotation& a) { return !a.locked && a.state != StorageState::conflict; })},
        {QStringLiteral("editable"), canEdit() && all([](const Annotation& a) {
             return a.editable && !a.locked && a.kind != Kind::other && a.state != StorageState::conflict;
         })},
    });
    if (all([&first](const Annotation& a) { return a.author == first.author; })) out.insert(QStringLiteral("author"), qs(first.author));
    if (all([&first](const Annotation& a) { return a.review.status == first.review.status; })) out.insert(QStringLiteral("status"), qs(first.review.status));
    out.insert(QStringLiteral("checked"), all([](const Annotation& a) { return a.review.checked; }));
    if (all([&first](const Annotation& a) { return a.subject == first.subject; })) out.insert(QStringLiteral("subject"), qs(first.subject));
    return out;
}

QVariantList AnnotationDocument::repliesTo(const QString& id) const {
    QVariantList out;
    for (const Answer& answer : talkUnder(utf8(id), answersIn(editor_.all()))) {
        QVariantMap about = info(qs(answer.reply->id));
        about.insert(QStringLiteral("depth"), answer.depth);
        out << about;
    }
    return out;
}

QVariantMap AnnotationDocument::info(const QString& id) const {
    const Annotation* a = editor_.find(utf8(id));
    if (a == nullptr) return {};
    const Annotation* first = a;
    for (std::size_t step = 0; !first->replyTo.empty() && step < editor_.size(); ++step) {
        const Annotation* parent = editor_.find(first->replyTo);
        if (parent == nullptr) break;
        first = parent;
    }
    QVariantMap out = styleOf(*a);
    out.insert({
        {QStringLiteral("id"), id},
        {QStringLiteral("kind"), QString::fromLatin1(shownKindName(*a))},
        {QStringLiteral("page"), static_cast<int>(a->page)},
        {QStringLiteral("author"), qs(a->author)},
        {QStringLiteral("subject"), qs(a->subject)},
        {QStringLiteral("status"), qs(a->review.status)},
        {QStringLiteral("statusBy"), qs(a->review.statusBy)},
        {QStringLiteral("checked"), a->review.checked},
        {QStringLiteral("created"), qs(a->created)},
        {QStringLiteral("modified"), qs(a->modified)},
        {QStringLiteral("contents"), qs(a->contents)},
        {QStringLiteral("box"), QRectF{QPointF{a->rect.left, a->rect.top}, QPointF{a->rect.right, a->rect.bottom}}},
        {QStringLiteral("replyTo"), qs(a->replyTo)},
        {QStringLiteral("talk"), qs(first->id)},
        {QStringLiteral("conflict"), a->state == StorageState::conflict},
        {QStringLiteral("left"), a->state == StorageState::conflict && editor_.pdfVersion(a->id) == nullptr},
        {QStringLiteral("locked"), a->locked},
        {QStringLiteral("lockable"), canEdit() && a->state != StorageState::conflict},
        {QStringLiteral("editable"), canEdit() && a->editable && !a->locked && a->kind != Kind::other && a->state != StorageState::conflict},
    });
    return out;
}

bool AnnotationDocument::setContents(const QString& id, const QString& text) {
    if (const Annotation* a = editor_.find(utf8(id)); a != nullptr && isSaving()) {
        return afterSave([this, id, text, before = *a] {
            if (isHere(before.id)) setContents(id, text);
            else if (utf8(text) != before.contents) addWords(before, utf8(text));
        });
    }
    return allowed() && finish(editor_.setContents(utf8(id), utf8(text)));
}

bool AnnotationDocument::setDetails(const QVariantMap& changes, const QString& id) {
    const auto given = [&changes](const QString& name) {
        const auto found = changes.find(name);
        return found == changes.end() ? std::nullopt : std::optional{utf8(found->toString().trimmed())};
    };
    const auto ids = chosenOr(id);
    return !ids.empty() && allowed() && finish(editor_.setDetails(ids, given(QStringLiteral("author")), given(QStringLiteral("subject"))));
}

bool AnnotationDocument::setText(std::vector<TextEdit> edits) {
    if (isSaving()) {
        // Another program may have taken a comment out before the save. Its words are kept as a note.
        std::vector<Annotation> about;
        for (const TextEdit& edit : edits) {
            if (const Annotation* a = editor_.find(edit.id)) about.push_back(*a);
        }
        return afterSave([this, edits, about] {
            auto left = edits;
            std::erase_if(left, [&](const TextEdit& edit) {
                if (isHere(edit.id)) return false;
                const auto before = std::ranges::find(about, edit.id, &Annotation::id);
                if (before != about.end() && before->contents != edit.contents) addWords(*before, edit.contents);
                return true;
            });
            if (!left.empty()) setText(std::move(left));
        });
    }
    return allowed() && finish(editor_.setText(edits));
}

bool AnnotationDocument::setQuads(const std::string& id, std::vector<Quad> quads, const std::optional<Rect>& caret) {
    return allowed() && finish(editor_.setQuads(id, std::move(quads), caret));
}

bool AnnotationDocument::isHere(const std::string& id) const {
    const Annotation* a = editor_.find(id);
    return a != nullptr && a->state != StorageState::locallyHidden;
}

bool AnnotationDocument::afterSave(std::function<void()> edit) {
    if (!isSaving()) return false;
    later_.push_back(std::move(edit));
    emit storedChanged();
    return true;
}

void AnnotationDocument::doLater() {
    if (later_.empty() || !editable()) return; // kept until the comments can be changed again
    for (const auto& edit : std::exchange(later_, {})) edit();
    emit storedChanged();
}

// Other programs place a reply where its parent is.
static Annotation noteAt(const Annotation& where, std::string words) {
    Annotation note;
    note.kind = Kind::note;
    note.page = where.page;
    note.color = where.color;
    const Rect at = bounds(where);
    const double left = std::clamp(at.left, 0.0, 0.96);
    const double top = std::clamp(at.top, 0.0, 0.96);
    note.rect = {left, top, left + 0.03, top + 0.03};
    note.contents = std::move(words);
    return note;
}

void AnnotationDocument::addWords(const Annotation& where, std::string words) {
    if (!words.empty()) static_cast<void>(add(noteAt(where, std::move(words))));
}

Annotation AnnotationDocument::answerTo(const Annotation& parent, const QString& text) const {
    Annotation answer = noteAt(parent, utf8(text));
    answer.replyTo = parent.id;
    answer.id = newId();
    answer.author = utf8(author_);
    return answer;
}

QString AnnotationDocument::reply(const QString& id, const QString& text) {
    const Annotation* parent = editor_.find(utf8(id));
    if (parent != nullptr && afterSave([this, id, text, about = *parent] {
            if (isHere(about.id)) reply(id, text);
            else addWords(about, utf8(text));
        })) return {};
    if (parent == nullptr || text.trimmed().isEmpty()) return {};
    return qs(add(answerTo(*parent, text)));
}

bool AnnotationDocument::remove(const QString& id) {
    const std::string ids[] = {utf8(id)};
    return allowed() && finish(editor_.remove(ids));
}

void AnnotationDocument::select(std::vector<std::string> chosen) {
    std::vector<std::string> ids; // with the rest of each group, the one asked for last
    std::unordered_set<std::string> known;
    for (std::string& id : chosen) {
        if (known.contains(id)) continue;
        for (std::string& other : editor_.groupOf(id)) if (other != id && known.insert(other).second) ids.push_back(std::move(other));
        known.insert(id);
        ids.push_back(std::move(id));
    }
    if (ids == selection_) return;
    QSet<int> pages = pagesOf(selection_);
    selection_ = std::move(ids);
    pages.unite(pagesOf(selection_));
    emit selectionChanged();
    emit pagesChanged(pages);
}

std::string AnnotationDocument::add(Annotation annotation) {
    if (!editable()) {
        emit refused(status_);
        return {};
    }
    annotation.id = newId();
    annotation.author = utf8(author_);
    std::string id = annotation.id;
    if (!finish(editor_.add(std::move(annotation)))) return {};
    showNew();
    return id;
}

QStringList AnnotationDocument::idsWithText() const {
    QStringList ids;
    for (const Annotation* a : editor_.all()) {
        if (!a->contents.empty() && a->replyTo.empty() && !a->hiddenInPdf && a->kind != Kind::freeText) ids << qs(a->id);
    }
    return ids;
}

QString AnnotationDocument::firstEditable() const {
    for (const Annotation* a : editor_.all()) {
        if (a->editable && a->replyTo.empty() && !a->hiddenInPdf) return qs(a->id);
    }
    return {};
}

std::vector<std::string> AnnotationDocument::addAll(std::vector<Annotation> annotations) {
    if (annotations.empty()) return {};
    if (!editable()) {
        emit refused(status_);
        return {};
    }
    std::vector<std::string> ids;
    for (Annotation& a : annotations) {
        a.id = newId();
        a.author = utf8(author_);
        ids.push_back(a.id);
    }
    if (!finish(editor_.paste(std::move(annotations), 0, 0))) return {};
    showNew();
    return ids;
}

bool AnnotationDocument::removeSelected() { return !selection_.empty() && allowed() && finish(editor_.remove(selection_)); }

bool AnnotationDocument::duplicateSelected() {
    if (selection_.empty() || !allowed()) return false;
    std::vector<std::string> ids(selection_.size());
    std::generate(ids.begin(), ids.end(), newId);
    // About 12 points down and right on a usual page, like Foxit's own copies.
    const EditResult result = editor_.duplicate(selection_, ids, duplicateOffsetPoints / 612.0, duplicateOffsetPoints / 792.0);
    if (!finish(result)) return false;
    select(std::move(ids));
    return true;
}

bool AnnotationDocument::copySelected() {
    std::vector<Annotation> list;
    for (const auto& id : selection_) {
        const Annotation* a = editor_.find(id);
        if (a != nullptr && a->kind != Kind::other) list.push_back(*a);
    }
    if (list.empty()) return false;
    std::sort(list.begin(), list.end(), [](const Annotation& a, const Annotation& b) {
        return std::pair{a.page, a.order} < std::pair{b.page, b.order};
    });
    QStringList words;
    for (const Annotation& a : list) if (!a.contents.empty()) words << qs(a.contents);
    copied() = {std::move(list), 0, QByteArray::fromStdString(newId())};
    if (auto* clipboard = QGuiApplication::clipboard()) {
        auto* data = new QMimeData;
        data->setData(markFormat, copied().mark);
        if (!words.isEmpty()) data->setText(words.join(u'\n'));
        clipboard->setMimeData(data);
    }
    return true;
}

bool AnnotationDocument::cutSelected() {
    // What would not come back whole from a paste is not taken away.
    for (const auto& id : selection_) {
        const Annotation* a = editor_.find(id);
        if (a != nullptr && a->editable && !a->locked) continue;
        emit refused(a != nullptr && a->locked ? QStringLiteral("locked") : QStringLiteral("readOnly"));
        return false;
    }
    if (!copySelected()) return false;
    copied().pasted = -1; // the first paste goes back to the same place
    return removeSelected();
}

void AnnotationDocument::choose(const QStringList& ids) {
    std::vector<std::string> found;
    for (const QString& id : ids) {
        const Annotation* a = editor_.find(utf8(id));
        if (a != nullptr && a->replyTo.empty() && !a->hidden) found.push_back(a->id);
    }
    select(std::move(found));
}

void AnnotationDocument::toggleChosen(const QString& id) {
    std::vector<std::string> now = selection_;
    const std::vector<std::string> group = editor_.groupOf(utf8(id));
    if (std::erase_if(now, [&group](const std::string& one) { return std::ranges::find(group, one) != group.end(); }) == 0) {
        const Annotation* a = editor_.find(utf8(id));
        if (a == nullptr || !a->replyTo.empty() || a->hidden) return;
        now.push_back(a->id);
    }
    select(std::move(now));
}

// What is answered before its answers. Comments that answer each other in a ring: one of them
// answers nothing.
static std::vector<Annotation> parentsFirst(std::vector<Annotation> comments) {
    std::unordered_map<std::string, std::size_t> places;
    for (std::size_t i = 0; i < comments.size(); ++i) places.emplace(comments[i].id, i);
    enum class Step : std::uint8_t { open, onTheWay, done };
    std::vector<Step> steps(comments.size(), Step::open);
    std::vector<std::size_t> order;
    order.reserve(comments.size());
    for (std::size_t i = 0; i < comments.size(); ++i) {
        std::vector<std::size_t> way; // from the answer up
        for (std::size_t at = i; steps[at] == Step::open;) {
            steps[at] = Step::onTheWay;
            way.push_back(at);
            const auto parent = places.find(comments[at].replyTo);
            if (parent == places.end()) break;
            if (steps[parent->second] == Step::onTheWay) comments[at].replyTo.clear();
            else at = parent->second;
        }
        for (; !way.empty(); way.pop_back()) {
            steps[way.back()] = Step::done;
            order.push_back(way.back());
        }
    }
    std::vector<Annotation> out;
    out.reserve(comments.size());
    for (const std::size_t i : order) out.push_back(std::move(comments[i]));
    return out;
}

void AnnotationDocument::importFrom(const QList<QUrl>& files) {
    if (!allowed() || files.isEmpty()) return;
    struct Source {
        QString path;
        QString password;
    };
    std::vector<Source> sources;
    for (const QUrl& file : files) {
        const QString path = file.isLocalFile() ? file.toLocalFile() : file.toString();
        sources.push_back({path, service_->passwordFor(path)});
    }
    QtConcurrent::run([sources = std::move(sources), book = path_, bookPassword = service_->passwordFor(path_)] {
        constexpr qint64 largest = 256LL * 1024 * 1024; // of a list of comments; a PDF is read by qpdf
        const PdfAnnotations pdf = QpdfAnnotationReader::read(QpdfInspector::locate(), book, bookPassword);
        std::vector<ImportedFile> read;
        for (const Source& from : sources) {
            ImportedComments out;
            QFile source{from.path};
            if (pdf.frames.empty()) out.error = QStringLiteral("pdfUnread");
            else if (!source.open(QIODevice::ReadOnly)) out.error = QStringLiteral("unreadable");
            else {
                QByteArray bytes = source.read(1024);
                if (!bytes.contains("%PDF-")) {
                    if (source.size() > largest) out.error = QStringLiteral("unreadable");
                    else bytes += source.readAll();
                }
                if (out.error.isEmpty()) out = readCommentFile(bytes, from.path, from.password, pdf.frames);
            }
            read.push_back({QFileInfo{from.path}.fileName(), std::move(out)});
        }
        return read;
    }).then(this, [this, asked = generation_](std::vector<ImportedFile> read) {
        if (asked == generation_) addImported(std::move(read));
    });
}

void AnnotationDocument::addImported(std::vector<ImportedFile> files) {
    // Several files are one step: what cannot be read is named, the others come in.
    const QString error = files.front().found.error;
    QStringList unread;
    std::erase_if(files, [&unread](const ImportedFile& file) {
        if (!file.found.error.isEmpty()) unread << file.name;
        return !file.found.error.isEmpty();
    });
    if (files.empty()) return emit imported(error, 0, 0, 0, 0, 0, unread);
    if (!allowed()) return;
    // The same comment again: of one kind, by one person, in one place, with the same words, about the same.
    const auto same = [](const Annotation& a, const Annotation& b) {
        const Rect x = bounds(a);
        const Rect y = bounds(b);
        const auto close = [](double p, double q) { return std::abs(p - q) < 0.002; };
        return a.kind == b.kind && a.page == b.page && a.author == b.author && a.replyTo == b.replyTo && a.contents == b.contents && close(x.left, y.left) && close(x.top, y.top)
               && close(x.right, y.right) && close(x.bottom, y.bottom);
    };
    // The later word counts, whoever's file it is in.
    const auto heard = [](const Review& mine, const Review& other) {
        Review both = mine;
        if (!other.status.empty() && other.status != mine.status && (mine.statusAt.empty() || other.statusAt > mine.statusAt)) {
            both.status = other.status;
            both.statusBy = other.statusBy;
            both.statusAt = other.statusAt;
        }
        if (other.checked && !mine.checked && (mine.checkedAt.empty() || other.checkedAt > mine.checkedAt)) {
            both.checked = true;
            both.checkedBy = other.checkedBy;
            both.checkedAt = other.checkedAt;
        }
        return both;
    };
    std::unordered_map<std::uint32_t, std::vector<const Annotation*>> here;
    for (const Annotation* a : editor_.all()) here[a->page].push_back(a);
    std::deque<Annotation> fresh; // stays where it is while it grows
    std::unordered_map<std::string, Annotation*> isFresh;
    std::map<std::string, Review> said;
    int already = 0;
    int leftOut = 0;
    int simplified = 0;
    for (ImportedFile& file : files) {
        leftOut += file.found.leftOut;
        simplified += file.found.simplified;
        const std::size_t before = fresh.size();
        std::unordered_map<std::string, std::string> ids;    // in the file -> in the book
        std::unordered_map<std::string, std::string> groups; // a name in one file is not that of another
        for (Annotation& a : parentsFirst(std::move(file.found.comments))) {
            if (!a.replyTo.empty()) { // an answer is where its comment is
                a.replyTo = ids.at(a.replyTo);
                const auto parent = isFresh.find(a.replyTo);
                a.page = parent != isFresh.end() ? parent->second->page : editor_.find(a.replyTo)->page;
            }
            const auto& list = here[a.page];
            const auto twin = std::ranges::find_if(list, [&](const Annotation* b) { return same(a, *b); });
            const std::string id = twin == list.end() ? newId() : (*twin)->id;
            ids.emplace(std::exchange(a.id, id), id);
            if (!a.group.empty()) {
                const std::string known = twin == list.end() ? std::string{} : (*twin)->group;
                a.group = groups.try_emplace(a.group, known.empty() ? newId() : known).first->second;
            }
            if (twin == list.end()) {
                fresh.push_back(std::move(a));
                isFresh.emplace(id, &fresh.back());
                continue;
            }
            ++already;
            if (const auto other = isFresh.find(id); other != isFresh.end()) {
                other->second->review = heard(other->second->review, a.review);
                continue;
            }
            if ((*twin)->state == StorageState::conflict) continue; // settled first
            const auto known = said.find(id); // the file may have it twice
            const Review mine = known != said.end() ? known->second : (*twin)->review;
            if (Review both = heard(mine, a.review); both != mine) said.insert_or_assign(id, std::move(both));
        }
        // Two alike in one file are two; the same in the next file is one of them.
        for (std::size_t i = before; i < fresh.size(); ++i) here[fresh[i].page].push_back(&fresh[i]);
    }
    const std::vector<std::pair<std::string, Review>> reviews{said.begin(), said.end()};
    if (fresh.empty() && reviews.empty()) return emit imported({}, 0, already, leftOut, 0, 0, unread);
    const int added = static_cast<int>(fresh.size());
    if (finish(editor_.importAll({std::make_move_iterator(fresh.begin()), std::make_move_iterator(fresh.end())}, reviews)))
        emit imported({}, added, already, leftOut, simplified, static_cast<int>(reviews.size()), unread);
}

bool AnnotationDocument::selectPage(int page) {
    if (page < 0 || !showAll_) return false;
    std::vector<std::string> ids;
    for (const Annotation* a : editor_.onPage(static_cast<std::uint32_t>(page))) {
        if (!a->hidden && a->replyTo.empty()) ids.push_back(a->id);
    }
    if (ids.empty()) return false;
    select(std::move(ids));
    return true;
}

bool AnnotationDocument::alignSelected(const QString& how, bool onPage) {
    static const QHash<QString, Align> names{{QStringLiteral("left"), Align::left}, {QStringLiteral("center"), Align::center},
                                             {QStringLiteral("right"), Align::right}, {QStringLiteral("top"), Align::top},
                                             {QStringLiteral("middle"), Align::middle}, {QStringLiteral("bottom"), Align::bottom}, {QStringLiteral("both"), Align::both}};
    const auto found = names.find(how);
    return found != names.end() && allowed() && finish(editor_.align(selection_, *found, onPage));
}

bool AnnotationDocument::distributeSelected(bool down) { return allowed() && finish(editor_.distribute(selection_, down)); }

bool AnnotationDocument::matchSelected(const QString& what) {
    const SameSize size = what == QStringLiteral("width") ? SameSize::width : what == QStringLiteral("height") ? SameSize::height : SameSize::both;
    return allowed() && finish(editor_.matchSize(selection_, size));
}

bool AnnotationDocument::combineSelected() { return allowed() && finish(editor_.combine(selection_)); }

bool AnnotationDocument::groupSelected() { return allowed() && finish(editor_.group(selection_)); }
bool AnnotationDocument::ungroupSelected() { return allowed() && finish(editor_.ungroup(selection_)); }

bool AnnotationDocument::markSelectedAs(const QString& kind) {
    Kind wanted{};
    return kindFromName(utf8(kind), wanted) && allowed() && finish(editor_.setMarkup(selection_, wanted));
}

bool AnnotationDocument::lockSelected(bool locked) { return allowed() && finish(editor_.setLocked(selection_, locked)); }

bool AnnotationDocument::setReviewStatus(const QString& status, const QString& id) {
    return allowed() && finish(editor_.setStatus(chosenOr(id), utf8(status), utf8(author_)));
}
bool AnnotationDocument::setCheckmark(bool checked, const QString& id) { return allowed() && finish(editor_.setChecked(chosenOr(id), checked, utf8(author_))); }

void AnnotationDocument::askReviewHistory(const QString& id) {
    const Annotation* a = editor_.find(utf8(id));
    if (a == nullptr) return;
    const auto answer = [this, id, now = a->review, asked = generation_](std::vector<PdfReviewMark> marks) {
        if (asked != generation_) return;
        // What the comment has by now and the PDF does not say.
        for (const bool tick : {false, true}) {
            const std::string state = tick ? (now.checked ? "marked" : "unmarked") : now.status.empty() ? "none" : now.status;
            const auto last = std::find_if(marks.rbegin(), marks.rend(), [tick](const PdfReviewMark& mark) { return mark.tick == tick; });
            if (last != marks.rend() ? last->state == state : tick ? !now.checked : now.status.empty()) continue;
            marks.push_back({{}, {}, tick, state, tick ? now.checkedBy : now.statusBy, tick ? now.checkedAt : now.statusAt});
        }
        QVariantList out;
        for (const PdfReviewMark& mark : marks) {
            out << QVariantMap{{QStringLiteral("tick"), mark.tick}, {QStringLiteral("state"), qs(mark.state)}, {QStringLiteral("by"), qs(mark.by)}, {QStringLiteral("at"), qs(mark.date)}};
        }
        emit reviewHistoryReady(id, out);
    };
    if (a->pdfRef.empty() || service_ == nullptr) return answer({});
    QtConcurrent::run([path = path_, password = service_->passwordFor(path_), ref = a->pdfRef] {
        std::vector<PdfReviewMark> marks = QpdfAnnotationReader::read(QpdfInspector::locate(), path, password).reviewMarks;
        std::erase_if(marks, [&ref](const PdfReviewMark& mark) { return mark.comment != ref; });
        std::ranges::stable_sort(marks, {}, &PdfReviewMark::date);
        return marks;
    }).then(this, answer);
}

bool AnnotationDocument::canPaste() {
    if (copied().annotations.empty()) return false;
    const auto* clipboard = QGuiApplication::clipboard();
    return clipboard == nullptr || clipboard->mimeData() == nullptr || clipboard->mimeData()->data(markFormat) == copied().mark;
}

QString AnnotationDocument::pasteText() {
    const auto* clipboard = QGuiApplication::clipboard();
    return clipboard ? clipboard->text() : QString{};
}

bool AnnotationDocument::paste(int page) {
    if (!canPaste()) return false;
    // Beside the original on its own page, in the same place on another.
    const bool samePage = copied().annotations.front().page == static_cast<std::uint32_t>(std::max(0, page));
    const double steps = copied().pasted + (samePage ? 1 : 0);
    return pasteList(page, [steps](const Rect&) { return Point{steps * duplicateOffsetPoints / 612.0, steps * duplicateOffsetPoints / 792.0}; });
}

bool AnnotationDocument::pasteInPlace(int page) {
    return pasteList(page, [](const Rect&) { return Point{}; });
}

bool AnnotationDocument::pasteAt(int page, Point centre) {
    return pasteList(page, [centre](const Rect& box) { return Point{centre.x - (box.left + box.right) / 2, centre.y - (box.top + box.bottom) / 2}; });
}

bool AnnotationDocument::pasteList(int page, const std::function<Point(const Rect&)>& move) {
    if (page < 0 || !canPaste() || !allowed()) return false;
    std::vector<Annotation> list = copied().annotations;
    Rect box;
    for (const Annotation& a : list) box = unite(box, bounds(a));
    const Point by = move(box);
    std::vector<std::string> ids;
    for (Annotation& a : list) {
        a.id = newId();
        a.page = static_cast<std::uint32_t>(page);
        a.locked = false;
        a.review = {};
        ids.push_back(a.id);
    }
    if (!finish(editor_.paste(std::move(list), by.x, by.y))) return false;
    ++copied().pasted;
    select(std::move(ids));
    return true;
}

bool AnnotationDocument::styleSelected(const QVariantMap& changes) {
    if (selection_.empty() || !allowed()) return false;
    return finish(editor_.setStyle(selection_, styleFrom(changes)));
}

void AnnotationDocument::resolve(const QString& id, bool keepAtlas) { resolveAll({id.toStdString()}, keepAtlas); }

void AnnotationDocument::resolveLeft(bool keep) {
    std::vector<std::string> ids;
    for (const Annotation* a : editor_.all()) {
        if (a->state == StorageState::conflict && editor_.pdfVersion(a->id) == nullptr) ids.push_back(a->id);
    }
    if (!ids.empty()) resolveAll(std::move(ids), keep);
}

void AnnotationDocument::resolveAll(std::vector<std::string> ids, bool keepAtlas) {
    if (!service_ || !allowed()) return;
    if (writing_ || editor_.hasUnstored()) { // settle on top of everything that is stored
        emit refused(QStringLiteral("notStored"));
        return;
    }
    // One the PDF no longer has exists only here: letting it go is a deletion like any
    // other, so Undo brings it back.
    std::vector<std::string> gone;
    if (!keepAtlas) {
        std::copy_if(ids.begin(), ids.end(), std::back_inserter(gone), [this](const std::string& id) { return editor_.pdfVersion(id) == nullptr; });
    }
    const bool keep = keepAtlas || gone.size() == ids.size();
    setStatus(QStringLiteral("loading"));
    service_->resolve(documentId_, std::move(ids), keep ? ConflictChoice::keepAtlas : ConflictChoice::takePdf, this,
                      [this, asked = generation_, gone = std::move(gone)](AnnotationOpenResult result) {
        if (asked != generation_) return;
        opened(std::move(result));
        if (!gone.empty() && editable()) finish(editor_.remove(gone));
    });
}

bool AnnotationDocument::addStroke(const std::string& id, Stroke stroke) {
    if (!editable()) return false;
    const EditResult result = editor_.addStroke(id, std::move(stroke));
    return result.ok && finish(result);
}

void AnnotationDocument::drag(const std::function<EditResult()>& edit) {
    if (!editable() || selection_.empty()) return;
    if (dragging_) static_cast<void>(editor_.takeBack());
    dragging_ = false;
    const EditResult result = edit();
    if (result.ok) {
        dragging_ = true;
        dragged_ = result.ids;
    } else if (result.reason != "noChange" && !std::exchange(dragRefused_, true)) {
        emit refused(QString::fromStdString(result.reason));
    }
    emit pagesChanged(pagesOf(selection_));
}

void AnnotationDocument::dragBy(double dx, double dy) {
    std::vector<std::string> moving;
    std::ranges::copy_if(selection_, std::back_inserter(moving), [this](const std::string& id) { return moves(id); });
    if (!moving.empty()) drag([&] { return editor_.translate(moving, dx, dy); });
}

bool AnnotationDocument::moves(const std::string& id) const {
    const Annotation* a = editor_.find(id);
    return a != nullptr && !a->locked && !followsWords(a->kind);
}

bool AnnotationDocument::selectionMoves() const {
    return std::ranges::any_of(selection_, [this](const std::string& id) { return moves(id); });
}

void AnnotationDocument::dragTo(const Rect& from, const Rect& to) {
    drag([&] { return editor_.scale(selection_, from, to); });
}

void AnnotationDocument::dragTurn(double degrees, PageSize page) {
    drag([&] { return editor_.rotate(selection_, degrees, page); });
}

void AnnotationDocument::dragPoint(std::size_t index, Point to) {
    if (selection_.size() == 1) drag([&] { return editor_.movePoint(selection_.front(), index, to); });
}

void AnnotationDocument::endDrag(bool keep) {
    dragRefused_ = false;
    if (!dragging_) {
        store(); // a drag that ended where it began still numbered its steps
        continueSave();
        return;
    }
    dragging_ = false;
    if (!keep) static_cast<void>(editor_.takeBack());
    emit pagesChanged(pagesOf(dragged_));
    emit historyChanged();
    emit changed();
    store();
    continueSave();
}

bool AnnotationDocument::beginErase(int page, double radius, PageSize size, bool partial) {
    return editable() && page >= 0 && editor_.beginErase(static_cast<std::uint32_t>(page), radius, size, partial).ok;
}

void AnnotationDocument::extendErase(std::span<const Point> path) {
    const EditResult result = editor_.extendErase(path);
    if (result.ok) emit pagesChanged(pagesOf(result.ids));
}

void AnnotationDocument::endErase(bool keep) {
    if (!editor_.isErasing()) return;
    if (keep) {
        finish(editor_.commitErase());
        continueSave();
        return;
    }
    editor_.cancelErase();
    QSet<int> pages;
    for (const auto& [id, page] : pageOf_) pages.insert(page);
    emit pagesChanged(pages);
    continueSave();
}

QVariantMap AnnotationDocument::saveCounts() const {
    int added = 0;
    int changed = 0;
    int removed = 0;
    for (const Annotation* a : editor_.all(true)) {
        switch (a->state) {
        case StorageState::localOnly:
        case StorageState::pendingEmbed: ++added; break;
        case StorageState::localOverride:
        case StorageState::conflict: ++changed; break;
        case StorageState::locallyHidden: ++removed; break;
        case StorageState::embedded: break;
        }
    }
    return {{QStringLiteral("added"), added}, {QStringLiteral("changed"), changed}, {QStringLiteral("removed"), removed}};
}

void AnnotationDocument::beginSave(SaveReady ready) {
    if (isSaving()) {
        SaveSnapshot busy;
        busy.refusal = "busy";
        ready(std::move(busy));
        return;
    }
    finishDrawing();
    saveReady_ = std::move(ready);
    emit statusChanged(); // nothing new is drawn while the last changes are stored
    store(); // also tries again what could not be stored earlier
    continueSave();
}

void AnnotationDocument::continueSave() {
    if (!saveReady_ || writing_ || dragging_ || editor_.isErasing() || status_ == QStringLiteral("loading")) return;
    const auto answer = [this](std::optional<SaveSnapshot> work) {
        const SaveReady ready = std::exchange(saveReady_, {});
        emit statusChanged();
        const QPointer<AnnotationDocument> self{this};
        ready(std::move(work));
        if (self && !isSaving()) doLater();
    };
    if (status_ != QStringLiteral("ready")) {
        if (unsavedCount() == 0) {
            if (status_ == QStringLiteral("pdfUnread")) { // it can be drawn on: not while the file changes
                heldStatus_ = status_;
                heldReason_ = statusReason_;
                setStatus(QStringLiteral("saving"));
            }
            return answer(std::nullopt);
        }
        SaveSnapshot unknown;
        unknown.refusal = status_.toStdString();
        return answer(std::move(unknown));
    }
    SaveSnapshot work = editor_.saveSnapshot();
    if (work.refusal.empty()) {
        heldStatus_ = QStringLiteral("ready");
        heldReason_.clear();
        setStatus(QStringLiteral("saving"));
    }
    answer(std::move(work));
}

void AnnotationDocument::endSave(bool pdfChanged) {
    const bool saving = status_ == QStringLiteral("saving");
    if (!pdfChanged) {
        if (saving) setStatus(heldStatus_, heldReason_);
        if (!isSaving()) doLater();
        return;
    }
    if (!service_ || !saving) return;
    // The status stays as it is until the saved comments are here, so the page view
    // changes to the new file and to them at the same time.
    if (heldStatus_ == QStringLiteral("ready")) {
        reopenSaved();
        return;
    }
    service_->open(path_, documentId_, this, [this, asked = generation_](AnnotationOpenResult result) {
        if (asked == generation_) opened(std::move(result));
    });
}

void AnnotationDocument::reopenSaved() {
    if (!service_ || afterSave_) return;
    afterSave_ = true;
    service_->open(path_, documentId_, this, [this, asked = generation_](AnnotationOpenResult result) {
        if (asked == generation_) opened(std::move(result));
    });
}

} // namespace atlas::app
