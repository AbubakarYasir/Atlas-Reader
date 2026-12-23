// N6.5: comments saved into a PDF and back (ADR-0012). Copies of the fixtures in
// a real profile: every kind on every page, whatever its rotation or crop box,
// must come back the same, look in the PDF as it looked in Atlas, and leave
// everything else in the file alone. A failure at any step changes nothing.

#include "app/annotations/AnnotationPainter.h"
#include "app/annotations/SqliteAnnotationStore.h"
#include "app/bookmarks/BookmarkService.h"
#include "app/bookmarks/OutlineSafeSave.h"
#include "app/bookmarks/SqliteBookmarkOverlay.h"
#include "app/document/DocumentCapabilityCheck.h"
#include "app/document/QpdfAnnotationReader.h"
#include "app/document/QpdfOutlineWriter.h"
#include "app/index/SqliteLibraryIndex.h"
#include "app/reader/DocumentTextWorker.h"
#include "core/annotations/AnnotationReconcile.h"
#include "core/bookmarks/Reconcile.h"
#include "core/bookmarks/BookmarkEditor.h"
#include "core/bookmarks/LocationEnvelope.h"
#include "RandomEdits.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPdfDocument>
#include <QPdfDocumentRenderOptions>
#include <QProcess>
#include <QSet>
#include <QTemporaryDir>
#include <QUuid>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>

namespace {

using namespace atlas::annotations;
using atlas::app::PdfAnnotations;
using atlas::app::QpdfAnnotationReader;
using atlas::app::SafeSaveInput;
using atlas::app::SafeSaveOutcome;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

std::filesystem::path fsPath(const QString& path) { return std::filesystem::path{path.toStdU16String()}; }
std::string newId() { return QUuid::createUuid().toString(QUuid::Id128).toStdString(); }

QByteArray sha(const QString& path) {
    QFile file{path};
    if (!file.open(QIODevice::ReadOnly)) return {};
    return QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256);
}

struct Book final {
    QTemporaryDir dir;
    QString pdf;
    QString password;
    std::unique_ptr<atlas::bookmarks::SqliteBookmarkOverlay> outline;
    std::unique_ptr<SqliteAnnotationStore> store;
    AnnotationEditor editor{"doc"};
    ReconcileResult lastReading;
    bool readAgain{false};
    bool withBookmark{false}; // the save also has a new bookmark and a bold one

    explicit Book(const QString& source, QString pass = {}) : password{std::move(pass)} {
        require(dir.isValid(), "temporary folder");
        QDir{}.mkpath(dir.filePath(QStringLiteral("books")));
        pdf = dir.filePath(QStringLiteral("books/كتاب البحث.pdf"));
        require(QFile::copy(source, pdf), "copy " + source.toStdString());
        QFile::setPermissions(pdf, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser);
        const auto database = fsPath(dir.filePath(QStringLiteral("library.sqlite3")));
        {
            atlas::index::SqliteLibraryIndex index{database};
            index.registerOpenedFile("doc", fsPath(pdf));
        }
        outline = std::make_unique<atlas::bookmarks::SqliteBookmarkOverlay>(database);
        store = std::make_unique<SqliteAnnotationStore>(database);
        open();
    }
    [[nodiscard]] PdfAnnotations read(const QString& path) const {
        const auto reading = QpdfAnnotationReader::read(atlas::app::QpdfInspector::locate(), path, password);
        require(reading.ok, "qpdf reads the comments: " + reading.error.toStdString());
        return reading;
    }
    // As the app does it: the PDF is read only when it is not the one known.
    void open() {
        auto snapshot = store->load("doc");
        const auto revision = atlas::app::fileRevision(pdf);
        readAgain = snapshot.source.revision != revision;
        if (readAgain) {
            const auto reading = read(pdf);
            lastReading = reconcile(snapshot.stored, reading.annotations, newId);
            store->replace("doc", snapshot.stored.revision,
                           {lastReading.annotations, lastReading.pdfVersions, {revision, reading.fileId, reading.pageCount}, {}});
        }
        editor = AnnotationEditor{"doc"};
        auto stored = store->load("doc").stored;
        require(editor.load(std::move(stored)).ok, "the stored comments load");
        editor.setClock([] { return std::string{"2026-12-22T08:15:30Z"}; });
    }
    void unlockAll() {
        std::vector<std::string> locked;
        for (const Annotation* a : editor.all(true)) {
            if (a->locked) locked.push_back(a->id);
        }
        if (!locked.empty()) run(editor.setLocked(locked, false));
    }
    void run(const EditResult& result) {
        require(result.ok, "edit refused: " + result.reason);
        const auto change = editor.unstored();
        require(editor.confirm(change.sequence, store->apply("doc", editor.revision(), change)), "stored");
    }
    std::string add(Annotation a) {
        a.id = newId();
        a.author = "أبو بكر";
        a.subject = "مقدمة (1)";
        a.review = {std::string{reviewStatuses[static_cast<std::size_t>(a.kind) % reviewStatuses.size()]}, "سعيد (1)", "2026-12-22T08:00:00Z",
                    a.kind != Kind::ink, a.kind != Kind::ink ? "Sara" : "", a.kind != Kind::ink ? "2026-12-22T09:00:00Z" : ""};
        const std::string id = a.id;
        run(editor.add(std::move(a)));
        return id;
    }
    [[nodiscard]] SafeSaveInput input() const {
        SafeSaveInput in;
        in.path = pdf;
        in.password = password;
        in.documentId = "doc";
        QPdfDocument document;
        if (!password.isEmpty()) document.setPassword(password);
        document.load(pdf);
        QFile file{pdf};
        require(file.open(QIODevice::ReadOnly), "read");
        const auto base = atlas::app::baseFromOutline(atlas::app::readOutline(document, file.readAll(), password),
                                                      atlas::app::fileRevision(pdf));
        require(base.has_value(), "base from outline");
        static_cast<void>(outline->adoptBase("doc", *base));
        const auto overlay = outline->load("doc");
        atlas::bookmarks::BookmarkEditor bookmarks{"doc", overlay.nodes, overlay.base, overlay.revision};
        if (withBookmark) {
            const auto keep = [&](const atlas::bookmarks::EditResult& result) {
                require(result.ok, "bookmark refused: " + result.reason);
                bookmarks.confirm(outline->apply("doc", bookmarks.revision(), {result.change.upserts, result.change.removals, result.change.restores}));
            };
            atlas::bookmarks::LookChange bold;
            bold.bold = true;
            bold.color = 0xC00000;
            if (!overlay.nodes.empty()) keep(bookmarks.setLook({bookmarks.inOrder().front()->id}, bold));
            keep(bookmarks.create(std::nullopt, 0, "Atlas check", atlas::bookmarks::encodeUri("https://example.org")));
        }
        for (const auto* node : bookmarks.inOrder()) in.nodes.push_back(*node);
        in.base = overlay.base;
        in.overlayRevision = bookmarks.revision();
        in.backupRoot = fsPath(dir.filePath(QStringLiteral("backups")));
        in.comments = atlas::app::SaveComments{editor.saveSnapshot(), store.get()};
        return in;
    }
    SafeSaveOutcome save(const atlas::app::SafeSaveFault& fault = {}) {
        return atlas::app::saveOutlineSafely(*outline, input(), fault);
    }
};

QString fixture(const char* name) { return QStringLiteral(ATLAS_FIXTURE_DIR "/") + QString::fromLatin1(name); }

Annotation basic(Kind kind, std::uint32_t page, std::uint32_t color) {
    Annotation a;
    a.kind = kind;
    a.page = page;
    a.color = color;
    return a;
}

// One of each, spread over the page so none hides another.
std::vector<Annotation> everyKind(std::uint32_t page) {
    std::vector<Annotation> list;
    Annotation pen = basic(Kind::ink, page, 0xE5484DFF);
    pen.width = 3;
    pen.strokes = {Stroke{{{0.1, 0.1}, {0.15, 0.05}, {0.2, 0.12}, {0.28, 0.08}}, {}}, Stroke{{{0.12, 0.15}}, {}}};
    list.push_back(pen);
    Annotation pressed = basic(Kind::ink, page, 0x0B4FAEFF);
    pressed.width = 6;
    pressed.strokes = {Stroke{{{0.4, 0.1}, {0.5, 0.06}, {0.6, 0.13}}, {0.25F, 1.0F, 0.5F}}};
    list.push_back(pressed);
    Annotation marker = basic(Kind::highlight, page, 0xFFE500FF);
    marker.opacity = 0.6F;
    marker.quads = {quadFromRect({0.1, 0.2, 0.6, 0.23}), quadFromRect({0.1, 0.24, 0.4, 0.27})};
    marker.contents = "ملاحظة على السطر, and in English";
    list.push_back(marker);
    for (const auto& [kind, top] : {std::pair{Kind::underline, 0.32}, std::pair{Kind::strikeout, 0.37}, std::pair{Kind::squiggly, 0.42}}) {
        Annotation line = basic(kind, page, 0x28633AFF);
        line.quads = {quadFromRect({0.1, top, 0.6, top + 0.03})};
        list.push_back(line);
    }
    Annotation note = basic(Kind::note, page, 0xFFB300FF);
    note.rect = {0.75, 0.1, 0.79, 0.13};
    note.contents = "نوٹ: line one\nline two";
    note.text.icon = "Help";
    note.opacity = 0.5F;
    list.push_back(note);
    Annotation typed = basic(Kind::freeText, page, 0x131313FF);
    typed.rect = {0.1, 0.5, 0.5, 0.56};
    typed.fontSize = 14;
    typed.contents = "Typed words (a) \\ 100% that go on over the end of the first line";
    typed.text.align = TextAlign::justify;
    typed.text.flow = TextFlow::leftToRight;
    typed.text.spacing = 1.15F;
    typed.opacity = 0.6F;
    typed.width = 0;
    list.push_back(typed);
    Annotation arabic = typed;
    arabic.rect = {0.55, 0.5, 0.95, 0.56};
    arabic.contents = "كُتب بالعربية ٣٤";
    list.push_back(arabic);
    Annotation boxed = typed; // words in a drawn box
    boxed.rect = {0.65, 0.28, 0.95, 0.4};
    boxed.width = 1.5F;
    boxed.contents = "A text box keeps its line and wraps its words";
    list.push_back(boxed);
    Annotation line = basic(Kind::line, page, 0x8E24AAFF);
    line.width = 2;
    line.from = {0.1, 0.65};
    line.to = {0.45, 0.72};
    list.push_back(line);
    Annotation arrow = line;
    arrow.kind = Kind::arrow;
    arrow.toEnd = LineEnd::openArrow;
    arrow.from = {0.55, 0.72};
    arrow.to = {0.9, 0.65};
    list.push_back(arrow);
    Annotation box = basic(Kind::rectangle, page, 0x00897BFF);
    box.width = 4;
    box.opacity = 0.5F;
    box.rect = {0.1, 0.78, 0.4, 0.9};
    list.push_back(box);
    Annotation oval = box;
    oval.kind = Kind::ellipse;
    oval.rect = {0.55, 0.78, 0.9, 0.9};
    list.push_back(oval);
    Annotation filled = box;
    filled.rect = {0.42, 0.78, 0.53, 0.84};
    filled.fill = 0xFFED00FF;
    filled.dash = {4, 2.5F};
    list.push_back(filled);
    filled.kind = Kind::ellipse;
    filled.rect = {0.42, 0.85, 0.53, 0.9};
    filled.opacity = 1;
    filled.width = 2;
    filled.dash = {8, 3, 2, 3};
    list.push_back(filled);
    Annotation tilted = basic(Kind::rectangle, page, 0x6D4C41FF);
    tilted.width = 2;
    tilted.fill = 0xD7CCC8FF;
    tilted.rect = {0.44, 0.66, 0.54, 0.7};
    tilted.turn = 30;
    tilted.aspect = 0.77F;
    list.push_back(tilted);
    tilted.kind = Kind::ellipse;
    tilted.cloud = 1;
    tilted.width = 1;
    tilted.rect = {0.44, 0.58, 0.54, 0.62};
    tilted.turn = 285;
    list.push_back(tilted);
    Annotation slanted = typed; // words turned with their box
    slanted.rect = {0.04, 0.57, 0.24, 0.6};
    slanted.width = 1;
    slanted.fill = 0xFFFFFFFF;
    slanted.contents = "Turned گھمائے";
    slanted.turn = 340;
    slanted.aspect = 0.77F;
    list.push_back(slanted);
    Annotation broken = arrow;
    broken.from = {0.1, 0.75};
    broken.to = {0.45, 0.75};
    broken.dash = {3}; // one length: line and gap alike
    list.push_back(broken);
    Annotation five = basic(Kind::polygon, page, 0x3949ABFF);
    five.width = 2;
    five.fill = 0xC5CAE9FF;
    five.dash = {5, 2};
    five.strokes = {Stroke{{{0.69, 0.15}, {0.74, 0.19}, {0.72, 0.26}, {0.66, 0.26}, {0.64, 0.19}}, {}}};
    list.push_back(five);
    Annotation cloud = basic(Kind::polygon, page, 0xD81B60FF);
    cloud.cloud = 1;
    cloud.strokes = {Stroke{{{0.79, 0.16}, {0.93, 0.17}, {0.92, 0.25}, {0.8, 0.24}}, {}}};
    list.push_back(cloud);
    Annotation cloudy = basic(Kind::rectangle, page, 0x00897BFF);
    cloudy.cloud = 2;
    cloudy.fill = 0xE0F2F1FF;
    cloudy.rect = {0.66, 0.43, 0.8, 0.48};
    list.push_back(cloudy);
    cloudy.kind = Kind::ellipse;
    cloudy.cloud = 1;
    cloudy.locked = true;
    cloudy.rect = {0.83, 0.43, 0.94, 0.48};
    list.push_back(cloudy);
    Annotation path = basic(Kind::polyline, page, 0x6D4C41FF);
    path.width = 2;
    path.fill = 0xFFFFFFFF;
    path.fromEnd = LineEnd::circle;
    path.toEnd = LineEnd::closedArrow;
    path.strokes = {Stroke{{{0.1, 0.62}, {0.2, 0.58}, {0.3, 0.62}, {0.42, 0.59}}, {}}};
    list.push_back(path);
    Annotation callout = boxed; // a box that points at something, with a look of its own
    callout.rect = {0.7, 0.57, 0.95, 0.62};
    callout.strokes = {Stroke{{{0.52, 0.63}, pointerStart(callout.rect, {0.52, 0.63})}, {}}};
    callout.fromEnd = LineEnd::openArrow;
    callout.frame = 0xE53935FF;
    callout.fill = 0xFFF8E1FF;
    callout.text = {"Arial", true, false, true, false, TextAlign::center};
    callout.contents = "Look here";
    list.push_back(callout);
    Annotation insert = basic(Kind::caret, page, 0xEC5EC1FF);
    insert.rect = {0.7, 0.5, 0.71, 0.51};
    insert.contents = "very";
    list.push_back(insert);
    Annotation replace = basic(Kind::caret, page, 0xFF0000FF);
    replace.quads = {quadFromRect({0.62, 0.02, 0.9, 0.04}), quadFromRect({0.62, 0.045, 0.8, 0.065})};
    replace.rect = {0.795, 0.06, 0.805, 0.07};
    replace.contents = "الكلمات الجديدة";
    list.push_back(replace);
    double top = 0.925;
    for (const auto& [from, to] : {std::pair{LineEnd::none, LineEnd::butt}, std::pair{LineEnd::reverseOpenArrow, LineEnd::reverseClosedArrow},
                                   std::pair{LineEnd::square, LineEnd::diamond}, std::pair{LineEnd::slash, LineEnd::openArrow}}) {
        Annotation ends = basic(Kind::arrow, page, 0x000000FF);
        ends.fromEnd = from;
        ends.toEnd = to;
        ends.fill = 0xFFEB3BFF;
        ends.from = {0.15, top};
        ends.to = {0.8, top};
        top += 0.018;
        list.push_back(ends);
    }
    return list;
}

QImage render(const QString& path, const QString& password, int page, bool withComments, QSizeF* points = nullptr) {
    QPdfDocument document;
    if (!password.isEmpty()) document.setPassword(password);
    document.load(path);
    require(document.status() == QPdfDocument::Status::Ready, "Qt PDF opens it");
    const QSizeF size = document.pagePointSize(page);
    if (points != nullptr) *points = size;
    const double scale = std::min(2.0, 1600.0 / std::max(size.width(), size.height()));
    QPdfDocumentRenderOptions options;
    if (withComments) options.setRenderFlags(QPdfDocumentRenderOptions::RenderFlag::Annotations);
    QImage image{(size * scale).toSize(), QImage::Format_ARGB32_Premultiplied};
    image.fill(Qt::white);
    const QImage drawn = document.render(page, image.size(), options).convertToFormat(QImage::Format_ARGB32_Premultiplied);
    QPainter{&image}.drawImage(0, 0, drawn);
    return image;
}

// How much of what is drawn on `plain` looks different in the two pictures. Edges
// are smoothed differently, so a pixel counts only when its colour is well outside
// the range of the ones around it in the other picture.
double unlike(const QImage& plain, const QImage& a, const QImage& b) {
    const auto parts = [](QRgb p) { return std::array{qRed(p), qGreen(p), qBlue(p)}; };
    const auto far = [&](QRgb p, QRgb q) {
        const auto x = parts(p);
        const auto y = parts(q);
        return std::max({std::abs(x[0] - y[0]), std::abs(x[1] - y[1]), std::abs(x[2] - y[2])}) > 60;
    };
    const auto lonely = [&](const QImage& one, const QImage& other, int x, int y) {
        std::array low{255, 255, 255};
        std::array high{0, 0, 0};
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (!other.valid(x + dx, y + dy)) continue;
                const auto around = parts(other.pixel(x + dx, y + dy));
                for (std::size_t i = 0; i < 3; ++i) {
                    low[i] = std::min(low[i], around[i]);
                    high[i] = std::max(high[i], around[i]);
                }
            }
        }
        const auto here = parts(one.pixel(x, y));
        for (std::size_t i = 0; i < 3; ++i) {
            if (here[i] < low[i] - 40 || here[i] > high[i] + 40) return true;
        }
        return false;
    };
    int drawn = 0;
    int wrong = 0;
    for (int y = 0; y < plain.height(); ++y) {
        for (int x = 0; x < plain.width(); ++x) {
            if (!far(plain.pixel(x, y), a.pixel(x, y)) && !far(plain.pixel(x, y), b.pixel(x, y))) continue;
            ++drawn;
            if (lonely(a, b, x, y) || lonely(b, a, x, y)) ++wrong;
        }
    }
    require(drawn > 200, "Something was drawn.");
    return static_cast<double>(wrong) / drawn;
}

void keepForLooking(const QImage& atlas, const QImage& saved, const QString& name) {
    const QString folder = qEnvironmentVariable("ATLAS_SAVE_PICTURES");
    if (folder.isEmpty()) return;
    QImage both{atlas.width() * 2 + 20, atlas.height(), QImage::Format_RGB32};
    both.fill(Qt::darkGray);
    QPainter painter{&both};
    painter.drawImage(0, 0, atlas);
    painter.drawImage(atlas.width() + 20, 0, saved);
    painter.end();
    both.save(QDir{folder}.filePath(name + QStringLiteral(".png")));
}

void requireAllSaved(Book& book, std::size_t count, const std::string& where) {
    book.open();
    require(!book.readAgain, where + ": Atlas already knows the PDF it saved.");
    const auto all = book.editor.all(true);
    require(all.size() == count, where + ": " + std::to_string(all.size()) + " comments instead of " + std::to_string(count));
    for (const Annotation* a : all) require(a->state == StorageState::embedded, where + ": every comment is in the PDF.");
}

// The unpacked content of every stream in the file: page text, pictures, fonts.
std::multiset<QByteArray> contents(const QString& path, const QString& password) {
    QProcess qpdf;
    qpdf.start(atlas::app::QpdfInspector::locate(),
               {QStringLiteral("--password=") + password, QStringLiteral("--json=2"), QStringLiteral("--json-key=qpdf"),
                QStringLiteral("--json-stream-data=inline"), QStringLiteral("--decode-level=generalized"), path});
    require(qpdf.waitForFinished(60000), "qpdf lists the streams");
    const auto document = QJsonDocument::fromJson(qpdf.readAllStandardOutput());
    const QJsonObject objects = document.object().value(QStringLiteral("qpdf")).toArray().at(1).toObject();
    require(!objects.isEmpty(), "qpdf lists the objects");
    // From the trailer down: a save may drop leftovers that nothing in the book uses.
    std::multiset<QByteArray> found;
    QSet<QString> seen;
    std::vector<QJsonValue> todo{objects.value(QStringLiteral("trailer"))};
    while (!todo.empty()) {
        const QJsonValue value = todo.back();
        todo.pop_back();
        if (value.isArray()) {
            for (const auto& item : value.toArray()) todo.push_back(item);
        } else if (value.isObject()) {
            const QJsonObject object = value.toObject();
            for (const auto& item : object) todo.push_back(item);
            const auto data = object.value(QStringLiteral("data"));
            if (object.contains(QStringLiteral("dict")) && data.isString())
                found.insert(QCryptographicHash::hash(data.toString().toLatin1(), QCryptographicHash::Sha256));
        } else if (value.toString().endsWith(QStringLiteral(" R"))) {
            const QString key = QStringLiteral("obj:") + value.toString();
            if (objects.contains(key) && !seen.contains(key)) {
                seen.insert(key);
                todo.push_back(objects.value(key));
            }
        }
    }
    return found;
}

void requireContentsKept(const QString& before, const QString& after, const QString& password, const std::string& name) {
    const auto old = contents(before, password);
    const auto now = contents(after, password);
    require(std::includes(now.begin(), now.end(), old.begin(), old.end()), name + ": a save changed something in the book itself.");
}

// Optional: ATLAS_LOCAL_PDFS names a folder of real PDFs, copied before use.
// Files are numbered: names never reach a log.
void checkLocalFiles() {
    const bool limited = qEnvironmentVariableIsSet("ATLAS_LOCAL_MAX_MB");
    const qint64 most = (limited ? qEnvironmentVariableIntValue("ATLAS_LOCAL_MAX_MB") : 8) * 1024LL * 1024;
    int number = 0, kept = 0, refused = 0, failed = 0, large = 0;
    for (const auto& info : QDir{qEnvironmentVariable("ATLAS_LOCAL_PDFS")}.entryInfoList({QStringLiteral("*.pdf")}, QDir::Files, QDir::Name)) {
        const std::string name = "file " + std::to_string(++number); // never the book's own name
        if (info.size() > most) { ++large; continue; }
        try {
            Book book{info.absoluteFilePath()};
            book.withBookmark = true;
            const auto before = book.editor.all(true).size();
            const auto mine = everyKind(0);
            for (auto a : mine) book.add(std::move(a));
            const auto saved = book.save();
            if (!saved.ok) {
                ++refused;
                std::cout << name << " refused: " << saved.reason.toStdString() << std::endl;
                continue;
            }
            requireAllSaved(book, before + mine.size(), name);
            requireContentsKept(info.absoluteFilePath(), book.pdf, {}, name);
            if (const QString folder = qEnvironmentVariable("ATLAS_KEEP_SAVED"); !folder.isEmpty()) // for other readers to look at
                QFile::copy(book.pdf, QDir{folder}.filePath(info.fileName()));
            ++kept;
        } catch (const std::exception& error) {
            ++failed;
            std::cout << name << " failed: " << error.what() << std::endl;
        }
    }
    std::cout << "local files: " << kept << " saved and unchanged inside, " << refused << " refused, " << failed << " failed, "
              << large << " too large for this check\n";
    require(failed == 0, "every local file that opens is saved whole");
}

void checkEveryKind(const QString& source, const QString& password = {}) {
    const std::string name = QFileInfo{source}.baseName().toStdString();
    Book book{source, password};
    const QString original = book.dir.filePath(QStringLiteral("original.pdf"));
    QFile::copy(book.pdf, original);
    const auto before = book.editor.all().size();
    const auto pages = book.read(book.pdf).pageCount;
    std::vector<std::vector<Annotation>> drawn(pages);
    std::map<std::string, Annotation> mine;
    for (std::uint32_t page = 0; page < pages; ++page) {
        for (auto& a : everyKind(page)) {
            const auto id = book.add(std::move(a));
            mine.emplace(id, *book.editor.find(id));
        }
        for (const Annotation* a : book.editor.onPage(page)) {
            if (mine.contains(a->id)) drawn[page].push_back(*a);
        }
    }
    const auto saved = book.save();
    require(saved.ok, name + ": the save succeeds: " + saved.reason.toStdString());
    require(saved.commentsAdded == static_cast<int>(mine.size()), name + ": every comment was written.");
    requireAllSaved(book, before + mine.size(), name);
    requireContentsKept(original, book.pdf, password, name);
    for (const auto& [id, was] : mine) {
        const Annotation* now = book.editor.find(id);
        require(now != nullptr, name + ": a comment keeps its ID.");
        require(sameLook(was, *now), name + ": " + kindName(was.kind) + " comes back as it was.");
        require(now->author == was.author && now->subject == was.subject && now->created == was.created && now->review == was.review,
                name + ": author, subject, date and status come back.");
        for (std::size_t i = 0; i < was.strokes.size(); ++i)
            require(now->strokes[i].pressure.size() == was.strokes[i].pressure.size(), name + ": the pen's pressure comes back.");
    }
    for (std::uint32_t page = 0; page < pages; ++page) {
        QSizeF points;
        const QImage plain = render(original, password, static_cast<int>(page), true, &points);
        QImage atlas = plain;
        atlas::app::paintAnnotations(atlas, {}, drawn[page], {atlas.size(), 0, {points.width(), points.height()}});
        const QImage inPdf = render(book.pdf, password, static_cast<int>(page), true);
        keepForLooking(atlas, inPdf, QString::fromStdString(name) + QStringLiteral("-%1").arg(page + 1));
        const double wrong = unlike(plain, atlas, inPdf);
        require(wrong < 0.01, name + " page " + std::to_string(page + 1) + ": the PDF looks different from Atlas in "
                                  + std::to_string(wrong * 100) + "% of what is drawn.");
    }
    require(book.save().reason == QStringLiteral("nothingToSave"), name + ": a second save has nothing to do.");
}

// Changes to what is in the PDF already, by Atlas or by another program.
void checkChanges() {
    Book book{fixture("A020_annotations.pdf")};
    std::vector<std::string> editable;
    std::string deleted;
    std::size_t gone = 0;
    for (const Annotation* a : book.editor.all()) {
        if (a->editable && a->replyTo.empty() && !a->hiddenInPdf) editable.push_back(a->id);
    }
    require(editable.size() > 3, "The fixture has comments to change.");
    const auto count = book.editor.all().size();
    // Every one in turn: moved, recoloured, given new words.
    for (std::size_t i = 0; i + 1 < editable.size(); ++i) {
        const std::string ids[] = {editable[i]};
        book.unlockAll();
        book.run(i % 3 == 0 ? book.editor.translate(ids, 0.01, 0.02)
                 : i % 3 == 1 ? book.editor.setStyle(ids, {0x0B4FAEFFu, 0.5F, {}})
                              : book.editor.setContents(ids[0], "تعديل من أطلس"));
    }
    deleted = editable.back();
    gone = 1 + book.editor.repliesTo(deleted).size();
    const std::string ids[] = {deleted};
    book.unlockAll();
    book.run(book.editor.remove(ids));
    Annotation answer = basic(Kind::note, book.editor.find(editable[0])->page, 0xFFB300FF);
    answer.rect = {0.1, 0.1, 0.13, 0.13};
    answer.contents = "A reply to a comment of the PDF";
    answer.replyTo = editable[0];
    const auto answerId = book.add(answer);
    Annotation second = answer;
    second.contents = "A reply to the reply";
    second.replyTo = answerId;
    const auto secondId = book.add(second);
    std::map<std::string, Annotation> wanted;
    for (const Annotation* a : book.editor.all()) wanted.emplace(a->id, *a);

    const auto saved = book.save();
    require(saved.ok, "Changed comments are saved: " + saved.reason.toStdString());
    require(saved.commentsAdded == 2 && saved.commentsRemoved == static_cast<int>(gone), "Added and removed are counted.");
    requireAllSaved(book, count - gone + 2, "Changes");
    for (const auto& [id, was] : wanted) {
        const Annotation* now = book.editor.find(id);
        require(now != nullptr && sameLook(was, *now), std::string{"A changed "} + kindName(was.kind) + " is in the PDF.");
        require(now->replyTo == was.replyTo, "A reply still answers the same comment.");
    }
    // A program that knows nothing of Atlas's records finds them all by name.
    const auto reading = book.read(book.pdf);
    require(std::any_of(reading.annotations.begin(), reading.annotations.end(), [&](const Annotation& a) { return a.pdfName == secondId; }),
            "A new comment carries Atlas's ID as its name.");
    // A reply alone, to a comment that itself does not change.
    answer.replyTo = editable[1];
    book.add(answer);
    const auto again = book.save();
    require(again.ok && again.commentsAdded == 1 && again.commentsChanged == 0, "A reply alone is saved: " + again.reason.toStdString());
    requireAllSaved(book, count - gone + 3, "Reply");
    // Everything deleted: nothing of it stays.
    std::vector<std::string> all;
    for (const Annotation* a : book.editor.all()) {
        if (a->replyTo.empty()) all.push_back(a->id);
    }
    book.unlockAll();
    book.run(book.editor.remove(all));
    const auto emptied = book.save();
    require(emptied.ok, "Deleting everything is saved: " + emptied.reason.toStdString());
    require(book.read(book.pdf).annotations.empty(), "No comment is left in the PDF.");
    requireAllSaved(book, 0, "Deleted");
}

// A status alone: nothing of the comment is written, and what others said before stays in the file.
void checkReviews() {
    Book book{fixture("A020_annotations.pdf")};
    const auto notes = [&book](const std::string& ref) {
        std::vector<atlas::app::PdfReviewMark> found;
        for (const auto& mark : book.read(book.pdf).reviewMarks) {
            if (mark.comment == ref) found.push_back(mark);
        }
        return found;
    };
    std::vector<std::string> all;
    std::map<std::string, Annotation> was;
    for (const Annotation* a : book.editor.all()) {
        if (a->pdfRef.empty() || a->hiddenInPdf) continue;
        all.push_back(a->id);
        was.emplace(a->id, *a);
    }
    const auto count = book.editor.all(true).size();
    book.run(book.editor.setStatus(all, "accepted", "أبو بكر"));
    book.run(book.editor.setChecked(all, true, "أبو بكر"));
    auto saved = book.save();
    require(saved.ok && saved.commentsAdded == 0, "Statuses are saved: " + saved.reason.toStdString());
    requireAllSaved(book, count, "Statuses");
    for (const auto& [id, before] : was) {
        const Annotation& now = *book.editor.find(id);
        require(now.review.status == "accepted" && now.review.checked && now.review.statusBy == "أبو بكر" && now.review.statusAt == "2026-12-22T08:15:30Z",
                "Every kind keeps its status.");
        require(now.modified == before.modified && now.kind == before.kind && now.editable == before.editable, "The comment is as it was.");
    }
    // Another person after the first, then the first again: the last word counts, all three stay.
    const std::string ids[] = {all.front()};
    for (const auto& [status, by] : {std::pair{"rejected", "سعيد"}, std::pair{"completed", "أبو بكر"}, std::pair{"", "سعيد"}}) {
        book.run(book.editor.setStatus(ids, status, by));
        saved = book.save();
        require(saved.ok, "A later status is saved: " + saved.reason.toStdString());
        requireAllSaved(book, count, "Later status");
        require(book.editor.find(ids[0])->review.status == status, std::string{"The last one counts: "} + status);
    }
    require(notes(book.editor.find(ids[0])->pdfRef).size() == 5, "Four statuses and a tick are in the file.");
    // The same word, but from somebody else since: it is theirs in the file too.
    const std::string two[] = {all[1]};
    book.run(book.editor.setStatus(two, "rejected", "أبو بكر"));
    book.run(book.editor.importAll({}, {{all[1], {"accepted", "سعيد", "2026-12-23T00:00:00Z", true, "سعيد", "2026-12-23T00:00:00Z"}}}));
    saved = book.save();
    require(saved.ok, "The same status from another person is saved: " + saved.reason.toStdString());
    requireAllSaved(book, count, "Another person");
    require(book.editor.find(all[1])->review.statusBy == "سعيد" && book.editor.find(all[1])->review.checkedBy == "سعيد", "It has their name.");
    // Deleted with its comment.
    book.unlockAll();
    const auto gone = 1 + book.editor.repliesTo(ids[0]).size();
    book.run(book.editor.remove(ids));
    require(book.save().ok, "A reviewed comment can be deleted.");
    requireAllSaved(book, count - gone, "Deleted with its statuses");
    const auto left = book.read(book.pdf);
    require(left.reviewMarks.size() == 2 * (all.size() - gone) + 2, "And what was said of it goes too: " + std::to_string(left.reviewMarks.size()));
}

// Groups as other programs write them: every comment but the first names the first.
void checkGroups() {
    Book book{fixture("A020_annotations.pdf")};
    const auto shape = [&book](double left) {
        Annotation a = basic(Kind::rectangle, 0, 0xE5484DFF);
        a.rect = {left, 0.8, left + 0.1, 0.9};
        return book.add(a);
    };
    const std::string own = shape(0.1);
    const std::string other = shape(0.3);
    std::string theirs;
    for (const Annotation* a : book.editor.onPage(0)) if (a->kind == Kind::ellipse && a->editable) theirs = a->id;
    require(!theirs.empty(), "The PDF has an oval.");
    const auto count = book.editor.all(true).size();
    const std::vector<std::string> three{own, other, theirs};
    book.run(book.editor.group(three));
    auto saved = book.save();
    require(saved.ok, "A group is saved: " + saved.reason.toStdString());
    requireAllSaved(book, count, "A group");
    require(book.editor.groupOf(other).size() == 3 && book.editor.find(other)->editable, "It is one after a save, and can be changed.");
    // Read by someone who knows nothing of it but the file.
    const auto fresh = reconcile({}, book.read(book.pdf).annotations, newId);
    AnnotationEditor stranger{"doc"};
    require(stranger.load({fresh.annotations, fresh.pdfVersions, {}, 0}).ok, "Loads.");
    std::size_t members = 0;
    for (const Annotation* a : stranger.all()) members += stranger.groupOf(a->id).size() == 3 ? 1 : 0;
    require(members == 3, "Three belong together in the file.");
    // The one it is named after goes: the others stay a group.
    const std::string name = book.editor.find(own)->group;
    book.run(book.editor.remove(std::span{&name, 1}));
    saved = book.save();
    require(saved.ok, "Saved without the first: " + saved.reason.toStdString());
    requireAllSaved(book, count - 1, "Two left");
    std::vector<std::string> left;
    for (const std::string& id : three) if (id != name) left.push_back(id);
    require(book.editor.groupOf(left.front()).size() == 2, "Two are still one group.");
    book.run(book.editor.ungroup(left));
    saved = book.save();
    require(saved.ok, "Saved apart: " + saved.reason.toStdString());
    requireAllSaved(book, count - 1, "Apart");
    const auto apart = book.read(book.pdf);
    require(std::ranges::all_of(apart.annotations, [](const Annotation& a) { return a.group.empty(); }), "No group is left in the file.");
}

void checkFailures() {
    const std::vector<std::string> before{"space", "write", "verify", "reopen", "backup", "beforeReplace", "replacementHash",
                                          "replace", "afterReplace", "reindex", "commitOverlay"};
    Book book{fixture("A020_annotations.pdf")};
    const auto id = book.add(everyKind(0).front());
    const std::string known[] = {book.editor.all().front()->id};
    book.unlockAll();
    book.run(book.editor.remove(known));
    const auto original = sha(book.pdf);
    const auto stored = book.store->load("doc").stored;
    for (const auto& name : before) {
        const auto outcome = book.save([&](std::string_view step) { return step != name; });
        require(!outcome.ok, "A failure at " + name + " is reported.");
        require(sha(book.pdf) == original, "A failure at " + name + " leaves the PDF as it was.");
        const auto now = book.store->load("doc").stored;
        require(now.revision == stored.revision && now.annotations == stored.annotations,
                "A failure at " + name + " leaves the comments as they were.");
        book.open(); // putting the original back gives it a new time
        require(book.editor.find(id) != nullptr && book.editor.find(id)->state == StorageState::localOnly, "The work is still there.");
        static_cast<void>(book.editor.saveSnapshot());
        if (book.readAgain) break;
    }
    // Stopped between the PDF and the record of its comments: the next opening
    // finds them in the file, once.
    Book late{fixture("A020_annotations.pdf")};
    const auto count = late.editor.all().size();
    const auto mine = late.add(everyKind(0).front());
    std::string unnamed;
    for (const Annotation* a : late.editor.all()) {
        if (a->pdfName.empty() && a->editable && a->state == StorageState::embedded) unnamed = a->id;
    }
    if (!unnamed.empty()) {
        const std::string ids[] = {unnamed};
        late.unlockAll();
        late.run(late.editor.translate(ids, 0.02, 0.02));
    }
    const auto outcome = late.save([](std::string_view step) { return step != "commitComments"; });
    require(outcome.ok, "The PDF is saved.");
    late.open();
    require(late.readAgain && late.editor.all(true).size() == count + 1, "Nothing is doubled after an interrupted save.");
    require(late.editor.find(mine) != nullptr && late.editor.find(mine)->state == StorageState::embedded, "It is known as saved.");
    require(unnamed.empty() || late.editor.find(unnamed)->state == StorageState::embedded, "So is a changed one without a name.");
    require(late.lastReading.conflicts == 0, "No false conflict.");
}

// Words to be replaced are one comment in Atlas and two objects in the PDF, as Foxit and Acrobat keep them.
void checkReplaced() {
    Book book{fixture("A020_annotations.pdf")};
    const auto before = book.editor.all(true).size();
    const auto objects = [&book](const char* type) {
        QProcess qpdf;
        qpdf.start(atlas::app::QpdfInspector::locate(), {QStringLiteral("--json=2"), QStringLiteral("--json-key=qpdf"), book.pdf});
        require(qpdf.waitForFinished(60000), "qpdf lists the objects");
        std::vector<QJsonObject> found;
        const QJsonObject all = QJsonDocument::fromJson(qpdf.readAllStandardOutput()).object().value(QStringLiteral("qpdf")).toArray().at(1).toObject();
        for (auto at = all.begin(); at != all.end(); ++at) {
            const QJsonObject dict = at.value().toObject().value(QStringLiteral("value")).toObject();
            const QString intent = dict.value(QStringLiteral("/IT")).toString();
            if (intent == QLatin1String(type)) found.push_back(dict);
        }
        return found;
    };
    Annotation words = basic(Kind::caret, 0, 0xFF0000FF);
    words.quads = {quadFromRect({0.1, 0.6, 0.4, 0.62})};
    words.rect = {0.395, 0.615, 0.405, 0.625};
    words.contents = "new words";
    const std::string id = book.add(words);
    words.quads.clear();
    words.rect = {0.6, 0.615, 0.61, 0.625};
    const std::string bare = book.add(words);
    auto saved = book.save();
    require(saved.ok && saved.commentsAdded == 2, "Two comments: " + saved.reason.toStdString() + " " + std::to_string(saved.commentsAdded));
    requireAllSaved(book, before + 2, "Replaced words");
    require(objects("/Replace").size() == 1 && objects("/StrikeOutTextEdit").size() == 1 && objects("/Insert Text").size() == 1, "Under the names other programs know.");
    const QJsonObject strike = objects("/StrikeOutTextEdit").front();
    require(strike.value(QStringLiteral("/RT")).toString() == QStringLiteral("/Group") && strike.contains(QStringLiteral("/IRT")) && strike.contains(QStringLiteral("/AP"))
                && !strike.contains(QStringLiteral("/Contents")), "The strikeout hangs on the mark and says nothing itself.");
    // Read by someone who knows only the file: still one, with its words.
    const auto reading = book.read(book.pdf);
    require(reading.annotations.size() == before + 2 && reading.struck.size() == 1, "One in the list.");
    const auto same = std::ranges::find_if(reading.annotations, [&](const Annotation& a) { return a.pdfName == id; });
    require(same != reading.annotations.end() && same->quads.size() == 1 && same->contents == "new words" && same->editable && same->group.empty(), "Whole.");
    // Both change together.
    const std::string ids[] = {id};
    book.run(book.editor.setStyle(ids, {0x0B4FAEFFu, 0.5F, {}}));
    saved = book.save();
    require(saved.ok, "Recoloured: " + saved.reason.toStdString());
    requireAllSaved(book, before + 2, "Recoloured");
    require(objects("/StrikeOutTextEdit").size() == 1 && objects("/StrikeOutTextEdit").front().value(QStringLiteral("/C")) == objects("/Replace").front().value(QStringLiteral("/C")),
            "In one colour, and no second strikeout.");
    // Another comment changes: these two stay as they are.
    const std::string other[] = {bare};
    const QJsonObject untouched = objects("/StrikeOutTextEdit").front();
    book.run(book.editor.setContents(other[0], "very"));
    saved = book.save();
    require(saved.ok && saved.commentsChanged == 1, "Only the other: " + saved.reason.toStdString());
    require(objects("/StrikeOutTextEdit").front().value(QStringLiteral("/M")) == untouched.value(QStringLiteral("/M")), "Not written again.");
    requireAllSaved(book, before + 2, "The other");
    // Deleted: neither stays.
    book.run(book.editor.remove(ids));
    saved = book.save();
    require(saved.ok && saved.commentsRemoved == 1, "Deleted: " + saved.reason.toStdString());
    requireAllSaved(book, before + 1, "Deleted");
    require(objects("/Replace").empty() && objects("/StrikeOutTextEdit").empty() && objects("/Insert Text").size() == 1, "The strikeout goes with its mark.");
}

// qpdf forgets the start of the first change it makes in a pack of objects, unless it has read the pack before.
void checkFirstInPack() {
    QTemporaryDir dir;
    const auto pack = [&dir](const QString& from, const char* name) {
        const QString to = dir.filePath(QString::fromLatin1(name));
        require(QProcess::execute(atlas::app::QpdfInspector::locate(), {QStringLiteral("--object-streams=generate"), from, to}) != 2, "packed");
        return to;
    };
    // Foxit's way: the page stands by itself, and in the pack the strikeout comes before the mark it hangs on.
    const QString raw = dir.filePath(QStringLiteral("raw.pdf"));
    QFile file{raw};
    QByteArray text = "%PDF-1.7\n";
    QByteArray places(4, '\0'); // one row for each object: its kind, two bytes of where, and the place in a pack
    const auto row = [&places](int kind, qsizetype where, int place) {
        for (const auto value : {qsizetype{kind}, where / 256, where % 256, qsizetype{place}}) places += static_cast<char>(value);
    };
    const auto put = [&](const QByteArray& object) {
        row(1, text.size(), 0);
        text += object + "\nendobj\n";
    };
    put("1 0 obj<</Type/Catalog/Pages 2 0 R>>");
    put("2 0 obj<</Type/Pages/Count 1/Kids[3 0 R]>>");
    put("3 0 obj<</Type/Page/Parent 2 0 R/MediaBox[0 0 300 400]/Resources<<>>/Annots[4 0 R 5 0 R]>>");
    row(2, 6, 0);
    row(2, 6, 1);
    const QByteArray strike = "<</Type/Annot/Subtype/StrikeOut/IT/StrikeOutTextEdit/IRT 5 0 R/RT/Group/F 4/C[1 0 0]/CA 1/Rect[50 300 90 312]"
                              "/QuadPoints[50 312 90 312 50 300 90 300]/M(D:20260101000000Z)>> ";
    const QByteArray mark = "<</Type/Annot/Subtype/Caret/IT/Replace/F 4/C[1 0 0]/CA 1/Rect[87 296 93 304]/RD[1 1 1 1]/M(D:20260101000000Z)>>";
    const QByteArray heads = "4 0 5 " + QByteArray::number(strike.size()) + ' ';
    const QByteArray packed = heads + strike + mark;
    put("6 0 obj<</Type/ObjStm/N 2/First " + QByteArray::number(heads.size()) + "/Length " + QByteArray::number(packed.size()) + ">>stream\n" + packed + "\nendstream");
    const qsizetype table = text.size();
    row(1, table, 0);
    text += "7 0 obj<</Type/XRef/Size 8/W[1 2 1]/Root 1 0 R/Length " + QByteArray::number(places.size()) + ">>stream\n" + places
            + "\nendstream\nendobj\nstartxref\n" + QByteArray::number(table) + "\n%%EOF\n";
    require(file.open(QIODevice::WriteOnly) && file.write(text) == text.size(), "written");
    file.close();
    require(QProcess::execute(atlas::app::QpdfInspector::locate(), {QStringLiteral("--check"), raw}) == 0, "A whole PDF.");
    Book book{raw};
    const auto all = book.editor.all(true);
    require(all.size() == 1 && !all.front()->quads.empty(), "One comment.");
    const std::string ids[] = {all.front()->id};
    const auto struck = [&book] { return book.read(book.pdf).struck.begin()->second; };
    for (const std::uint32_t color : {0x0000FFFFu, 0x00FF00FFu}) {
        book.run(book.editor.setStyle(ids, {color, {}, {}}));
        const auto saved = book.save();
        require(saved.ok, "Recoloured: " + saved.reason.toStdString());
        require(struck().color == color, "The words are struck in the new colour too.");
        requireAllSaved(book, 1, "Recoloured");
    }
    // Only its note changes: a strikeout in a colour of its own keeps it.
    book.run(book.editor.setContents(ids[0], "better"));
    require(book.save().ok && struck().color == 0x00FF00FFu, "It stays as it is.");
    // Each comment changed alone, so each is the first in its pack once.
    const QString many = pack(fixture("A020_annotations.pdf"), "many.pdf");
    const auto count = Book{many}.editor.all(true).size();
    for (std::size_t i = 0; i < count; ++i) {
        Book one{many};
        one.unlockAll();
        const Annotation a = *one.editor.all(true).at(i);
        if (!a.editable) continue;
        const std::string id[] = {a.id};
        one.run(one.editor.setStyle(id, {0x123456FFu, {}, {}}));
        const auto saved = one.save();
        require(saved.ok, "Changed alone: " + std::to_string(i) + ' ' + saved.reason.toStdString());
        requireAllSaved(one, count, "Changed alone");
    }
}

void checkCopies() {
    Book book{fixture("A003_outlines_links.pdf")};
    for (auto& a : everyKind(0)) book.add(std::move(a));
    const auto original = sha(book.pdf);
    const auto stored = book.store->load("doc").stored;
    auto input = book.input();
    input.comments->store = nullptr;
    const QString copy = book.dir.filePath(QStringLiteral("copy.pdf"));
    const auto copied = atlas::app::saveOutlineCopy(input, copy);
    require(copied.ok, "A copy with comments: " + copied.reason.toStdString());
    require(book.read(copy).annotations.size() == everyKind(0).size(), "The copy has them all.");

    input.flatten = true;
    const QString flat = book.dir.filePath(QStringLiteral("flat.pdf"));
    const auto flattened = atlas::app::saveOutlineCopy(input, flat);
    require(flattened.ok, "A flattened copy: " + flattened.reason.toStdString());
    require(flattened.commentsFlattened == static_cast<int>(everyKind(0).size()), "Every comment became part of the page.");
    require(book.read(flat).annotations.empty(), "None is left as a comment.");
    const QImage plain = render(book.pdf, {}, 0, true);
    const QImage asComments = render(copy, {}, 0, true);
    const QImage asPage = render(flat, {}, 0, false); // drawn by the page itself
    keepForLooking(asComments, asPage, QStringLiteral("flattened"));
    require(unlike(plain, asComments, asPage) < 0.01, "The flattened page looks the same.");
    require(sha(book.pdf) == original && book.store->load("doc").stored.annotations == stored.annotations,
            "Copies leave the book and its comments alone.");

    // Comments without a drawing of their own, which the PDF engine leaves out or
    // draws its own way: Atlas draws those it can edit and keeps the others.
    Book bare{fixture("A020_annotations.pdf")};
    auto other = bare.input();
    other.comments->store = nullptr;
    other.flatten = true;
    const QString bareFlat = bare.dir.filePath(QStringLiteral("flat.pdf"));
    const auto result = atlas::app::saveOutlineCopy(other, bareFlat);
    require(result.ok, "Another program's comments are flattened: " + result.reason.toStdString());
    for (const Annotation& a : bare.read(bareFlat).annotations) require(!a.editable, "What Atlas can draw became part of the page.");
}

// A page with one comment drawn by a stream that is turned, stretched and moved
// into place, as other programs write them.
QByteArray turnedDrawing(int rotate) {
    const QByteArray look = "1 0 0 rg 0 0 10 20 re f 0 0 1 rg 0 0 5 5 re f";
    const QByteArray words = "0 0.5 0 rg 20 20 40 40 re f 0.5 0 0 0.5 9 9 cm"; // leaves the page scaled
    const QByteArray objects[] = {
        "<</Type/Catalog/Pages 2 0 R>>", "<</Type/Pages/Kids[3 0 R]/Count 1/Rotate " + QByteArray::number(rotate) + ">>",
        "<</Type/Page/Parent 2 0 R/MediaBox[0 0 300 400]/CropBox[10 10 290 380]/Resources<<>>/Contents 4 0 R/Annots[5 0 R]>>",
        "<</Length " + QByteArray::number(words.size()) + ">>stream\n" + words + "\nendstream",
        "<</Type/Annot/Subtype/Stamp/Rect[100 100 220 180]/F 4/AP<</N 6 0 R>>>>",
        "<</Type/XObject/Subtype/Form/BBox[0 0 10 20]/Matrix[0 1 -1 0 7 3]/Length " + QByteArray::number(look.size()) + ">>stream\n"
            + look + "\nendstream"};
    QByteArray pdf = "%PDF-1.5\n";
    QByteArray table = "0000000000 65535 f \n";
    int number = 0;
    for (const QByteArray& object : objects) {
        table += QByteArray::number(pdf.size()).rightJustified(10, '0') + " 00000 n \n";
        pdf += QByteArray::number(++number) + " 0 obj\n" + object + "\nendobj\n";
    }
    const auto start = pdf.size();
    return pdf + "xref\n0 7\n" + table + "trailer<</Size 7/Root 1 0 R>>\nstartxref\n" + QByteArray::number(start) + "\n%%EOF\n";
}

void checkFlattenedDrawings() {
    for (const int rotate : {0, 90, 270}) {
        QTemporaryDir made;
        const QString path = made.filePath(QStringLiteral("stamp.pdf"));
        QFile file{path};
        require(file.open(QIODevice::WriteOnly), "write");
        file.write(turnedDrawing(rotate));
        file.close();
        Book book{path};
        for (auto& a : everyKind(0)) book.add(std::move(a));
        auto input = book.input();
        input.comments->store = nullptr;
        const QString copy = book.dir.filePath(QStringLiteral("copy.pdf"));
        const auto copied = atlas::app::saveOutlineCopy(input, copy);
        require(copied.ok, "A copy of a page with a stamp: " + copied.reason.toStdString());
        input.flatten = true;
        const QString flat = book.dir.filePath(QStringLiteral("flat.pdf"));
        const auto outcome = atlas::app::saveOutlineCopy(input, flat);
        require(outcome.ok, "A stamp is flattened: " + outcome.reason.toStdString());
        const QImage asComments = render(copy, {}, 0, true);
        const QImage asPage = render(flat, {}, 0, false);
        keepForLooking(asComments, asPage, QStringLiteral("flattened-stamp-%1").arg(rotate));
        require(unlike(render(path, {}, 0, false), asComments, asPage) < 0.01,
                "A turned drawing keeps its place and shape at " + std::to_string(rotate) + " degrees.");
    }
}

void checkProtected() {
    for (const char* name : {"A017_signed_approval.pdf", "A010_certification_structure.pdf"}) {
        Book book{fixture(name)};
        book.add(everyKind(0).front());
        const auto original = sha(book.pdf);
        require(book.save().reason == QStringLiteral("notPermitted"), std::string{name} + " is never changed in place.");
        require(sha(book.pdf) == original, std::string{name} + " stays as it was.");
        require(book.editor.all().back()->state == StorageState::localOnly, "The comment stays in Atlas.");
    }
}

void checkOnlyWhatChanged() {
    // Edited while the save was being prepared.
    Book book{fixture("A001_simple_text.pdf")};
    book.add(everyKind(0).front());
    const auto input = book.input();
    book.add(everyKind(0).back());
    const auto original = sha(book.pdf);
    require(atlas::app::saveOutlineSafely(*book.outline, input).reason == QStringLiteral("overlayChanged"), "A stale save is refused.");
    require(sha(book.pdf) == original, "And changes nothing.");
}

// The same book with its objects packed together, as most programs write them.
// qpdf 12.4.1 lost a change to a packed object, so such books refused every save.
void checkPacked() {
    QTemporaryDir dir;
    for (const char* name : {"A001_simple_text.pdf", "A003_outlines_links.pdf", "A020_annotations.pdf"}) {
        const QString packed = dir.filePath(QString::fromLatin1(name));
        require(QProcess::execute(atlas::app::QpdfInspector::locate(), {QStringLiteral("--object-streams=generate"), fixture(name), packed}) == 0,
                "qpdf packs the objects");
        checkEveryKind(packed);
    }
}

// Every kind of bookmark, one with a line break in its title, in a PDF written by hand.
void checkBookmarkKinds() {
    QTemporaryDir dir;
    const QString raw = dir.filePath(QStringLiteral("raw.pdf"));
    const QString pdf = dir.filePath(QStringLiteral("kinds.pdf"));
    QByteArray text = "%PDF-1.7\n1 0 obj<</Type/Catalog/Pages 2 0 R/Outlines 4 0 R>>endobj\n"
                      "2 0 obj<</Type/Pages/Count 1/Kids[3 0 R]>>endobj\n3 0 obj<</Type/Page/Parent 2 0 R/MediaBox[0 0 300 400]>>endobj\n"
                      "4 0 obj<</Type/Outlines/First 5 0 R/Last 11 0 R/Count 7>>endobj\n";
    const char* items[] = {"/Title(Page)/Dest[3 0 R/Fit]", "/Title(Web\\rsite)/A<</S/URI/URI(https://example.org/a)>>",
                           "/Title(Next)/A<</S/Named/N/NextPage>>", "/Title(Other)/A<</S/GoToR/F(other.pdf)/D[2/Fit]>>",
                           "/Title(Run)/A 12 0 R", "/Title(Script)/A<</S/JavaScript/JS(app.beep\\(\\))>>", "/Title(Heading)"};
    for (int i = 0; i < 7; ++i) {
        text += QByteArray::number(5 + i) + " 0 obj<</Parent 4 0 R" + items[i];
        if (i > 0) text += "/Prev " + QByteArray::number(4 + i) + " 0 R";
        if (i < 6) text += "/Next " + QByteArray::number(6 + i) + " 0 R";
        text += ">>endobj\n";
    }
    text += "12 0 obj<</S/Launch/F 13 0 R/NewWindow false>>endobj\n13 0 obj<</Type/Filespec/F(run.exe)/UF(run.exe)>>endobj\n"
            "trailer<</Root 1 0 R/Size 14>>\n%%EOF\n";
    QFile file{raw};
    require(file.open(QIODevice::WriteOnly) && file.write(text) == text.size(), "written");
    file.close();
    static_cast<void>(QProcess::execute(atlas::app::QpdfInspector::locate(), {QStringLiteral("--object-streams=generate"), raw, pdf}));
    const auto kinds = [](const QString& path) {
        QPdfDocument document;
        document.load(path);
        QFile bytes{path};
        require(bytes.open(QIODevice::ReadOnly), "read");
        QStringList out;
        for (const auto& item : atlas::app::readOutline(document, bytes.readAll())) {
            const auto action = item.toMap().value(QStringLiteral("action")).toMap();
            out << item.toMap().value(QStringLiteral("title")).toString() + u'|' + action.value(QStringLiteral("kind")).toString() + u'|' +
                       action.value(QStringLiteral("target")).toString();
        }
        return out;
    };
    const QStringList expected{QStringLiteral("Page||"), QStringLiteral("Web site|uri|https://example.org/a"),
                               QStringLiteral("Next|named|NextPage"), QStringLiteral("Other|file|other.pdf"), QStringLiteral("Run|file|run.exe"),
                               QStringLiteral("Script|other|"), QStringLiteral("Heading||")};
    require(kinds(pdf) == expected, "Read: " + kinds(pdf).join(u';').toStdString());
    // An outline with nothing in it is a book without bookmarks, not a broken one.
    const QString bare = dir.filePath(QStringLiteral("bare.pdf"));
    QFile empty{bare};
    text.replace("/First 5 0 R/Last 11 0 R/Count 7", "/Count -7");
    require(empty.open(QIODevice::WriteOnly) && empty.write(text) == text.size(), "written");
    empty.close();
    require(kinds(bare).isEmpty(), "No bookmarks: " + kinds(bare).join(u';').toStdString());
    Book book{pdf};
    for (auto a : everyKind(0)) book.add(std::move(a));
    const auto saved = book.save();
    require(saved.ok, "Comments are saved beside them: " + saved.reason.toStdString());
    require(kinds(book.pdf) == expected, "Every bookmark is as it was.");
}

// A PDF made on an Arabic Windows: an image is named after a folder, in the old
// code page. qpdf prints that name as it is, and Qt then read nothing at all.
void checkOldCodePageName() {
    QTemporaryDir dir;
    const QString raw = dir.filePath(QStringLiteral("raw.pdf"));
    const QString pdf = dir.filePath(QStringLiteral("named.pdf"));
    QFile file{raw};
    require(file.open(QIODevice::WriteOnly), "write");
    file.write("%PDF-1.7\n1 0 obj<</Type/Catalog/Pages 2 0 R/Outlines 5 0 R>>endobj\n2 0 obj<</Type/Pages/Count 1/Kids[3 0 R]>>endobj\n"
               "3 0 obj<</Type/Page/Parent 2 0 R/MediaBox[0 0 300 400]/Resources<</XObject<</C:#5C#C8#D3#E3#20#C7#E1 4 0 R>>>>>>endobj\n"
               "4 0 obj<</Type/XObject/Subtype/Image/Width 1/Height 1/BitsPerComponent 8/ColorSpace/DeviceGray/Length 1>>stream\nA\nendstream endobj\n"
               "5 0 obj<</Type/Outlines/First 6 0 R/Last 6 0 R/Count 1>>endobj\n6 0 obj<</Title(One)/Parent 5 0 R/Dest[3 0 R/Fit]>>endobj\n"
               "trailer<</Root 1 0 R/Size 7>>\n%%EOF\n");
    file.close();
    static_cast<void>(QProcess::execute(atlas::app::QpdfInspector::locate(), {raw, pdf}));
    QPdfDocument document;
    document.load(pdf);
    QFile bytes{pdf};
    require(bytes.open(QIODevice::ReadOnly), "read");
    require(atlas::app::readOutline(document, bytes.readAll()).size() == 1, "The bookmark is read.");
    checkEveryKind(pdf);
}

// qpdf writes AES for the RC4 of such PDFs; the password and permissions stay.
void checkOldCipher() {
    QTemporaryDir dir;
    const QString pdf = dir.filePath(QStringLiteral("rc4.pdf"));
    require(QProcess::execute(atlas::app::QpdfInspector::locate(),
                              {QStringLiteral("--allow-weak-crypto"), QStringLiteral("--encrypt"), QString{}, QStringLiteral("owner"),
                               QStringLiteral("128"), QStringLiteral("--force-V4"), QStringLiteral("--extract=n"), QStringLiteral("--"),
                               fixture("A020_annotations.pdf"), pdf}) == 0,
            "qpdf protects the copy");
    Book book{pdf};
    for (auto a : everyKind(0)) book.add(std::move(a));
    const auto before = atlas::app::checkDocumentCapabilities(book.pdf, {}, {});
    const auto saved = book.save();
    require(saved.ok, "The protected PDF takes the comments it allows: " + saved.reason.toStdString());
    const auto after = atlas::app::checkDocumentCapabilities(book.pdf, {}, {});
    require(!before.assessment.capabilities.canCopyText && !after.assessment.capabilities.canCopyText
                && after.assessment.capabilities.canEmbedAnnotations, "Its permissions are as they were.");
}

// Some programs copy a page and leave one comment in both pages' lists.
void checkSharedComment() {
    QTemporaryDir dir;
    const QString raw = dir.filePath(QStringLiteral("raw.pdf"));
    const QString pdf = dir.filePath(QStringLiteral("shared.pdf"));
    QFile file{raw};
    require(file.open(QIODevice::WriteOnly), "write");
    file.write("%PDF-1.7\n1 0 obj<</Type/Catalog/Pages 2 0 R>>endobj\n2 0 obj<</Type/Pages/Count 2/Kids[3 0 R 4 0 R]>>endobj\n"
               "3 0 obj<</Type/Page/Parent 2 0 R/MediaBox[0 0 300 400]/Annots[5 0 R]>>endobj\n"
               "4 0 obj<</Type/Page/Parent 2 0 R/MediaBox[0 0 300 400]/Annots[5 0 R]>>endobj\n"
               "5 0 obj<</Type/Annot/Subtype/Square/Rect[50 50 150 120]/C[1 0 0]/P 3 0 R/BS<</W 2>>/NM(both)/Contents(twice)/F 4>>endobj\n"
               "trailer<</Root 1 0 R/Size 6>>\n%%EOF\n");
    file.close();
    static_cast<void>(QProcess::execute(atlas::app::QpdfInspector::locate(), {raw, pdf}));
    const auto onPage = [](Book& book, std::uint32_t page) {
        const auto found = book.editor.onPage(page);
        require(found.size() == 1, "One comment on the page.");
        return found.front()->id;
    };
    {
        Book book{pdf};
        const std::string ids[] = {onPage(book, 1)};
        book.unlockAll();
        book.run(book.editor.remove(ids));
        const auto outcome = book.save();
        require(outcome.ok, "Deleting it on the second page is saved: " + outcome.reason.toStdString());
        requireAllSaved(book, 1, "Shared, deleted");
        require(book.editor.onPage(0).size() == 1, "The first page keeps it.");
    }
    Book book{pdf};
    const auto first = *book.editor.find(onPage(book, 0));
    const std::string second[] = {onPage(book, 1)};
    book.run(book.editor.setStyle(second, {0x0B4FAEFFu, {}, {}}));
    const auto outcome = book.save();
    require(outcome.ok, "Changing it on the second page is saved: " + outcome.reason.toStdString());
    requireAllSaved(book, 2, "Shared, changed");
    require(book.editor.find(first.id)->color == first.color && book.editor.find(second[0])->color == 0x0B4FAEFFu, "Only the second page changes.");

    // The status notes stand on the page that lets it go: the other page keeps the status.
    const QString judged = dir.filePath(QStringLiteral("judged.pdf"));
    QFile rawToo{raw};
    require(rawToo.open(QIODevice::ReadOnly), "read");
    QByteArray text = rawToo.readAll();
    rawToo.close();
    text.replace("/Annots[5 0 R]>>endobj\n4 0 obj", "/Annots[5 0 R 6 0 R 7 0 R]>>endobj\n4 0 obj");
    text.replace("trailer<</Root 1 0 R/Size 6>>",
                 "6 0 obj<</Type/Annot/Subtype/Text/Rect[50 50 70 70]/IRT 5 0 R/StateModel(Review)/State(Accepted)/T(Omar)/Contents(Accepted)/F 30/M(D:20260101000000Z)>>endobj\n"
                 "7 0 obj<</Type/Annot/Subtype/Popup/Rect[50 50 90 90]/Parent 5 0 R>>endobj\ntrailer<</Root 1 0 R/Size 8>>");
    require(rawToo.open(QIODevice::WriteOnly) && rawToo.write(text) == text.size(), "write");
    rawToo.close();
    static_cast<void>(QProcess::execute(atlas::app::QpdfInspector::locate(), {raw, judged}));
    Book kept{judged};
    require(kept.editor.find(onPage(kept, 1))->review.status == "accepted", "Both pages show the status.");
    kept.unlockAll();
    const std::string here[] = {onPage(kept, 0)};
    kept.run(kept.editor.remove(here));
    const auto once = kept.save();
    require(once.ok, "Deleting it where its status stands is saved: " + once.reason.toStdString());
    kept.open();
    require(kept.editor.onPage(0).empty() && kept.editor.find(onPage(kept, 1))->review.status == "accepted", "The other page keeps it.");
    kept.unlockAll();
    const std::string last[] = {onPage(kept, 1)};
    kept.run(kept.editor.remove(last));
    const auto twice = kept.save();
    kept.open();
    require(twice.ok && kept.editor.all().empty(), "Then the last page lets it go: " + twice.reason.toStdString());
    require(atlas::app::QpdfAnnotationReader::read(atlas::app::QpdfInspector::locate(), kept.pdf, {}).reviewMarks.empty(), "And no page keeps a note about it.");
}

// A highlight that becomes an underline, a line that becomes an arrow: the same
// comment in the PDF, with its note, and undone there too.
void checkOtherKind() {
    Book book{fixture("A001_simple_text.pdf")};
    std::string mark, line;
    for (const Annotation& a : everyKind(0)) {
        const auto id = book.add(a);
        if (a.kind == Kind::highlight) mark = id;
        if (a.kind == Kind::line) line = id;
    }
    const auto count = book.editor.all().size();
    require(book.save().ok, "saved");
    book.open();
    const std::string marks[] = {mark};
    const std::string lines[] = {line};
    Style end;
    end.toEnd = LineEnd::diamond;
    book.run(book.editor.setMarkup(marks, Kind::squiggly));
    book.run(book.editor.setStyle(lines, end));
    const auto outcome = book.save();
    require(outcome.ok, "Another kind is saved: " + outcome.reason.toStdString());
    requireAllSaved(book, count, "Other kinds");
    require(book.editor.find(mark)->kind == Kind::squiggly && !book.editor.find(mark)->contents.empty()
                && book.editor.find(line)->kind == Kind::arrow && book.editor.find(line)->toEnd == LineEnd::diamond,
            "The same comments, of another kind.");
    const auto now = book.read(book.pdf);
    require(now.annotations.size() == count && std::ranges::count_if(now.annotations, [](const Annotation& a) { return a.kind == Kind::squiggly; }) == 2,
            "And so they are in the PDF.");
}

// A page is put in front by another program while Atlas has work of its own.
void checkInsertedPage() {
    Book book{fixture("A020_annotations.pdf")};
    const auto saved = book.add(everyKind(1).front());
    require(book.save().ok, "saved");
    book.open();
    const auto count = book.editor.all().size();
    const auto mine = book.add(everyKind(1).back());
    const QString longer = book.dir.filePath(QStringLiteral("longer.pdf"));
    require(QProcess::execute(atlas::app::QpdfInspector::locate(),
                              {book.pdf, QStringLiteral("--pages"), fixture("A001_simple_text.pdf"), QStringLiteral("1"), book.pdf,
                               QStringLiteral("1-z"), QStringLiteral("--"), longer}) == 0, "qpdf puts a page in front");
    require(QFile::remove(book.pdf) && QFile::rename(longer, book.pdf), "replaced");
    {
        auto snapshot = book.store->load("doc");
        const auto reading = book.read(book.pdf);
        book.lastReading = reconcile(snapshot.stored, reading.annotations, newId, {snapshot.source.pageCount, reading.pageCount});
        book.store->replace("doc", snapshot.stored.revision,
                            {book.lastReading.annotations, book.lastReading.pdfVersions,
                             {atlas::app::fileRevision(book.pdf), reading.fileId, reading.pageCount}, {}});
        book.open();
        // The bookmarks follow the PDF first, as when the app opens the book.
        QPdfDocument document;
        document.load(book.pdf);
        QFile file{book.pdf};
        require(file.open(QIODevice::ReadOnly), "read");
        const auto base = atlas::app::baseFromOutline(atlas::app::readOutline(document, file.readAll()), atlas::app::fileRevision(book.pdf));
        const auto known = book.outline->load("doc");
        require(base && known.base, "bookmarks");
        auto merged = atlas::bookmarks::reconcile("doc", known.nodes, *known.base, *base);
        book.outline->commitReconcile("doc", known.revision, {*base, std::move(merged.nodes), std::move(merged.removed)});
    }
    require(book.editor.all().size() == count + 1 && book.lastReading.added == 0 && book.lastReading.conflicts == 0, "Nothing is doubled.");
    require(book.editor.find(saved)->page == 2 && book.editor.find(mine)->page == 2, "Both are on the page they were drawn on.");
    const auto outcome = book.save();
    require(outcome.ok, "And saved there: " + outcome.reason.toStdString());
    requireAllSaved(book, count + 1, "Inserted page");
}

// Atlas is ended in the middle of a save with comments, at every step.
int crashSave(const QStringList& args) {
    const QDir root{args.at(2)};
    const auto database = fsPath(root.filePath(QStringLiteral("library.sqlite3")));
    atlas::bookmarks::SqliteBookmarkOverlay outline{database};
    SqliteAnnotationStore store{database};
    const auto overlay = outline.load("doc");
    AnnotationEditor editor{"doc"};
    if (!editor.load(store.load("doc").stored).ok) return 75;
    SafeSaveInput input;
    input.path = args.at(3);
    input.documentId = "doc";
    input.base = overlay.base;
    input.overlayRevision = overlay.revision;
    const atlas::bookmarks::BookmarkEditor bookmarks{"doc", overlay.nodes, overlay.base, overlay.revision};
    for (const auto* node : bookmarks.inOrder()) input.nodes.push_back(*node);
    input.backupRoot = fsPath(root.filePath(QStringLiteral("backups")));
    input.comments = atlas::app::SaveComments{editor.saveSnapshot(), &store};
    const auto phase = args.at(4).toStdString();
    const auto outcome = atlas::app::saveOutlineSafely(outline, input, [&phase](std::string_view step) {
        if (step == phase) std::_Exit(73);
        return true;
    });
    std::cerr << outcome.reason.toStdString();
    return 74;
}

// Edits of every kind at random, saved again and again into one book. What Atlas shows
// before a save, it shows after it, and one who knows only the file reads the same.
void checkRandomSaves(std::uint32_t firstSeed, std::uint32_t rounds) {
    for (std::uint32_t round = 0; round < rounds; ++round) {
        const std::uint32_t seed = firstSeed + round;
        Book book{fixture(round % 2 == 0 ? "A020_annotations.pdf" : "A011_visual_geometry.pdf")};
        std::vector<PageSize> pages;
        {
            QPdfDocument document;
            document.load(book.pdf);
            for (int page = 0; page < document.pageCount(); ++page) {
                const QSizeF size = document.pagePointSize(page);
                pages.push_back({size.width(), size.height()});
            }
        }
        RandomEdits edits{book.editor, seed, pages};
        for (int save = 0; save < 4; ++save) {
            const std::string where = "Seed " + std::to_string(seed) + ", save " + std::to_string(save + 1);
            for (int i = 0; i < 60; ++i) {
                const auto result = edits.step();
                if (result.ok && !result.change.empty()) book.run(result);
                if (edits.pick(9) == 0 && book.editor.canUndo()) book.run(book.editor.undo());
            }
            std::map<std::string, Annotation> shown;
            for (const Annotation* a : book.editor.all()) shown.emplace(a->id, *a);
            const auto saved = book.save();
            if (saved.reason == QStringLiteral("nothingToSave") && book.editor.unstored().empty()) continue; // it all came to nothing
            require(saved.ok, where + " is refused: " + saved.reason.toStdString());
            book.open();
            for (const Annotation* now : book.editor.all(true)) {
                require(shown.contains(now->id), where + ": " + kindName(now->kind) + " " + now->id + " (" + now->contents + ", " + std::to_string(static_cast<int>(now->state))
                                                     + ", answers " + now->replyTo + ", " + now->pdfRef + ") was not shown before.");
            }
            requireAllSaved(book, shown.size(), where);
            const auto alike = [&where](const Annotation& was, const Annotation& now, const std::string& who) {
                const Rect a = bounds(was), b = bounds(now);
                const auto close = [](double p, double q) { return std::abs(p - q) < 0.002; };
                const std::string which = where + ", " + who + ", " + kindName(was.kind) + " " + was.id + ": ";
                require(was.kind == now.kind && was.page == now.page, which + "another kind or page.");
                const auto place = [](const Annotation& one, const Rect& r) {
                    return std::to_string(r.left) + " " + std::to_string(r.top) + " " + std::to_string(r.right) + " " + std::to_string(r.bottom) + " turned "
                           + std::to_string(one.turn) + " of " + std::to_string(one.aspect);
                };
                require(close(a.left, b.left) && close(a.top, b.top) && close(a.right, b.right) && close(a.bottom, b.bottom),
                        which + "another place (" + place(was, a) + ", then " + place(now, b) + ").");
                require(was.contents == now.contents && was.author == now.author && was.subject == now.subject, which + "other words.");
                require(was.color == now.color && std::abs(was.opacity - now.opacity) < 0.01f && (was.kind == Kind::note || followsWords(was.kind) || std::abs(was.width - now.width) < 0.01f),
                        which + "another look (" + std::to_string(was.color) + " " + std::to_string(was.opacity) + " " + std::to_string(was.width) + ", then "
                            + std::to_string(now.color) + " " + std::to_string(now.opacity) + " " + std::to_string(now.width) + ").");
                require(std::abs(std::remainder(was.turn - now.turn, 360.0f)) < 0.1f, which + "turned another way.");
                // Not the dates: a save gives what counts now a later one than what the PDF has already.
                const auto said = [](const Review& r) { return r.status + " " + (r.status.empty() ? "" : r.statusBy) + (r.checked ? " ticked " + r.checkedBy : ""); };
                require(said(was.review) == said(now.review), which + "another status (" + said(was.review) + ", then " + said(now.review) + ").");
                require(was.locked == now.locked, which + "another lock.");
                require(was.strokes.size() == now.strokes.size() && was.quads.size() == now.quads.size(), which + "other lines.");
            };
            std::map<std::string, std::string> idAt; // where it is in the file -> its ID here
            for (const Annotation* now : book.editor.all()) {
                const auto was = shown.find(now->id);
                require(was != shown.end(), where + ": " + now->id + " is new after the save.");
                alike(was->second, *now, "in Atlas");
                require(was->second.replyTo == now->replyTo && was->second.hidden == now->hidden, where + ": answers another, or hidden another way.");
                require(book.editor.groupOf(now->id).size() > 1 == !was->second.group.empty(), where + ": in another group.");
                idAt.emplace(now->pdfRef + "/" + (now->pdfIndex ? std::to_string(*now->pdfIndex) + "/" + std::to_string(now->page) : ""), now->id);
            }
            const auto fresh = reconcile({}, book.read(book.pdf).annotations, newId);
            AnnotationEditor stranger{"doc"};
            require(stranger.load({fresh.annotations, fresh.pdfVersions, {}, 0}).ok, where + ": the file loads by itself.");
            std::map<std::string, std::string> known; // the stranger's ID -> ours
            for (const Annotation* a : stranger.all()) {
                const auto at = idAt.find(a->pdfRef + "/" + (a->pdfIndex ? std::to_string(*a->pdfIndex) + "/" + std::to_string(a->page) : ""));
                require(at != idAt.end(), where + ": the file has a comment Atlas does not show.");
                known.emplace(a->id, at->second);
            }
            require(known.size() == shown.size(), where + ": the file has " + std::to_string(known.size()) + " of " + std::to_string(shown.size()) + " comments.");
            for (const Annotation* a : stranger.all()) {
                const Annotation& was = shown.at(known.at(a->id));
                alike(was, *a, "in the file");
                require((a->replyTo.empty() ? std::string{} : known.at(a->replyTo)) == was.replyTo, where + ": the file has the answer under another comment.");
                std::set<std::string> theirs, ours;
                for (const auto& id : stranger.groupOf(a->id)) theirs.insert(known.at(id));
                for (const auto& id : book.editor.groupOf(was.id)) ours.insert(id);
                require(theirs == ours, where + ": the file has another group.");
            }
        }
    }
}

void checkKilledSaves() {
    for (const char* phase : {"write", "verify", "beforeReplace", "replace", "afterReplace", "reindex", "commitOverlay", "commitComments", "afterOverlayCommit"}) {
        Book book{fixture("A020_annotations.pdf")};
        const auto count = book.editor.all().size();
        std::vector<std::string> mine;
        for (auto a : everyKind(0)) mine.push_back(book.add(std::move(a)));
        static_cast<void>(book.input()); // the bookmarks are known, as in an open book
        const auto original = sha(book.pdf);
        book.outline.reset();
        book.store.reset();
        QProcess child;
        child.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--crash-save"), book.dir.path(), book.pdf, QString::fromLatin1(phase)});
        require(child.waitForFinished(60000) && child.exitCode() == 73,
                std::string{"Ended at "} + phase + ": " + std::to_string(child.exitCode()) + ' ' + child.readAllStandardError().toStdString());
        const auto database = fsPath(book.dir.filePath(QStringLiteral("library.sqlite3")));
        book.outline = std::make_unique<atlas::bookmarks::SqliteBookmarkOverlay>(database);
        book.store = std::make_unique<SqliteAnnotationStore>(database);
        const auto recovery = atlas::app::recoverOutlineSave(*book.outline, book.pdf, "doc", fsPath(book.dir.filePath(QStringLiteral("backups"))));
        require(recovery != atlas::app::SaveRecovery::required, std::string{"Settled without a question after "} + phase);
        book.open();
        require(book.editor.all(true).size() == count + mine.size(), std::string{"Every comment once after "} + phase + ": "
                                                                       + std::to_string(book.editor.all(true).size()));
        const auto state = sha(book.pdf) == original ? StorageState::localOnly : StorageState::embedded;
        for (const auto& id : mine)
            require(book.editor.find(id) != nullptr && book.editor.find(id)->state == state, std::string{"Its state is true after "} + phase);
        require(state == StorageState::embedded || book.save().ok, std::string{"It can be saved again after "} + phase);
    }
}

void checkNumbers() {
    atlas::app::PdfSourceOutline source;
    const QByteArray update = atlas::app::QpdfOutlineWriter::updateDocument(
        source, {{QStringLiteral("obj:1 0 R"), QJsonArray{1.5e-7, -2e-9, 1e21, 0.25, QStringLiteral("u:1.5e-07 \\\" 2e-9")}}});
    require(update.contains("[0.00000015,-0.000000002,1000000000000000000000,0.25,"), "Numbers are written in full: " + update.toStdString());
    require(update.contains("u:1.5e-07 \\\\\\\" 2e-9"), "Words are left as they are: " + update.toStdString());
}

} // namespace

int main(int argc, char** argv) {
#ifdef Q_OS_WIN
    qputenv("QT_QPA_PLATFORM", "windows"); // no window opens; "offscreen" has no fonts for the typed text
#endif
    QGuiApplication app{argc, argv};
    if (app.arguments().size() == 5 && app.arguments().at(1) == QStringLiteral("--crash-save")) return crashSave(app.arguments());
    try {
        if (app.arguments().size() == 4 && app.arguments().at(1) == QStringLiteral("--random")) { // first seed, how many
            checkRandomSaves(app.arguments().at(2).toUInt(), app.arguments().at(3).toUInt());
            std::cout << "Random saves passed.\n";
            return EXIT_SUCCESS;
        }
        if (qEnvironmentVariableIsSet("ATLAS_LOCAL_PDFS")) {
            checkLocalFiles();
            return EXIT_SUCCESS;
        }
        for (const char* name : {"A001_simple_text.pdf", "A002_geometry_labels.pdf", "A003_outlines_links.pdf", "A011_visual_geometry.pdf",
                                 "A013_image_only.pdf", "A020_annotations.pdf"}) {
            checkEveryKind(fixture(name));
        }
        checkPacked();
        checkNumbers();
        checkBookmarkKinds();
        checkOldCodePageName();
        checkOldCipher();
        checkChanges();
        checkReviews();
        checkGroups();
        checkRandomSaves(1, 4);
        checkReplaced();
        checkFirstInPack();
        checkFailures();
        checkSharedComment();
        checkOtherKind();
        checkInsertedPage();
        checkKilledSaves();
        checkCopies();
        checkFlattenedDrawings();
        checkProtected();
        checkOnlyWhatChanged();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "Annotation save tests passed.\n";
    return EXIT_SUCCESS;
}
