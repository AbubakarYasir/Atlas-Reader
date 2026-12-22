// N6.5: Save as the reader sees it. The page view, the comments and the bookmarks
// of one open book, saved while something is being drawn.

#include "ReaderWindow.h"

#include "app/bookmarks/BookmarkModel.h"
#include "app/document/QpdfAnnotationReader.h"
#include "app/storage/SqliteProfile.h"

#include <QCryptographicHash>
#include <QFontDatabase>

#include <iostream>
#include <utility>

namespace {

using namespace atlas::testing;

struct SavingReader final {
    Reader r{writeBook};
    QString pdf{r.folder.filePath(QStringLiteral("book.pdf"))};
    BookmarkService service{fsPath(r.folder.filePath(QStringLiteral("library.sqlite3")))};
    BookmarkModel bookmarks;
    int finished{};
    bool ok{};
    QString reason;
    int copies{};
    int opened{}; // how often the text of a newly opened book was announced

    SavingReader() {
        bookmarks.setService(&service);
        r.view->setProperty("joinStrokesMs", 0); // every line is one comment
        waitFor([&] { return r.view->property("textReady").toBool(); }, "the text");
        bookmarks.attach(pdf, r.view->outline());
        waitFor([&] { return bookmarks.status() == QStringLiteral("editable"); }, "the bookmarks");
        QObject::connect(&bookmarks, &BookmarkModel::saveFinished, [this](bool good, const QString& why, bool changed, int, int, int) {
            if (changed) r.controller->acceptSavedFile(pdf);
            ++finished;
            ok = good;
            reason = why;
        });
        QObject::connect(&bookmarks, &BookmarkModel::copySaved, [this](bool good, const QString& why, const QString&) {
            ++copies;
            ok = good;
            reason = why;
        });
        QObject::connect(r.view, &View::textInfoChanged, [this] { ++opened; });
    }
    void save() {
        const int before = finished;
        bookmarks.save(false, r.notes.get());
        waitFor([&] { return finished > before && !bookmarks.saving() && r.notes->status() != QStringLiteral("saving"); }, "the save");
    }
    [[nodiscard]] PdfAnnotations read(const QString& path) const {
        auto reading = QpdfAnnotationReader::read(QpdfInspector::locate(), path, {});
        require(reading.ok, "The saved file is read.");
        return reading;
    }
    [[nodiscard]] QByteArray hash() const {
        QFile file{pdf};
        require(file.open(QIODevice::ReadOnly), "read");
        return QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256);
    }
};

void checkSaveWhileDrawing() {
    SavingReader s;
    Reader& r = s.r;
    r.pen(View::PencilTool, Qt::blue, 8);
    r.drag({r.at(0.2, 0.4), r.at(0.6, 0.4)});
    s.bookmarks.addBookmark(-1, false, QStringLiteral("while drawing"), {{QStringLiteral("page"), 1}});
    // A line whose button is still down when Save is pressed.
    r.mouse(QEvent::MouseButtonPress, r.at(0.2, 0.6));
    for (int i = 1; i <= 8; ++i) r.mouse(QEvent::MouseMove, r.at(0.2 + 0.05 * i, 0.6));

    const QPointF first = r.at(0.4, 0.4);
    const QPointF second = r.at(0.4, 0.6);
    const auto zoom = r.view->zoom();
    const auto top = r.view->contentY();
    const int texts = s.opened;
    s.bookmarks.save(false, r.notes.get());
    bool held = false;
    // From the first moment until long after, both lines are there in every frame.
    int frames = 0;
    QDeadlineTimer after{QDeadlineTimer::Forever};
    QDeadlineTimer limit{30000};
    while (!after.hasExpired()) {
        require(!limit.hasExpired(), "Timed out: the save");
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        const QImage image = r.window.grabWindow();
        ++frames;
        if (r.notes->status() == QStringLiteral("saving")) {
            held = true;
            require(!r.notes->editable() && r.notes->canEdit(), "Nothing changes during a save, and the buttons stay.");
        }
        for (const QPointF at : {first, second}) {
            const QColor seen = image.pixelColor((at * image.devicePixelRatio()).toPoint());
            require(near(seen, Qt::blue, 40), "Frame " + std::to_string(frames) + " of the save shows " + hex(seen));
        }
        if (after.isForever() && s.finished == 1 && r.notes->status() == QStringLiteral("ready")) after = QDeadlineTimer{1500};
    }
    r.mouse(QEvent::MouseButtonRelease, r.at(0.6, 0.6));
    require(s.ok, "Saved: " + s.reason.toStdString());
    require(held && frames > 10, "The window was watched.");
    require(r.notes->unsavedCount() == 0 && s.bookmarks.unsavedCount() == 0, "Everything is in the PDF.");
    require(s.read(s.pdf).annotations.size() == 2, "Both lines are in the PDF.");
    require(r.view->zoom() == zoom && r.view->contentY() == top && r.view->currentPage() == 1, "The place in the book is kept.");
    require(r.view->tool() == View::PencilTool, "And the tool.");
    require(s.opened == texts, "The book did not open again.");

    // The page is the saved one now: rubbing a line out uncovers the paper.
    r.view->setProperty("eraserSize", 20);
    r.view->setTool(View::EraserTool);
    r.drag({r.at(0.35, 0.4), r.at(0.45, 0.4)});
    settle(800);
    require(near(r.pixel(first), Qt::white, 6), "A saved line can be erased: " + hex(r.pixel(first)));
    require(near(r.pixel(second), Qt::blue, 40), "The other stays.");
    require(r.notes->undo(), "Undo.");
    settle(800);
    require(near(r.pixel(first), Qt::blue, 40), "And comes back.");
    r.view->setTool(View::PencilTool);
    r.drag({r.at(0.2, 0.75), r.at(0.6, 0.75)});
    s.save();
    require(s.ok && s.read(s.pdf).annotations.size() == 3, "A second save: " + s.reason.toStdString());
    require(r.notes->count() == 3 && r.notes->unsavedCount() == 0, "Three, all saved.");
}

void checkFailedSave() {
    SavingReader s;
    Reader& r = s.r;
    r.pen(View::PencilTool, Qt::blue, 8);
    r.drag({r.at(0.2, 0.4), r.at(0.6, 0.4)});
    const QByteArray before = s.hash();
    {
        // Another program has the file open without sharing it.
        QFile::setPermissions(s.pdf, QFile::ReadOwner | QFile::ReadUser);
        s.save();
        QFile::setPermissions(s.pdf, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser);
    }
    require(!s.ok && s.hash() == before, "A read-only file is left alone.");
    require(r.notes->editable() && r.notes->unsavedCount() == 1 && r.notes->canUndo(), "The work and its undo stay.");
    r.drag({r.at(0.2, 0.6), r.at(0.6, 0.6)});
    require(r.notes->count() == 2, "Drawing goes on.");
    s.save();
    require(s.ok && s.read(s.pdf).annotations.size() == 2, "Then it saves: " + s.reason.toStdString());
}

void checkRepliesAndCopies() {
    SavingReader s;
    Reader& r = s.r;
    r.pen(View::PencilTool, Qt::blue, 8);
    r.drag({r.at(0.2, 0.4), r.at(0.6, 0.4)});
    r.notes->select({r.notes->editor().all().front()->id});
    const QString id = r.notes->selection().front();
    require(r.notes->setContents(id, QStringLiteral("ملاحظة")) && !r.notes->reply(id, QStringLiteral("جواب")).isEmpty(), "A note and a reply.");
    const QByteArray before = s.hash();
    for (const bool flatten : {false, true}) {
        const QString copy = r.folder.filePath(flatten ? QStringLiteral("flat.pdf") : QStringLiteral("copy.pdf"));
        const int had = s.copies;
        s.bookmarks.saveCopy(QUrl::fromLocalFile(copy), false, r.notes.get(), flatten);
        require(r.notes->canEdit(), "A copy does not hold up the book for long.");
        waitFor([&] { return s.copies > had; }, "the copy");
        require(s.ok, "Copied: " + s.reason.toStdString());
        require(s.read(copy).annotations.size() == (flatten ? 0U : 2U), "The copy has the comments, or has them in its pages.");
    }
    require(s.hash() == before && r.notes->unsavedCount() == 2, "The book itself is as it was.");
    s.save();
    require(s.ok && r.notes->selection() == QStringList{id}, "What was selected still is.");
}

// The book is closed and opened again while its save is running.
// Each save keeps what a reviewer said, so the PDF knows every status there was.
void checkReviewHistory() {
    SavingReader s;
    Reader& r = s.r;
    r.pen(View::PencilTool, Qt::blue, 8);
    r.drag({r.at(0.2, 0.4), r.at(0.6, 0.4)});
    const QString id = QString::fromStdString(r.notes->editor().all().front()->id);
    for (const char* status : {"accepted", "rejected"}) {
        require(r.notes->setReviewStatus(QString::fromLatin1(status), id), "A status.");
        s.save();
        require(s.ok, "Saved: " + s.reason.toStdString());
    }
    require(r.notes->setCheckmark(true, id), "A checkmark that is not saved.");
    QStringList said;
    QObject::connect(r.notes.get(), &AnnotationDocument::reviewHistoryReady, r.view, [&](const QString& about, const QVariantList& marks) {
        if (about == id) for (const QVariant& mark : marks) said << mark.toMap().value(QStringLiteral("state")).toString();
    });
    r.notes->askReviewHistory(id);
    waitFor([&] { return !said.isEmpty(); }, "the review history");
    require(said == QStringList({QStringLiteral("accepted"), QStringLiteral("rejected"), QStringLiteral("marked")}), "All three in order: " + said.join(u' ').toStdString());
}

void checkReopenedDuringSave() {
    SavingReader s;
    Reader& r = s.r;
    r.pen(View::PencilTool, Qt::blue, 8);
    r.drag({r.at(0.2, 0.4), r.at(0.6, 0.4)});
    waitFor([&] { return !r.notes->editor().hasUnstored(); }, "storing");
    s.bookmarks.save(false, r.notes.get());
    settle(60);
    s.bookmarks.attach(s.pdf, r.view->outline());
    waitFor([&] { return r.notes->status() != QStringLiteral("saving") && !s.bookmarks.busy()
                         && s.bookmarks.status() != QStringLiteral("loading"); }, "the save");
    require(r.notes->editable() && r.notes->unsavedCount() == 0 && r.notes->count() == 1, "The comments are free again and saved.");
    require(s.read(s.pdf).annotations.size() == 1, "The line is in the PDF once.");
}

// The tab is closed while the save runs: it closes when that is done, and stays when it failed.
void checkClosedDuringSave() {
    SavingReader s;
    Reader& r = s.r;
    const auto id = r.controller->data(r.controller->index(0), ReaderController::SessionIdRole).toULongLong();
    r.controller->holdOpen(id);
    r.controller->closeAll();
    require(r.controller->rowCount() == 1 && r.controller->held(), "It waits.");
    r.controller->letClose(id, false);
    require(r.controller->rowCount() == 1 && !r.controller->held(), "A failed save keeps the book open.");
    r.controller->holdOpen(id);
    r.controller->closeActive();
    r.view->setSessionId(0);
    r.controller->letClose(id, true);
    require(r.controller->rowCount() == 0, "Saved, it closes.");
}

// Another save or a copy asked for while the saved comments are still being read,
// and words typed in that time.
void checkAskedAgainTooSoon() {
    SavingReader s;
    Reader& r = s.r;
    r.pen(View::PencilTool, Qt::blue, 8);
    r.drag({r.at(0.2, 0.4), r.at(0.6, 0.4)});
    const QString id = QString::fromStdString(r.notes->editor().all().front()->id);
    const QString copy = r.folder.filePath(QStringLiteral("copy.pdf"));
    bool held = true;
    QObject::connect(&s.bookmarks, &BookmarkModel::saveFinished, r.view, [&, asked = false](bool, const QString&, bool, int, int, int) mutable {
        if (std::exchange(asked, true)) return;
        s.bookmarks.saveCopy(QUrl::fromLocalFile(copy), false, r.notes.get(), false);
        held = held && r.notes->status() == QStringLiteral("saving");
        s.bookmarks.save(false, r.notes.get());
        held = held && r.notes->status() == QStringLiteral("saving") && !r.notes->editable();
        require(r.notes->setContents(id, QStringLiteral("كتب أثناء الحفظ")), "Words are taken during a save.");
        r.notes->reply(id, QStringLiteral("and a reply"));
        r.view->addText(0, 0.3, 0.7, QStringLiteral("typed"), 12);
    });
    s.bookmarks.save(false, r.notes.get());
    waitFor([&] { return s.finished > 0 && !r.notes->isSaving() && !s.bookmarks.saving() && r.notes->count() == 3; }, "the words");
    require(held, "Neither lets go of the running save.");
    require(r.notes->info(id).value(QStringLiteral("contents")).toString() == QStringLiteral("كتب أثناء الحفظ"), "The note has the words.");
    s.save();
    require(s.ok && s.read(s.pdf).annotations.size() == 3, "And the next save writes them: " + s.reason.toStdString());
}

// The first line of a book, still being drawn when Save is pressed, counts.
void checkOnlyAnUnfinishedLine() {
    SavingReader s;
    Reader& r = s.r;
    r.pen(View::PencilTool, Qt::blue, 8);
    r.mouse(QEvent::MouseButtonPress, r.at(0.2, 0.6));
    for (int i = 1; i <= 8; ++i) r.mouse(QEvent::MouseMove, r.at(0.2 + 0.05 * i, 0.6));
    require(r.notes->saveCounts().value(QStringLiteral("added")).toInt() == 0, "Nothing yet.");
    r.notes->finishDrawing();
    require(r.notes->saveCounts().value(QStringLiteral("added")).toInt() == 1, "Now it is a comment.");
    s.save();
    require(s.ok && s.read(s.pdf).annotations.size() == 1, "It is in the PDF.");
}

// The comments cannot be read back after a save: the page shows them once.
void checkUnreadableAfterSave() {
    SavingReader s;
    Reader& r = s.r;
    r.pen(View::MarkerTool, Qt::yellow, 12);
    r.drag({r.at(0.2, 0.4), r.at(0.6, 0.4)});
    const QString id = QString::fromStdString(r.notes->editor().all().front()->id);
    QObject::connect(&s.bookmarks, &BookmarkModel::saveFinished, r.view, [&] {
        sqlite3* db = nullptr;
        require(sqlite3_open(r.folder.filePath(QStringLiteral("library.sqlite3")).toUtf8().constData(), &db) == SQLITE_OK, "open");
        atlas::storage::execute(db, "ALTER TABLE annotation_pdf_versions RENAME TO gone");
        sqlite3_close(db);
        r.notes->reply(id, QStringLiteral("typed meanwhile"));
    });
    s.bookmarks.save(false, r.notes.get());
    waitFor([&] { return s.finished > 0 && !r.notes->isSaving(); }, "the save");
    require(s.ok && r.notes->status() == QStringLiteral("storageError") && r.notes->editor().all(true).empty(),
            "Atlas draws nothing over the page.");
    require(s.read(s.pdf).annotations.size() == 1, "The line is in the PDF.");
    require(r.notes->storing() && r.notes->notStored(), "The reply is kept, and closing asks about it.");
    sqlite3* db = nullptr;
    require(sqlite3_open(r.folder.filePath(QStringLiteral("library.sqlite3")).toUtf8().constData(), &db) == SQLITE_OK, "open");
    atlas::storage::execute(db, "ALTER TABLE gone RENAME TO annotation_pdf_versions");
    sqlite3_close(db);
    r.notes->retryStore();
    waitFor([&] { return r.notes->status() == QStringLiteral("ready") && !r.notes->storing(); }, "the second try");
    require(r.notes->count() == 2 && r.notes->unsavedCount() == 1 && !r.notes->notStored(), "The comment and its reply are back.");
}

} // namespace

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    QGuiApplication app{argc, argv};
    QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR") + QStringLiteral("/Fonts/arial.ttf"));
    int failed = 0;
    const std::pair<const char*, void (*)()> checks[] = {{"while drawing", checkSaveWhileDrawing}, {"failed", checkFailedSave},
                                                         {"copies", checkRepliesAndCopies}, {"review history", checkReviewHistory}, {"reopened", checkReopenedDuringSave},
                                                         {"closed", checkClosedDuringSave}, {"asked again", checkAskedAgainTooSoon},
                                                         {"first line", checkOnlyAnUnfinishedLine}, {"unreadable", checkUnreadableAfterSave}};
    for (const auto& [name, check] : checks) {
        try {
            check();
            std::cout << name << " passed" << std::endl;
        } catch (const std::exception& error) {
            std::cerr << "Save in the app failed (" << name << "): " << error.what() << '\n';
            ++failed;
        }
    }
    return failed == 0 ? 0 : 1;
}
