// Which book a file is: a book follows its file, and its bookmarks never land on
// another book. Real files, a real profile database and the real library scan.

#include "app/annotations/AnnotationService.h"
#include "app/annotations/SqliteAnnotationStore.h"
#include "app/bookmarks/BookmarkModel.h"
#include "app/bookmarks/BookmarkService.h"
#include "app/document/DocumentCapabilityCheck.h"
#include "app/document/PdfFileId.h"
#include "app/index/LibraryIngestionService.h"
#include "app/index/LibraryScanService.h"
#include "app/index/LibraryScanner.h"
#include "app/index/NativeFileIdentityProvider.h"
#include "app/index/NativeLibraryEnumerator.h"
#include "app/index/QtPdfDocumentInspector.h"
#include "app/index/SqliteLibraryIndex.h"
#include "app/reader/DocumentTextWorker.h"
#include "app/storage/ReplaceFile.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QPdfDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QUuid>

#include <atomic>
#include <functional>
#include <iostream>
#include <stdexcept>

using namespace atlas;
using app::BookmarkModel;
using app::BookmarkService;

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

std::filesystem::path fsPath(const QString& path) { return std::filesystem::path{path.toStdU16String()}; }

QByteArray bytes(const QString& path) {
    QFile file{path};
    require(file.open(QIODevice::ReadOnly), "read " + path.toStdString());
    return file.readAll();
}

struct Profile final {
    QTemporaryDir dir;
    std::filesystem::path database{fsPath(dir.filePath(QStringLiteral("profile/library.sqlite3")))};
    int scans{1};

    QString at(const QString& name) const { return dir.filePath(name); }
    QString put(const char* fixture, const QString& name) const {
        const QString target = at(name);
        QDir{}.mkpath(QFileInfo{target}.absolutePath());
        QFile::remove(target);
        require(QFile::copy(QStringLiteral(ATLAS_FIXTURE_DIR "/") + QString::fromLatin1(fixture), target), "copy fixture");
        QFile::setPermissions(target, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser);
        return target;
    }
    index::LibraryIngestionSummary scan(const QStringList& folders) {
        index::SqliteLibraryIndex library{database};
        std::vector<index::LibraryScanRoot> roots;
        for (const QString& folder : folders) {
            const std::string id = "root:" + folder.toStdString();
            const auto known = library.roots();
            if (std::none_of(known.begin(), known.end(), [&](const auto& root) { return root.id == id; }))
                library.registerRoot({id, fsPath(at(folder)), index::LibraryRootAvailability::available});
            roots.push_back({id, fsPath(at(folder))});
        }
        const index::LibraryScanner scanner{std::make_shared<index::NativeLibraryEnumerator>()};
        const index::NativeFileIdentityProvider identities;
        const index::LibraryScanService service{scanner, library, identities};
        const index::QtPdfDocumentInspector inspector;
        const index::LibraryIngestionService ingestion{service, library, inspector,
            [] { return QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString(); }};
        const std::atomic_bool cancelled{false};
        return ingestion.ingest(roots, cancelled, 1000 * scans++);
    }
    std::vector<index::LibraryRecord> books() const { return index::SqliteLibraryIndex{database}.allRecords(); }
};

// The book as the reader sees it: what is open, and its bookmarks.
struct Reader final {
    BookmarkService service;
    BookmarkModel model;

    explicit Reader(const Profile& profile, const QString& path) : service{profile.database} {
        model.setService(&service);
        QPdfDocument document;
        document.load(path);
        require(document.status() == QPdfDocument::Status::Ready, "The PDF opens.");
        model.attach(path, app::readOutline(document, bytes(path), {}), document.pageCount());
        settle();
    }
    void settle() {
        QElapsedTimer timer;
        timer.start();
        while ((model.status() == QStringLiteral("loading") || model.busy() || model.saving()) && timer.elapsed() < 30000)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    void add(const QString& title) {
        model.addBookmark(-1, false, title, {{QStringLiteral("page"), 0}, {QStringLiteral("fx"), 0.1}, {QStringLiteral("fy"), 0.2}});
        settle();
    }
    QStringList titles() {
        model.expandAll();
        QStringList out;
        for (int row = 0; row < model.rowCount(); ++row) out << model.data(model.index(row), BookmarkModel::TitleRole).toString();
        return out;
    }
};

void checkRenamedThenOpened() {
    Profile profile;
    const QString first = profile.put("A003_outlines_links.pdf", QStringLiteral("b.pdf"));
    { Reader reader{profile, first}; reader.add(QStringLiteral("my mark")); }
    const QString second = profile.at(QStringLiteral("مجلد/c.pdf"));
    QDir{}.mkpath(QFileInfo{second}.absolutePath());
    require(QFile::rename(first, second), "rename");
    Reader reader{profile, second};
    require(reader.model.status() == QStringLiteral("editable") && reader.titles().contains(QStringLiteral("my mark")),
            "A renamed book opened directly still has its bookmarks.");
    require(profile.books().size() == 1, "It is one book, not two.");
}

void checkRenamedScannedThenOpened() {
    Profile profile;
    const QString first = profile.put("A003_outlines_links.pdf", QStringLiteral("Books/b.pdf"));
    profile.scan({QStringLiteral("Books")});
    { Reader reader{profile, first}; reader.add(QStringLiteral("my mark")); }
    require(QFile::rename(first, profile.at(QStringLiteral("Books/c.pdf"))), "rename");
    require(profile.scan({QStringLiteral("Books")}).reconciliationProposalsAdded == 1, "The scan offers the move.");
    { Reader reader{profile, profile.at(QStringLiteral("Books/c.pdf"))};
      require(reader.titles().contains(QStringLiteral("my mark")), "Opening it first does not lose the bookmarks."); }
    profile.scan({QStringLiteral("Books")});
    index::SqliteLibraryIndex library{profile.database};
    const auto offers = library.reconciliationProposals();
    require(std::none_of(offers.begin(), offers.end(), [](const auto& p) { return p.state == index::ReconciliationProposalState::pending; }),
            "The offer is gone: the book has moved already.");
    require(profile.books().size() == 1 && profile.books().front().availability == document::Availability::available, "One book, there to open.");
}

void checkMoveOfferSurvivesScans() {
    Profile profile;
    const QString first = profile.put("A003_outlines_links.pdf", QStringLiteral("Books/b.pdf"));
    profile.scan({QStringLiteral("Books")});
    require(QFile::rename(first, profile.at(QStringLiteral("Books/c.pdf"))), "rename");
    profile.scan({QStringLiteral("Books")});
    profile.scan({QStringLiteral("Books")});
    {
        index::SqliteLibraryIndex library{profile.database};
        library.applyReconciliation(library.reconciliationProposals().front().id);
    }
    require(profile.books().size() == 1 && profile.books().front().source.filename() == "c.pdf", "Apply works after another scan.");
}

void checkAnotherBookInItsPlace() {
    for (const QString& answer : {QStringLiteral("another"), QStringLiteral("same")}) {
        Profile profile;
        const QString path = profile.put("A003_outlines_links.pdf", QStringLiteral("Books/notes.pdf"));
        profile.scan({QStringLiteral("Books")});
        std::string before;
        { Reader reader{profile, path}; reader.add(QStringLiteral("my mark")); before = reader.model.documentId().toStdString(); }
        profile.put("A020_annotations.pdf", QStringLiteral("Books/notes.pdf"));
        profile.scan({QStringLiteral("Books")});
        Reader reader{profile, path};
        require(reader.model.statusReason() == QStringLiteral("differentBook") && reader.model.documentId().isEmpty() &&
                    !reader.titles().contains(QStringLiteral("my mark")),
                "Another book in the file: nothing of the first shows, and the reader is asked. " + reader.model.statusReason().toStdString());
        reader.model.answerDifferentBook(answer);
        reader.settle();
        require(reader.model.status() == QStringLiteral("editable"), "Answered.");
        const bool same = answer == QStringLiteral("same");
        require(reader.titles().contains(QStringLiteral("my mark")) == same, "Its bookmarks follow the answer.");
        require((reader.model.documentId().toStdString() == before) == same, "So does its record.");
        bookmarks::SqliteBookmarkOverlay overlay{profile.database};
        const auto kept = overlay.load(before).nodes;
        require(std::any_of(kept.begin(), kept.end(), [](const auto& node) { return node.title == "my mark"; }), "The bookmark is never lost.");
        const auto books = profile.books();
        require(books.size() == (same ? 1u : 2u), "Two books only when there are two.");
        if (!same)
            for (const auto& book : books)
                require((book.id == before) == (book.availability == document::Availability::missing), "The earlier one shows as missing.");
    }
}

void checkBookThatWasOnlyRead() {
    Profile profile;
    const QString path = profile.put("A003_outlines_links.pdf", QStringLiteral("a.pdf"));
    { Reader reader{profile, path}; }
    profile.put("A001_simple_text.pdf", QStringLiteral("a.pdf"));
    Reader reader{profile, path};
    require(reader.model.status() == QStringLiteral("editable") && reader.titles().isEmpty(),
            "With no work of the reader's there is nothing to ask.");
}

void checkSavedByAnotherProgram() {
    Profile profile;
    const QString path = profile.put("A003_outlines_links.pdf", QStringLiteral("Books/a.pdf"));
    profile.scan({QStringLiteral("Books")});
    { Reader reader{profile, path}; reader.add(QStringLiteral("my mark")); }
    // As most programs save: a new file beside it, then in its place.
    const QString next = path + QStringLiteral(".tmp");
    QProcess qpdf;
    qpdf.start(app::QpdfInspector::locate(), {QStringLiteral("--object-streams=generate"), path, next});
    require(qpdf.waitForFinished(30000) && qpdf.exitCode() == 0, "Another program saves it.");
    require(QFile::remove(path) && QFile::rename(next, path), "in its place");
    profile.scan({QStringLiteral("Books")});
    require(profile.books().size() == 1 && profile.books().front().availability == document::Availability::available,
            "A book another program saved is not missing.");
    Reader reader{profile, path};
    require(reader.model.status() == QStringLiteral("editable") && reader.titles().contains(QStringLiteral("my mark")), "And it is the same book.");
}

void checkSavedByAtlas() {
    Profile profile;
    const QString path = profile.put("A003_outlines_links.pdf", QStringLiteral("Books/a.pdf"));
    profile.scan({QStringLiteral("Books")});
    {
        Reader reader{profile, path};
        reader.add(QStringLiteral("my mark"));
        reader.model.save(false);
        reader.settle();
        require(reader.model.unsavedCount() == 0, "Saved.");
    }
    const auto after = profile.scan({QStringLiteral("Books")});
    require(after.reconciliationProposalsAdded == 0 && profile.books().size() == 1 &&
                profile.books().front().availability == document::Availability::available,
            "A book Atlas saved is still there after the next scan.");
}

void checkFolderInsideFolder() {
    for (const bool innerFirst : {false, true}) {
        Profile profile;
        profile.put("A003_outlines_links.pdf", QStringLiteral("Books/a.pdf"));
        const QString inner = profile.put("A001_simple_text.pdf", QStringLiteral("Books/Fiqh/b.pdf"));
        const QStringList both{QStringLiteral("Books"), QStringLiteral("Books/Fiqh")};
        profile.scan({both.at(innerFirst ? 1 : 0)});
        profile.scan(both);
        require(profile.books().size() == 2, "A folder inside a folder adds nothing twice.");
        const index::SqliteLibraryIndex library{profile.database};
        require(library.recordsForRoot("root:Books").size() == 2 && library.recordsForRoot("root:Books/Fiqh").size() == 1,
                "Each folder shows every book in it.");
        Reader reader{profile, inner};
        require(reader.model.status() == QStringLiteral("editable"), "Its bookmarks can be changed.");
    }
}

// Profiles from before: two records of one file.
void checkDoubledRecords() {
    Profile profile;
    const QString path = profile.put("A003_outlines_links.pdf", QStringLiteral("Books/a.pdf"));
    { Reader reader{profile, path}; reader.add(QStringLiteral("my mark")); }
    {
        index::SqliteLibraryIndex library{profile.database};
        library.registerRoot({"other", fsPath(profile.at(QStringLiteral("Books"))), index::LibraryRootAvailability::available});
        library.upsertRecord({"double", fsPath(path), "", "", document::Availability::available}, "other");
        require(library.allRecords().size() == 2, "Doubled.");
    }
    Reader reader{profile, path};
    require(reader.model.status() == QStringLiteral("editable") && reader.titles().contains(QStringLiteral("my mark")),
            "The record with the reader's work stays.");
    require(profile.books().size() == 1, "The empty one goes.");
}

void checkNames() {
    Profile profile;
    profile.put("A001_simple_text.pdf", QStringLiteral("Books/one.pdf"));
    profile.put("A003_outlines_links.pdf", QStringLiteral("Books/two.PDF"));
    profile.put("A001_simple_text.pdf", QStringLiteral("Books/كتاب.الجزء"));
    const auto summary = profile.scan({QStringLiteral("Books")});
    require(summary.rootFailures == 0 && summary.documentsAdded == 2, "A name ending in Arabic letters does not stop the scan.");
}

void checkChangedContent() {
    Profile profile;
    const QString path = profile.at(QStringLiteral("Books/half.pdf"));
    QDir{}.mkpath(QFileInfo{path}.absolutePath());
    const QByteArray whole = bytes(QStringLiteral(ATLAS_FIXTURE_DIR "/A003_outlines_links.pdf"));
    { QFile file{path}; require(file.open(QIODevice::WriteOnly) && file.write(whole.first(300)) == 300, "half a download"); }
    profile.scan({QStringLiteral("Books")});
    require(profile.books().front().availability == document::Availability::unreadable, "Half a file cannot be read.");
    { QFile file{path}; require(file.open(QIODevice::WriteOnly) && file.write(whole) == whole.size(), "the rest"); }
    profile.scan({QStringLiteral("Books")});
    require(profile.books().size() == 1 && profile.books().front().availability == document::Availability::available,
            "Once the download is complete, the next scan opens it.");
}

void checkLinkedFolder() {
#ifdef Q_OS_WIN
    Profile profile;
    profile.put("A001_simple_text.pdf", QStringLiteral("Real/one.pdf"));
    QProcess link;
    link.start(QStringLiteral("cmd"), {QStringLiteral("/c"), QStringLiteral("mklink"), QStringLiteral("/J"),
                                       QDir::toNativeSeparators(profile.at(QStringLiteral("Link"))),
                                       QDir::toNativeSeparators(profile.at(QStringLiteral("Real")))});
    require(link.waitForFinished(10000) && link.exitCode() == 0, "junction");
    require(profile.scan({QStringLiteral("Link")}).documentsAdded == 1, "A library folder may be a link to another place.");
    QDir{}.rmdir(profile.at(QStringLiteral("Link")));
#endif
}

void checkReplaceFile() {
    Profile profile;
    const QString target = profile.put("A003_outlines_links.pdf", QStringLiteral("a.pdf"));
    const QString next = profile.put("A001_simple_text.pdf", QStringLiteral("next.tmp"));
    const QByteArray wanted = bytes(next);
    require(app::replaceFile(target, next) && bytes(target) == wanted, "Replaced.");
    require(QDir{profile.dir.path()}.entryList(QDir::Files) == QStringList{QStringLiteral("a.pdf")}, "Nothing is left beside it.");
    require(!app::replaceFile(target, profile.at(QStringLiteral("not there"))) && bytes(target) == wanted, "A failure leaves the file in place.");
    // As if the PC stopped between the two steps.
    require(QFile::rename(target, target + QStringLiteral(".atlas-previous")), "set aside");
    require(app::returnSetAsideFile(target) && bytes(target) == wanted, "The file comes back to its place.");
}

void checkFileId() {
    const auto id = [](const char* name) { return app::pdfFileId(QStringLiteral(ATLAS_FIXTURE_DIR "/") + QString::fromLatin1(name)); };
    require(!id("A003_outlines_links.pdf").empty() && id("A003_outlines_links.pdf") != id("A020_annotations.pdf"), "Two books, two IDs.");
    Profile profile;
    const QString path = profile.put("A003_outlines_links.pdf", QStringLiteral("a.pdf"));
    for (const auto* streams : {"disable", "generate"}) {
        const QString next = profile.at(QStringLiteral("%1.pdf").arg(QLatin1String(streams)));
        QProcess qpdf;
        qpdf.start(app::QpdfInspector::locate(), {QStringLiteral("--linearize"), QStringLiteral("--object-streams=%1").arg(QLatin1String(streams)), path, next});
        require(qpdf.waitForFinished(30000) && qpdf.exitCode() == 0, "qpdf");
        require(app::pdfFileId(next) == app::pdfFileId(path), "The lasting half stays, with a table or a stream.");
    }
}

} // namespace

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app{argc, argv};
    struct Check { const char* name; void (*run)(); };
    int failed = 0;
    for (const auto& [name, run] : {Check{"renamed then opened", checkRenamedThenOpened}, Check{"renamed, scanned, opened", checkRenamedScannedThenOpened},
             Check{"move offer survives scans", checkMoveOfferSurvivesScans}, Check{"another book in its place", checkAnotherBookInItsPlace},
             Check{"only read", checkBookThatWasOnlyRead}, Check{"saved by another program", checkSavedByAnotherProgram},
             Check{"saved by Atlas", checkSavedByAtlas}, Check{"folder inside folder", checkFolderInsideFolder},
             Check{"doubled records", checkDoubledRecords}, Check{"names", checkNames}, Check{"changed content", checkChangedContent},
             Check{"linked folder", checkLinkedFolder}, Check{"replace file", checkReplaceFile}, Check{"file id", checkFileId}}) {
        try {
            run();
        } catch (const std::exception& error) {
            std::cerr << name << ": " << error.what() << '\n';
            ++failed;
        }
    }
    if (failed == 0) std::cout << "Book identity passed.\n";
    return failed == 0 ? 0 : 1;
}
