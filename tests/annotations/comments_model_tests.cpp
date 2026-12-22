// N6.4: the Comments panel's rows and the shared Undo, on a copy of fixture A020.

#include "app/annotations/AnnotationDocument.h"
#include "app/annotations/CommentExport.h"
#include "app/annotations/CommentsModel.h"
#include "app/document/DocumentCapabilityCheck.h"
#include "app/history/DocumentHistory.h"
#include "app/index/SqliteLibraryIndex.h"

#include <QGuiApplication>
#include <QDeadlineTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QXmlStreamReader>
#include <QJsonObject>
#include <QTemporaryDir>

#include <algorithm>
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

// Exports through the model and gives back the file, or the error.
QByteArray exported(CommentsModel& model, const QString& file, const QString& format, const QString& scope, QString& error) {
    bool done = false;
    const auto link = QObject::connect(&model, &CommentsModel::exportFinished, [&](const QString& why, const QUrl&, int) {
        error = why;
        done = true;
    });
    model.exportTo(QUrl::fromLocalFile(file), format, scope, {{QStringLiteral("title"), QStringLiteral("My *book*")},
        {QStringLiteral("pageCount"), 3}, {QStringLiteral("pageHeading"), QStringLiteral("Page %1")}});
    waitFor([&] { return done; }, "the export");
    QObject::disconnect(link);
    QFile result{file};
    return result.open(QIODevice::ReadOnly) ? result.readAll() : QByteArray{};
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
    require(model.total() == 17 && model.shown() == 17 && rowsOf(model, CommentsModel::HeaderRow) == 3
                && rowsOf(model, CommentsModel::ReplyRow) == 1,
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
    while (wanted.size() > 1) wanted.removeLast();
    {
        QString error;
        const auto json = QJsonDocument::fromJson(exported(model, folder + QStringLiteral("/all.atlas-comments.json"),
                                                           QStringLiteral("json"), QStringLiteral("all"), error)).object();
        const QJsonArray list = json.value(QStringLiteral("comments")).toArray();
        require(error.isEmpty() && json.value(QStringLiteral("format")).toString() == QStringLiteral("atlas-comments"), "JSON is written.");
        // Comments the PDF hides, or that have nothing Atlas can tell, are left out.
        int replies = 0, marks = 0;
        double lastPage = 0;
        for (const auto& value : list) {
            const auto item = value.toObject();
            replies += item.contains(QStringLiteral("replyTo")) ? 1 : 0;
            marks += item.value(QStringLiteral("markedText")).toString() == QStringLiteral("كِتَابٌ عظيم") ? 1 : 0;
            require(item.value(QStringLiteral("page")).toDouble() >= lastPage, "In page order.");
            lastPage = item.value(QStringLiteral("page")).toDouble();
        }
        require(list.size() >= 15 && replies == 1 && marks == 1, "Everything is there once: " + std::to_string(list.size()));
        const QString markdown = QString::fromUtf8(exported(model, folder + QStringLiteral("/all.md"), QStringLiteral("markdown"),
                                                            QStringLiteral("all"), error));
        require(markdown.startsWith(QStringLiteral("# My \\*book\\*\n\n## Page 1\n")) && markdown.contains(QStringLiteral("> كِتَابٌ عظيم"))
                    && markdown.contains(QStringLiteral("  - **note**")),
                "Markdown has headings, quotes and indented replies:\n" + markdown.left(400).toStdString());
        const QString text = QString::fromUtf8(exported(model, folder + QStringLiteral("/words.txt"), QStringLiteral("text"),
                                                        QStringLiteral("all"), error));
        require(text.contains(QStringLiteral("كِتَابٌ عظيم")) && !text.contains(QStringLiteral("first thought")), "Only the marked words.");
        document.select({note.toStdString()});
        const auto some = QJsonDocument::fromJson(exported(model, folder + QStringLiteral("/some.json"), QStringLiteral("json"),
                                                           QStringLiteral("selected"), error)).object();
        require(some.value(QStringLiteral("comments")).toArray().size() == 2, "The selected note with its reply.");
        document.clearSelection();
        // Other programs' files hold the same comments, in the PDF's own places.
        const auto own = std::ranges::count_if(list, [](const auto& c) { return c.toObject().value(QStringLiteral("kind")) != QStringLiteral("other"); });
        const QByteArray fdf = exported(model, folder + QStringLiteral("/all.fdf"), QStringLiteral("fdf"), QStringLiteral("all"), error);
        require(error.isEmpty() && fdf.startsWith("%FDF-1.2") && fdf.endsWith("%%EOF\n") && fdf.contains("/F (book.pdf)"), "FDF is written.");
        require(fdf.count("/Type /Annot ") == own && fdf.count("/IRT ") == 1 && fdf.count("/QuadPoints ") >= 1, "With every comment.");
        const QByteArray xfdf = exported(model, folder + QStringLiteral("/all.xfdf"), QStringLiteral("xfdf"), QStringLiteral("all"), error);
        // A border Atlas does not draw goes out as the PDF has it; nothing black behind typed words.
        require(fdf.contains("/BE ") && fdf.contains("/IC "), "The cloudy box and the filled ellipse stay so in FDF.");
        require(xfdf.contains("style=\"cloudy\"") && xfdf.contains("interior-color=\"#FFFFFF\""), "And in XFDF.");
        QXmlStreamReader xml{xfdf};
        int written = 0, answers = 0;
        while (!xml.atEnd()) {
            if (xml.readNext() != QXmlStreamReader::StartElement || !xml.attributes().hasAttribute(QStringLiteral("rect"))) continue;
            ++written;
            require(xml.name() != QStringLiteral("freetext") || !xml.attributes().hasAttribute(QStringLiteral("color")), "No box behind typed words.");
            answers += xml.attributes().hasAttribute(QStringLiteral("inreplyto")) ? 1 : 0;
        }
        require(error.isEmpty() && !xml.hasError() && written == own && answers == 1, "XFDF is whole: " + std::to_string(written));
        exported(model, pdf, QStringLiteral("json"), QStringLiteral("all"), error);
        require(error == QStringLiteral("isPdf"), "Never over the book.");
        exported(model, folder + QStringLiteral("/no such folder/x.json"), QStringLiteral("json"), QStringLiteral("all"), error);
        require(error == QStringLiteral("writeFailed"), "A bad folder is told.");
    }
    const auto found = model.searchComments(QStringLiteral("A reply"), false, false);
    require(found.size() == 1 && found[0].toMap().value(QStringLiteral("id")).toString() == note, "Search finds a reply by its comment.");
    require(model.searchComments(QStringLiteral("a REPLY"), true, false).isEmpty() && model.searchComments(QStringLiteral(" "), false, false).isEmpty(),
            "With its capitals when asked, and never everything.");
    model.setQuery(QStringLiteral("كتاب"));
    require(model.shown() == 1 && model.markedText(wanted.front()).startsWith(QStringLiteral("ك")), "Found without its marks.");
    model.setQuery(QStringLiteral("a REPLY"));
    require(model.shown() == 1 && model.rowOf(note) == 1, "A reply finds its comment.");
    model.setQuery({});
    model.setKinds({QStringLiteral("ink")});
    require(model.shown() == 1 && model.total() == 17, "Only drawings.");
    model.setKinds({});
    for (int sort = CommentsModel::ByPage; sort <= CommentsModel::ByColor; ++sort) {
        model.setSortBy(sort);
        require(model.shown() == 17 && rowsOf(model, CommentsModel::CommentRow) == 17, "Every order shows them all.");
    }
    model.setSortBy(CommentsModel::ByPage);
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
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app{argc, argv};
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
