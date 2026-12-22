// N6.4: the Comments panel's rows and the shared Undo, on a copy of fixture A020.

#include "app/annotations/AnnotationDocument.h"
#include "app/annotations/CommentsModel.h"
#include "app/document/DocumentCapabilityCheck.h"
#include "app/history/DocumentHistory.h"
#include "app/index/SqliteLibraryIndex.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QEventLoop>
#include <QFile>
#include <QTemporaryDir>

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

using namespace atlas::annotations;
using atlas::app::AnnotationDocument;
using atlas::app::AnnotationService;
using atlas::app::BookmarkModel;
using atlas::app::BookmarkService;
using atlas::app::CommentsModel;
using atlas::app::DocumentHistory;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

template <typename Done> void waitFor(Done&& done, const char* what) {
    QDeadlineTimer limit{20000};
    while (!done()) {
        require(!limit.hasExpired(), std::string{"Timed out: "} + what);
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
}

std::filesystem::path fsPath(const QString& path) { return std::filesystem::path{path.toStdU16String()}; }

int rowsOf(const CommentsModel& model, CommentsModel::RowType type) {
    int n = 0;
    for (int i = 0; i < model.rowCount(); ++i) n += model.data(model.index(i), CommentsModel::RowTypeRole).toInt() == type ? 1 : 0;
    return n;
}

QString idWith(const CommentsModel& model, const QString& contents) {
    for (int i = 0; i < model.rowCount(); ++i) {
        if (model.data(model.index(i), CommentsModel::ContentsRole).toString() == contents) {
            return model.data(model.index(i), CommentsModel::IdRole).toString();
        }
    }
    return {};
}

void check(const QString& folder) {
    const QString pdf = folder + QStringLiteral("/book.pdf");
    require(QFile::copy(QStringLiteral(ATLAS_FIXTURE_DIR "/A020_annotations.pdf"), pdf), "Copying the fixture.");
    const auto profile = fsPath(folder + QStringLiteral("/library.sqlite3"));
    {
        atlas::index::SqliteLibraryIndex index{profile};
        index.registerOpenedFile("book-1", fsPath(pdf));
    }
    BookmarkService bookmarkService{profile};
    AnnotationService annotationService{profile};
    BookmarkModel bookmarks;
    bookmarks.setService(&bookmarkService);
    bookmarks.attach(pdf, {});
    waitFor([&] { return bookmarks.editable(); }, "bookmarks");
    require(bookmarks.documentId() == QStringLiteral("book-1"), "The library's ID.");

    AnnotationDocument document;
    document.setService(&annotationService);
    CommentsModel model;
    QStringList wanted;
    QObject::connect(&model, &CommentsModel::markedTextNeeded, [&](const QStringList& ids) { wanted << ids; });
    model.setDocument(&document);
    document.attach(pdf, bookmarks.documentId());
    waitFor([&] { return document.status() == QStringLiteral("ready") && model.total() > 0; }, "annotations");

    // Nineteen in the PDF; one is a reply, one the PDF itself hides.
    require(model.total() == 17 && model.shown() == 17 && rowsOf(model, CommentsModel::headerRow) == 3
                && rowsOf(model, CommentsModel::replyRow) == 1,
            "By page, with the reply apart: " + std::to_string(model.total()));
    const QString note = idWith(model, QStringLiteral("first thought"));
    const QString reply = idWith(model, QStringLiteral("a reply"));
    require(!note.isEmpty() && model.rowOf(reply) == model.rowOf(note) + 1, "The reply stands under its note.");
    require(document.info(reply).value(QStringLiteral("editable")).toBool()
                && document.info(reply).value(QStringLiteral("replyTo")).toString() == note,
            "A reply from the PDF can be edited.");

    // The words under a highlight can be searched once they are read.
    require(!wanted.isEmpty(), "Highlights ask for their words.");
    QVariantMap words;
    words.insert(wanted.front(), QStringLiteral("كِتَابٌ عظيم"));
    model.addMarkedText(words);
    model.setQuery(QStringLiteral("كتاب"));
    require(model.shown() == 1 && model.markedText(wanted.front()).startsWith(QStringLiteral("ك")), "Found without its marks.");
    model.setQuery(QStringLiteral("a REPLY"));
    require(model.shown() == 1 && model.rowOf(note) == 1, "A reply finds its comment.");
    model.setQuery({});
    model.setKinds({QStringLiteral("ink")});
    require(model.shown() == 1 && model.total() == 17, "Only drawings.");
    model.setKinds({});
    for (int sort = CommentsModel::byPage; sort <= CommentsModel::byColor; ++sort) {
        model.setSortBy(sort);
        require(model.shown() == 17 && rowsOf(model, CommentsModel::commentRow) == 17, "Every order shows them all.");
    }
    model.setSortBy(CommentsModel::byPage);
    const int all = model.rowCount();
    model.toggleGroup(0);
    require(model.rowCount() < all && model.shown() == 17, "A closed group hides its rows.");
    model.toggleGroup(0);
    require(model.rowCount() == all, "And shows them again.");

    // Adding one touches one row, so the list does not jump.
    int inserted = 0;
    QObject::connect(&model, &QAbstractItemModel::rowsInserted, [&](const QModelIndex&, int from, int to) { inserted += to - from + 1; });
    const QString answer = document.reply(note, QStringLiteral("جواب"));
    waitFor([&] { return model.rowOf(answer) >= 0; }, "the new reply");
    require(inserted == 1 && model.rowOf(answer) == model.rowOf(note) + 2, "Under the older one.");

    // One Undo for the whole book.
    DocumentHistory history;
    history.setBookmarks(&bookmarks);
    history.setAnnotations(&document);
    require(bookmarks.addBookmark(-1, false, QStringLiteral("mark"), {{QStringLiteral("page"), 0}, {QStringLiteral("fx"), 0.0}, {QStringLiteral("fy"), 0.1}}) >= 0,
            "A bookmark.");
    waitFor([&] { return bookmarks.canUndo(); }, "storing the bookmark");
    require(document.setContents(note, QStringLiteral("second thought")), "Then an edit of the note.");
    history.undo();
    require(document.info(note).value(QStringLiteral("contents")) == QStringLiteral("first thought") && bookmarks.totalCount() == 1, "The edit first.");
    history.undo();
    waitFor([&] { return bookmarks.totalCount() == 0 && bookmarks.canRedo(); }, "undoing the bookmark");
    require(document.canUndo() && history.canRedo(), "The reply is still there to undo.");
    history.redo();
    waitFor([&] { return bookmarks.totalCount() == 1 && bookmarks.canUndo(); }, "the bookmark again");
    history.redo();
    require(document.info(note).value(QStringLiteral("contents")) == QStringLiteral("second thought") && !history.canRedo(), "Then the edit again.");
    history.undo();
    require(bookmarks.addBookmark(-1, false, QStringLiteral("other"), {{QStringLiteral("page"), 0}, {QStringLiteral("fx"), 0.0}, {QStringLiteral("fy"), 0.2}}) >= 0, "Something new.");
    waitFor([&] { return bookmarks.canUndo(); }, "storing it");
    require(!history.canRedo(), "After something new there is nothing to redo.");

    require(document.remove(note) && document.info(answer).isEmpty(), "Replies go with their note.");
    waitFor([&] { return !document.editor().hasUnstored(); }, "storing");
    document.detach();
    document.attach(pdf, bookmarks.documentId());
    waitFor([&] { return document.status() == QStringLiteral("ready"); }, "opening again");
    require(document.undo() == false && document.count() == 17, "Still gone after opening again: " + std::to_string(document.count()));
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication app{argc, argv};
    if (atlas::app::QpdfInspector::locate().isEmpty()) {
        std::cout << "qpdf not found; comments tests skipped.\n";
        return 0;
    }
    try {
        QTemporaryDir folder;
        require(folder.isValid(), "A temporary folder is required.");
        check(folder.path());
    } catch (const std::exception& error) {
        std::cerr << "Comments test failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "Comments: list, replies, search and shared undo passed.\n";
    return 0;
}
