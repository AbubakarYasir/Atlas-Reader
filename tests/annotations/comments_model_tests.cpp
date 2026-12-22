// N6.4: the Comments panel's rows and the shared Undo, on a copy of fixture A020.

#include "app/annotations/AnnotationDocument.h"
#include "app/annotations/CommentExport.h"
#include "app/annotations/CommentImport.h"
#include "app/annotations/CommentInterchange.h"
#include "app/annotations/CommentSummary.h"
#include "app/annotations/CommentsModel.h"
#include "app/document/DocumentCapabilityCheck.h"
#include "app/history/DocumentHistory.h"
#include "app/index/SqliteLibraryIndex.h"

#include <QGuiApplication>
#include <QBuffer>
#include <QDeadlineTimer>
#include <QRegularExpression>
#include <QEventLoop>
#include <QFile>
#include <QFontDatabase>
#include <QJsonArray>
#include <QJsonDocument>
#include <QXmlStreamReader>
#include <QJsonObject>
#include <QElapsedTimer>
#include <QPdfDocument>
#include <QPdfSelection>
#include <QTemporaryDir>
#include <QUrl>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <optional>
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
QByteArray exported(CommentsModel& model, const QString& file, const QString& format, const QString& scope, QString& error,
                    const QVariantMap& more = {}, int* leftOut = nullptr) {
    bool done = false;
    const auto link = QObject::connect(&model, &CommentsModel::exportFinished, [&](const QString& why, const QUrl&, int left) {
        error = why;
        if (leftOut != nullptr) *leftOut = left;
        done = true;
    });
    QVariantMap info{{QStringLiteral("title"), QStringLiteral("My *book*")}, {QStringLiteral("pageCount"), 3}, {QStringLiteral("pageHeading"), QStringLiteral("Page %1")}};
    info.insert(more);
    model.exportTo(QUrl::fromLocalFile(file), format, scope, info);
    waitFor([&] { return done; }, "the export");
    QObject::disconnect(link);
    QFile result{file};
    return result.open(QIODevice::ReadOnly) ? result.readAll() : QByteArray{};
}

struct ImportResult final {
    QString error;
    int added{};
    int already{};
    int leftOut{};
    QStringList unread{};
};

std::string looks(const Annotation& a) {
    std::string out = a.author + " color " + std::to_string(a.color) + " fill " + std::to_string(a.fill) + " width " + std::to_string(a.width)
                      + " opacity " + std::to_string(a.opacity) + " cloud " + std::to_string(a.cloud) + (a.locked ? " locked" : "") + " dash";
    for (const float length : a.dash) out += " " + std::to_string(length);
    return out + " strokes " + std::to_string(a.strokes.size()) + " quads " + std::to_string(a.quads.size());
}

ImportResult imported(AnnotationDocument& document, const QStringList& files) {
    std::optional<ImportResult> result;
    const auto link = QObject::connect(&document, &AnnotationDocument::imported, [&](const QString& error, int added, int already, int leftOut, int, int, const QStringList& unread) {
        result = ImportResult{error, added, already, leftOut, unread};
    });
    QList<QUrl> urls;
    for (const QString& file : files) urls << QUrl::fromLocalFile(file);
    document.importFrom(urls);
    waitFor([&] { return result.has_value(); }, "the import");
    QObject::disconnect(link);
    return *result;
}

QString written(const QString& path, const QByteArray& bytes) {
    QFile file{path};
    require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), "Writing a test file.");
    return path;
}

// Optional: ATLAS_KEEP_PICTURES names a folder where what was made can be looked at.
void keepForLooking(const QString& name, const QByteArray& bytes) {
    const QString folder = qEnvironmentVariable("ATLAS_KEEP_PICTURES");
    if (!folder.isEmpty()) static_cast<void>(written(folder + u'/' + name, bytes));
}

// A spreadsheet must not run what a stranger wrote, and a long list is made in good time.
void checkLongSummary() {
    std::vector<Annotation> many;
    QHash<QString, QString> words;
    for (int i = 0; i < 3000; ++i) {
        Annotation a;
        a.id = "c" + std::to_string(i);
        a.kind = i % 3 == 0 ? Kind::note : Kind::highlight;
        a.page = static_cast<std::uint32_t>(i / 6);
        a.contents = i == 0 ? "=HYPERLINK(\"x\")" : i % 2 == 0 ? "ملاحظة طويلة على هذا الموضع من الكتاب" : "A note that is long enough to take more than one line of the summary when it is printed on paper.";
        a.author = "أحمد";
        a.created = "2026-12-22T08:00:00Z";
        if (a.kind == Kind::highlight) words.insert(QString::fromStdString(a.id), QStringLiteral("إنما الأعمال بالنيات وإنما لكل امرئ ما نوى"));
        many.push_back(std::move(a));
    }
    atlas::app::CommentExportInfo info;
    info.fileName = QStringLiteral("book.pdf");
    info.pageHeading = QStringLiteral("Page %1");
    info.names = {{QStringLiteral("summary"), QStringLiteral("%1")}, {QStringLiteral("count"), QStringLiteral("%1")}};
    require(atlas::app::commentsToCsv(many, words, info).contains("\"'=HYPERLINK(\"\"x\"\")\""), "A formula stays text.");
    QElapsedTimer clock;
    clock.start();
    QByteArray pdf = atlas::app::commentsToSummary(many, words, info);
    std::cout << "summary of 3000 comments: " << clock.elapsed() << " ms, " << pdf.size() / 1024 << " KB\n";
    keepForLooking(QStringLiteral("long-summary.pdf"), pdf);
    QBuffer buffer{&pdf};
    buffer.open(QIODevice::ReadOnly);
    QPdfDocument made;
    made.load(&buffer);
    require(made.pageCount() > 20, "Many pages.");
    // On smaller paper with larger letters it takes more pages.
    info.paper = QStringLiteral("A5");
    info.textScale = 1.3;
    many.resize(200);
    QByteArray small = atlas::app::commentsToSummary(many, words, info);
    QBuffer smallBuffer{&small};
    smallBuffer.open(QIODevice::ReadOnly);
    QPdfDocument onA5;
    onA5.load(&smallBuffer);
    require(std::abs(onA5.pagePointSize(0).width() - 420) < 2 && onA5.pageCount() * 3000 > made.pageCount() * 200 * 2, "The paper and the size of the letters are as chosen.");
    // No page ends with a heading: a comment stands under the last one.
    for (int page = 0; page < made.pageCount(); page += 7) {
        const QString text = made.getAllText(page).text();
        const auto lowest = [&](const char* words) {
            double y = 0;
            auto found = QRegularExpression{QString::fromLatin1(words)}.globalMatch(text);
            while (found.hasNext())
                y = std::max(y, made.getSelectionAtIndex(page, static_cast<int>(found.next().capturedStart()), 4).boundingRectangle().top());
            return y;
        };
        const double comment = lowest("note|highlight");
        const double heading = lowest("Page \\d");
        require(comment > heading, "A heading is alone at the foot of page " + std::to_string(page + 1) + ": " + std::to_string(heading) + " under " + std::to_string(comment));
    }
}

// Every kind of file brings the comments back as they left, into another copy of the book.
void checkImport(AnnotationDocument& source, const QString& sourceId, const QString& pdf, const QString& folder, const std::filesystem::path& profile) {
    const auto wanted = source.editor().all();
    std::vector<const Annotation*> own;
    std::ranges::copy_if(wanted, std::back_inserter(own), [](const Annotation* a) { return a->kind != Kind::other && !a->hiddenInPdf; });
    for (const char* name : {"/all.fdf", "/all.xfdf", "/all.atlas-comments.json"}) {
        const ImportResult again = imported(source, {folder + QLatin1String(name)});
        require(again.error.isEmpty() && again.added == 0 && again.already == std::ssize(own),
                std::string{"Nothing twice: "} + name + " " + std::to_string(again.added) + " " + std::to_string(again.already));
    }
    const QString clean = folder + QStringLiteral("/clean.pdf"); // three pages, no comments
    require(QFile::copy(QStringLiteral(ATLAS_FIXTURE_DIR "/A003_outlines_links.pdf"), clean), "A book without comments.");
    AnnotationService service{profile};
    int copy = 0;
    for (const QString& name : {folder + QStringLiteral("/all.fdf"), folder + QStringLiteral("/all.xfdf"),
                                folder + QStringLiteral("/all.atlas-comments.json"), pdf}) {
        const std::string label = name.toStdString();
        atlas::index::SqliteLibraryIndex index{profile};
        const std::string id = "clean-" + std::to_string(++copy);
        const QString path = folder + QStringLiteral("/clean%1.pdf").arg(copy);
        require(QFile::copy(pdf, path), "A fresh copy.");
        index.registerOpenedFile(id, fsPath(path));
        AnnotationDocument target;
        target.setService(&service);
        target.attach(path, QString::fromStdString(id));
        waitFor([&] { return target.status() == QStringLiteral("ready"); }, "the copy");
        QStringList there;
        for (const Annotation* a : target.editor().all()) there << QString::fromStdString(a->id);
        target.choose(there);
        static_cast<void>(target.lockSelected(false));
        require(target.removeSelected(), "The copy is emptied.");
        const int before = target.count();
        const ImportResult result = imported(target, {name});
        require(result.error.isEmpty() && result.added == std::ssize(own),
                label + ": " + result.error.toStdString() + " " + std::to_string(result.added) + " of " + std::to_string(own.size()));
        const auto got = target.editor().all();
        for (const Annotation* a : own) {
            const auto twin = std::ranges::find_if(got, [&](const Annotation* b) {
                const auto p = atlas::annotations::bounds(*a);
                const auto q = atlas::annotations::bounds(*b);
                return a->kind == b->kind && a->page == b->page && a->contents == b->contents && std::abs(p.left - q.left) < 0.001 && std::abs(p.bottom - q.bottom) < 0.001;
            });
            const std::string what = label + ": " + atlas::annotations::kindName(a->kind) + " " + a->contents;
            require(twin != got.end(), what + " came over.");
            const Annotation& b = **twin;
            require(a->author == b.author && (a->subject == b.subject || name == pdf) && a->color == b.color && a->fill == b.fill && a->dash == b.dash && std::abs(a->opacity - b.opacity) < 0.01f
                        && std::abs(a->width - b.width) < 0.01f && a->cloud == b.cloud && a->toEnd == b.toEnd && a->strokes.size() == b.strokes.size()
                        && a->quads.size() == b.quads.size() && a->replyTo.empty() == b.replyTo.empty() && a->locked == b.locked
                        && (a->review == b.review || (name == pdf && b.review == atlas::annotations::Review{})),
                    what + " looks the same: " + looks(*a) + " | " + looks(b));
            require(a->modified.empty() || a->modified == b.modified || (name == pdf && !a->subject.empty()), what + " keeps its date.");
        }
        require(target.undo() && target.count() == before, "One step to undo.");
        waitFor([&] { return !target.editor().hasUnstored(); }, "storing");
    }
    // Written by hand the way other programs do.
    AnnotationDocument target;
    target.setService(&service);
    target.attach(folder + QStringLiteral("/clean1.pdf"), QStringLiteral("clean-1"));
    waitFor([&] { return target.status() == QStringLiteral("ready"); }, "the copy again");
    const QByteArray fdf = "%FDF-1.2\r%\xe2\xe3\xcf\xd3\r\n1 0 obj\r<</FDF<</Annots[2 0 R 3 0 R 4 0 R 5 0 R]/F(other.pdf)>>/Type/Catalog>>\rendobj\r"
                           "2 0 obj <</Type/Annot/Subtype/Text/Page 1/Rect[100 700 120 720]/C[1 0 0]/NM(a\\(1\\))/T<FEFF0627062D06450062>/Contents(two\\\nlines \\251 \x8d \\050ok\\051)/Popup 9 0 R>> endobj\n"
                           "3 0 obj<</Type/Annot/Subtype/Text/Page 1/Rect[100 700 120 720]/IRT(a\\(1\\))/Contents(yes)>>endobj\n"
                           "4 0 obj<</Type/Annot/Subtype/Stamp/Page 0/Rect[0 0 50 50]/AP<</N 6 0 R>>>>endobj\n"
                           "5 0 obj<</Type/Annot/Subtype/Text/Page 70/Rect[0 0 9 9]>>endobj\n"
                           "6 0 obj<</Length 9>>stream\nq 1 0 obj\nendstream endobj\ntrailer\n<</Root 1 0 R>>\n%%EOF";
    ImportResult result = imported(target, {written(folder + QStringLiteral("/other.fdf"), fdf)});
    require(result.error.isEmpty() && result.added == 2 && result.leftOut == 2, "Two of four: " + std::to_string(result.added) + " " + std::to_string(result.leftOut));
    const auto isNew = [&target](const char* words) {
        const auto all = target.editor().all();
        const auto at = std::ranges::find(all, std::string{words}, &Annotation::contents);
        require(at != all.end(), std::string{"Read: "} + words);
        return **at;
    };
    const Annotation note = isNew("twolines \u00a9 \u201c (ok)");
    require(note.page == 1 && note.author == "\u0627\u062d\u0645b" && note.color == 0xFF0000FFu && isNew("yes").replyTo == note.id, "Words, name and reply.");
    const QByteArray xfdf = "\xEF\xBB\xBF<?xml version=\"1.0\"?><xfdf xmlns=\"http://ns.adobe.com/xfdf/\" xml:space=\"preserve\"><f href=\"x.pdf\"/><annots>"
                            "<square page=\"0\" rect=\"100,100,200,150\" color=\"#00FF00\" width=\"2\" style=\"dash\" dashes=\"4,4\" flags=\"print\" title=\"X\">"
                            "<contents-richtext><body xmlns=\"http://www.w3.org/1999/xhtml\"><p>rich <b>words</b></p><p>second</p></body></contents-richtext><popup page=\"0\" rect=\"0,0,1,1\"/></square>"
                            "<text page=\"0\" rect=\"1,1,20,20\" flags=\"hidden\"/></annots></xfdf>";
    result = imported(target, {written(folder + QStringLiteral("/other.xfdf"), xfdf)});
    require(result.added == 1 && result.leftOut == 1 && isNew("rich words\nsecond").dash == std::vector<float>{4.0f}, "Rich words and dashes.");
    require(imported(target, {written(folder + QStringLiteral("/page.xfdf"), QByteArray{xfdf}.replace("page=\"0\"", "page=\"9\""))}).error == QStringLiteral("pages"),
            "For pages that are not there.");
    const QByteArray pair = "<?xml version=\"1.0\"?><xfdf xmlns=\"http://ns.adobe.com/xfdf/\"><annots>"
                            "<square page=\"0\" rect=\"300,100,400,150\" color=\"#00FF00\" name=\"g2\" inreplyto=\"g1\" replyType=\"group\"><contents>one of two</contents></square>"
                            "<circle page=\"0\" rect=\"300,200,400,250\" color=\"#00FF00\" name=\"g1\"/></annots></xfdf>";
    require(imported(target, {written(folder + QStringLiteral("/pair.xfdf"), pair)}).added == 2 && target.editor().groupOf(isNew("one of two").id).size() == 2, "A group is read.");
    // New words, with or without old ones to strike out, are one comment on every way out and in.
    {
        std::vector<Annotation> marks(2);
        for (Annotation& mark : marks) {
            mark.kind = atlas::annotations::Kind::caret;
            mark.color = 0xFF0000FF;
            mark.author = "Sara";
        }
        marks[0].id = "caret-1";
        marks[0].contents = "put this in";
        marks[0].rect = {0.3, 0.3, 0.31, 0.31};
        marks[1].id = "caret-2";
        marks[1].contents = "put this instead";
        marks[1].rect = {0.295, 0.405, 0.305, 0.415};
        marks[1].quads = {atlas::annotations::quadFromRect({0.2, 0.39, 0.3, 0.41})};
        const auto book = atlas::app::QpdfAnnotationReader::read(atlas::app::QpdfInspector::locate(), folder + QStringLiteral("/clean1.pdf"), {});
        require(book.ok, "The book is read.");
        atlas::app::CommentExportInfo info;
        const std::pair<const char*, QByteArray> files[] = {{"/new.fdf", atlas::app::commentsToFdf(marks, book, QStringLiteral("b.pdf"))},
                                                            {"/new.xfdf", atlas::app::commentsToXfdf(marks, book, QStringLiteral("b.pdf"))},
                                                            {"/new.atlas-comments.json", atlas::app::commentsToJson(marks, {}, info, QStringLiteral("2"), QStringLiteral("2026-12-22T00:00:00Z"))}};
        for (const auto& [name, bytes] : files) {
            keepForLooking(QString::fromLatin1(name + 1), bytes);
            const auto now = imported(target, {written(folder + QLatin1String(name), bytes)});
            require(now.added == 2 && now.leftOut == 0, std::string{name} + ": " + std::to_string(now.added) + " added, " + std::to_string(now.leftOut) + " left out " + now.error.toStdString());
            const Annotation in = isNew("put this in");
            const Annotation instead = isNew("put this instead");
            require(in.kind == marks[0].kind && in.quads.empty() && std::abs(in.rect.left - 0.3) < 0.001 && std::abs(in.rect.bottom - 0.31) < 0.001, std::string{name} + ": Insert Text.");
            require(instead.kind == marks[1].kind && instead.quads.size() == 1 && instead.group.empty() && instead.color == 0xFF0000FF
                        && std::abs(instead.quads[0].bottomRight.y - 0.41) < 0.001, std::string{name} + ": Replace Text.");
            require(target.undo(), "Taken back.");
        }
    }
    // Two readers say the same of one comment; an answer stands on another page, before what it answers.
    const QByteArray talk = "<?xml version=\"1.0\"?><xfdf xmlns=\"http://ns.adobe.com/xfdf/\"><annots>"
                            "<text page=\"1\" rect=\"100,700,120,720\" name=\"r1\" inreplyto=\"q\" title=\"Ali\"><contents>agreed</contents></text>"
                            "<text page=\"0\" rect=\"100,100,120,120\" name=\"q\" title=\"X\"><contents>is it so?</contents></text>"
                            "<text page=\"0\" rect=\"100,100,120,120\" name=\"r2\" inreplyto=\"q\" title=\"Omar\"><contents>agreed</contents></text>"
                            "<text page=\"0\" rect=\"300,300,320,320\" name=\"a\" inreplyto=\"b\"><contents>ring a</contents></text>"
                            "<text page=\"0\" rect=\"300,300,320,320\" name=\"b\" inreplyto=\"a\"><contents>ring b</contents></text></annots></xfdf>";
    result = imported(target, {written(folder + QStringLiteral("/talk.xfdf"), talk)});
    require(result.added == 5 && target.editor().repliesTo(isNew("is it so?").id).size() == 2, "Both answers come: " + std::to_string(result.added) + ", " + std::to_string(result.already) + ", left out " + std::to_string(result.leftOut));
    for (const Annotation* reply : target.editor().repliesTo(isNew("is it so?").id)) require(reply->page == 0, "An answer is on the page of its comment.");
    require(isNew("ring a").replyTo.empty() != isNew("ring b").replyTo.empty(), "A ring is opened.");
    result = imported(target, {written(folder + QStringLiteral("/talk.xfdf"), talk)});
    require(result.added == 0 && result.already == 5, "All are here already: " + std::to_string(result.added));
    require(imported(target, {written(folder + QStringLiteral("/no.json"), "{\"format\":\"other\"}")}).error == QStringLiteral("unreadable")
                && imported(target, {written(folder + QStringLiteral("/no.txt"), "words")}).error == QStringLiteral("unreadable")
                && imported(target, {folder + QStringLiteral("/none.fdf")}).error == QStringLiteral("unreadable")
                && imported(target, {clean}).error == QStringLiteral("nothing"),
            "What is no list of comments is told.");
    // Three readers send their files back: what two of them have comes once, and all of it is one step.
    const auto sent = [&](const QString& name, const QByteArray& own) {
        return written(folder + name, "<?xml version=\"1.0\"?><xfdf xmlns=\"http://ns.adobe.com/xfdf/\"><f href=\"C:\\Books\\my%20book.pdf\"/><annots>"
                                      "<text page=\"0\" rect=\"200,100,220,120\" name=\"q\" title=\"X\"><contents>for everyone</contents></text>"
                                      "<text page=\"0\" rect=\"200,100,220,120\" name=\"r\" inreplyto=\"q\" title=\"" + own + "\"><contents>from " + own + "</contents></text></annots></xfdf>");
    };
    const auto count = target.editor().size();
    result = imported(target, {sent(QStringLiteral("/ali.xfdf"), "Ali"), folder + QStringLiteral("/none.fdf"), sent(QStringLiteral("/omar.xfdf"), "Omar")});
    require(result.error.isEmpty() && result.added == 3 && result.already == 1 && result.unread == QStringList{QStringLiteral("none.fdf")}, "One comment, two answers, one file that is not there.");
    require(target.editor().repliesTo(isNew("for everyone").id).size() == 2, "Both answer the same comment.");
    require(target.undo() && target.editor().size() == count, "One step takes all of it back.");
    {
        QFile file{folder + QStringLiteral("/ali.xfdf")};
        require(file.open(QIODevice::ReadOnly) && atlas::app::bookOfComments(file.readAll()) == QStringLiteral("my%20book.pdf"), "The book it names, without its folder.");
    }
    require(atlas::app::bookOfComments("words").isEmpty(), "No list, no book.");
    // A date from anywhere in the world is the same moment here.
    const auto dated = atlas::app::readCommentFile(R"({"format":"atlas-comments","schemaVersion":"1.0.0","comments":[{"id":"d","page":0,"kind":"note",
        "rect":[0.1,0.1,0.13,0.12],"contents":"later","created":"2026-12-22T01:30:00+05:00","modified":"2026-12-22"}]})", {}, {}, std::vector<atlas::annotations::PageFrame>(3));
    require(dated.comments.size() == 1 && dated.comments.front().created == "2026-12-21T20:30:00Z", "Its date in UTC.");
    // Damaged at any place: read or refused, never a crash or a hang.
    const std::vector<atlas::annotations::PageFrame> pages(3);
    for (const QByteArray& whole : {fdf, xfdf}) {
        for (qsizetype i = 0; i < whole.size(); ++i) {
            static_cast<void>(atlas::app::readCommentFile(whole.first(i), {}, {}, pages));
            QByteArray broken = whole;
            broken[i] = static_cast<char>(broken[i] ^ 0x15);
            static_cast<void>(atlas::app::readCommentFile(broken, {}, {}, pages));
        }
    }
    static_cast<void>(atlas::app::readCommentFile("%FDF-1.2\n1 0 obj " + QByteArray(100'000, '['), {}, {}, pages));
    target.detach();
    source.attach(pdf, sourceId);
}

// Who answers whom, what is not sent yet, and what reviewers said.
void checkTalk(AnnotationDocument& document, CommentsModel& model, const QString& id) {
    const auto ownStatus = [&](const QString& one) { return document.info(one).value(QStringLiteral("status")).toString(); };
    document.setProperty("author", QStringLiteral("Zayd"));
    const QString first = document.reply(id, QStringLiteral("first answer"));
    const QString second = document.reply(id, QStringLiteral("second answer"));
    const QString nested = document.reply(first, QStringLiteral("to the first"));
    waitFor([&] { return model.rowOf(nested) >= 0; }, "the answers in the list");
    const QVariantList talk = document.repliesTo(id);
    require(talk.size() == 3 && talk[0].toMap().value(QStringLiteral("id")) == first && talk[1].toMap().value(QStringLiteral("id")) == nested
                && talk[1].toMap().value(QStringLiteral("depth")).toInt() == 1 && talk[2].toMap().value(QStringLiteral("depth")).toInt() == 0,
            "An answer to an answer stands under it.");
    require(document.info(nested).value(QStringLiteral("talk")).toString() == id && model.rowOf(nested) == model.rowOf(id) + 2
                && model.data(model.index(model.rowOf(nested)), CommentsModel::DepthRole).toInt() == 1, "In the panel too.");

    require(document.setReviewStatus(QStringLiteral("completed"), first) && ownStatus(first) == QStringLiteral("completed") && ownStatus(id).isEmpty(), "An answer has a status of its own.");
    require(document.setCheckmark(true, nested) && document.setDetails({{QStringLiteral("author"), QStringLiteral("Umar")}}, nested)
                && document.info(nested).value(QStringLiteral("checked")).toBool() && document.info(nested).value(QStringLiteral("author")) == QStringLiteral("Umar"), "And a checkmark and a name.");

    // Found by whoever wrote in it, or only by who began.
    waitFor([&] { return model.allAuthors().contains(QStringLiteral("Umar")); }, "the new name");
    const int all = model.shown();
    model.setAuthors({QStringLiteral("Umar")});
    require(model.shown() == 1 && model.allAuthors().contains(QStringLiteral("Umar")), "Found by the name on an answer.");
    model.setFirstAuthorOnly(true);
    require(model.shown() == 0 && !model.allAuthors().contains(QStringLiteral("Umar")), "Not when only the first author counts.");
    model.setFirstAuthorOnly(false);
    model.setAuthors({});
    model.setWords({QStringLiteral("yes")});
    const int written = model.shown();
    model.setWords({QStringLiteral("no")});
    require(written > 0 && model.shown() > 0 && written + model.shown() == all, "With a note and without.");
    model.setWords({});
    model.setDays(1);
    const int today = model.shown();
    require(today > 0 && today < all, "Written or answered today, and none without a date.");
    model.setDays(100000);
    require(model.shown() >= today && model.shown() < all, "Every comment with a date.");
    model.setDays(0);
    require(model.shown() == all, "Any time shows all, without a date too.");

    const QString top = model.data(model.index(0), CommentsModel::GroupRole).toString();
    require(!model.anyClosed(), "Nothing is closed.");
    model.setReversed(true);
    require(model.data(model.index(0), CommentsModel::GroupRole).toString() != top, "The last page first.");
    model.collapseAll(true);
    require(model.anyClosed(), "Closed groups are known.");
    model.collapseAll(false);
    model.setReversed(false);

    // Each status there was, and what is not in the PDF yet.
    QVariantList marks;
    const auto link = QObject::connect(&document, &AnnotationDocument::reviewHistoryReady, [&](const QString& about, const QVariantList& found) { if (about == first) marks = found; });
    document.askReviewHistory(first);
    waitFor([&] { return !marks.isEmpty(); }, "the review history");
    QObject::disconnect(link);
    require(marks.size() == 1 && marks[0].toMap().value(QStringLiteral("state")) == QStringLiteral("completed") && marks[0].toMap().value(QStringLiteral("by")) == QStringLiteral("Zayd"), "What was said just now.");

    // A draft is an answer only when the book is saved.
    document.setDraft(second, QStringLiteral("not yet"));
    require(document.repliesTo(id).size() == 3 && document.draftFor(second) == QStringLiteral("not yet"), "It waits.");
    document.finishDrawing();
    require(document.repliesTo(id).size() == 4 && document.draftFor(second).isEmpty(), "It goes with the save.");
    while (document.canUndo() && !document.info(first).isEmpty()) require(document.undo(), "Back to before.");
    waitFor([&] { return model.rowOf(first) < 0; }, "the list as it was");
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

    // Step by step through the list, also in a closed group; several chosen at once.
    const QStringList shown = model.shownIds();
    require(shown.size() == 17 && model.neighbour({}, 1) == shown.front() && model.neighbour({}, -1) == shown.back()
                && model.neighbour(shown.front(), 1) == shown[1] && model.neighbour(shown.back(), 1).isEmpty(),
            "Previous and next.");
    model.collapseAll(true);
    require(model.rowCount() == 3 && model.neighbour(shown[3], -1) == shown[2], "Closed groups are walked too.");
    model.collapseAll(false);
    require(rowsOf(model, CommentsModel::CommentRow) == 17, "All open.");
    const int from = model.rowOf(shown[2]);
    require(model.idsBetween(model.rowOf(shown[5]), from) == shown.mid(2, 4), "A range, replies left out.");
    checkTalk(document, model, shown[3]);
    document.choose(shown);
    require(document.selection().size() == 17, "On every page at once.");
    document.toggleChosen(shown[4]);
    require(document.selection().size() == 16 && !document.selection().contains(shown[4]), "One less.");
    document.choose({});
    const QString color = model.data(model.index(model.rowOf(note)), CommentsModel::ColorRole).value<QColor>().name();
    model.setColors({color});
    require(model.shown() >= 1 && model.shown() < 17 && model.shownIds().contains(note) && model.allColors().size() > 1, "Only one colour.");
    model.setColors({});

    // Reviewed: listed by status and by checkmark, and shown alone.
    document.choose(shown.mid(0, 3));
    require(document.setReviewStatus(QStringLiteral("rejected")) && document.setCheckmark(true), "Three are reviewed, the first of a kind that files leave out.");
    document.choose(shown.mid(2, 1));
    require(document.setReviewStatus(QStringLiteral("accepted")) && document.selectionInfo().value(QStringLiteral("status")).toString() == QStringLiteral("accepted")
                && document.selectionInfo().value(QStringLiteral("checked")).toBool(), "One again.");
    document.choose({});
    model.setSortBy(CommentsModel::ByStatus);
    const auto groups = [&model] {
        QStringList found;
        for (int row = 0; row < model.rowCount(); ++row) {
            const auto at = model.index(row);
            if (model.data(at, CommentsModel::RowTypeRole).toInt() == CommentsModel::HeaderRow) found << model.data(at, CommentsModel::GroupRole).toString();
        }
        return found;
    };
    const QStringList inMenuOrder{QStringLiteral("accepted"), QStringLiteral("rejected"), QStringLiteral("none")};
    require(groups() == inMenuOrder && model.allStatuses() == inMenuOrder, "In the order of the menu: " + groups().join(u' ').toStdString());
    model.setStatuses({QStringLiteral("rejected")});
    require(model.shown() == 2, "Only the rejected.");
    model.setChecks({QStringLiteral("no")});
    require(model.shown() == 0, "None of them without a tick.");
    model.setStatuses({});
    require(model.shown() == 14, "The rest.");
    model.setChecks({});
    model.setSortBy(CommentsModel::ByCheck);
    require(groups() == QStringList{QStringLiteral("no"), QStringLiteral("yes")}, "Without a tick first: they are left to do.");
    model.setSortBy(CommentsModel::ByPage);

    // The words under a highlight can be searched once they are read.
    require(!wanted.isEmpty(), "Highlights ask for their words.");
    QVariantMap words;
    words.insert(wanted.front(), QStringLiteral("كِتَابٌ عظيم"));
    model.addMarkedText(words);
    while (wanted.size() > 1) wanted.removeLast();
    {
        QString error;
        document.select({note.toStdString()});
        require(document.setDetails({{QStringLiteral("subject"), QStringLiteral("باب \"1\"")}})
                    && document.selectionInfo().value(QStringLiteral("subject")).toString() == QStringLiteral("باب \"1\""), "A subject.");
        document.select({});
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
                    && markdown.contains(QStringLiteral("  - **note**")) && markdown.count(QStringLiteral(", rejected")) == 1 && markdown.count(QStringLiteral(", checked")) == 2,
                "Markdown has headings, quotes and indented replies:\n" + markdown.left(400).toStdString());
        // With chapters and the reader's names for colours.
        const QVariantMap more{{QStringLiteral("chapters"), QVariantList{QVariantMap{{QStringLiteral("page"), 1}, {QStringLiteral("title"), QStringLiteral("باب دوم")}}}},
                               {QStringLiteral("names"), QVariantMap{{QStringLiteral("named.#ffcc00"), QStringLiteral("proof")}, {QStringLiteral("color.#ffcc00"), QStringLiteral("proof")},
                                                                     {QStringLiteral("summary"), QStringLiteral("Summary: %1")}, {QStringLiteral("count"), QStringLiteral("Comments: %1")},
                                                                     {QStringLiteral("csv.page"), QStringLiteral("Page")}}}};
        const QString parted = QString::fromUtf8(exported(model, folder + QStringLiteral("/parts.md"), QStringLiteral("markdown"), QStringLiteral("all"), error, more));
        require(parted.contains(QStringLiteral("\n## Page 1\n")) && parted.contains(QStringLiteral("\n## باب دوم\n\n### Page 2\n"))
                    && parted.contains(QStringLiteral("- **highlight**, proof, Reader")), "Chapters head the pages, and the colour has its name.");
        const QByteArray table = exported(model, folder + QStringLiteral("/all.csv"), QStringLiteral("csv"), QStringLiteral("all"), error, more);
        const QString csv = QString::fromUtf8(table);
        require(table.startsWith("\xEF\xBB\xBF") && csv.startsWith(QStringLiteral("\"Page\",\"csv.chapter\",")) && csv.count(QStringLiteral("\r\n")) == list.size() + 1
                    && csv.contains(QStringLiteral("\"1\",\"\",\"highlight\",\"proof\",\"Reader\",")) && csv.contains(QStringLiteral("\"rejected"))
                    && csv.left(csv.indexOf(u'\r')).endsWith(QStringLiteral("\"csv.comment\",\"csv.subject\",\"csv.created\",\"csv.locked\"")),
                "A table with a row for each comment:\n" + csv.left(500).toStdString());
        const QString summary = folder + QStringLiteral("/summary.pdf");
        for (int time = 0; time < 2; ++time) { // the second replaces the first
            static_cast<void>(exported(model, summary, QStringLiteral("summary"), QStringLiteral("all"), error, more));
            require(error.isEmpty(), "A summary is written: " + error.toStdString());
        }
        if (QFile file{summary}; file.open(QIODevice::ReadOnly)) keepForLooking(QStringLiteral("summary.pdf"), file.readAll());
        QPdfDocument made;
        require(made.load(summary) == QPdfDocument::Error::None && made.pageCount() >= 1, "It is a PDF.");
        const QString said = made.getAllText(0).text();
        require(said.contains(QStringLiteral("Summary: My *book*")) && said.contains(QStringLiteral("Page 1")) && said.contains(QStringLiteral("first thought"))
                    && said.contains(QStringLiteral("proof")), "With the page, the note and the colour's name:\n" + said.left(400).toStdString());
        static_cast<void>(exported(model, pdf, QStringLiteral("summary"), QStringLiteral("all"), error));
        require(error == QStringLiteral("isPdf"), "Never over the book.");
        const QString other = folder + QStringLiteral("/other.pdf");
        require(QFile::copy(QStringLiteral(ATLAS_FIXTURE_DIR "/A001_simple_text.pdf"), other), "Another PDF.");
        static_cast<void>(exported(model, other, QStringLiteral("summary"), QStringLiteral("all"), error));
        require(error == QStringLiteral("isPdf"), "Nor over any other PDF.");
        const QString text = QString::fromUtf8(exported(model, folder + QStringLiteral("/words.txt"), QStringLiteral("text"),
                                                        QStringLiteral("all"), error));
        require(text.contains(QStringLiteral("كِتَابٌ عظيم")) && !text.contains(QStringLiteral("first thought")), "Only the marked words.");
        document.select({note.toStdString()});
        const auto some = QJsonDocument::fromJson(exported(model, folder + QStringLiteral("/some.json"), QStringLiteral("json"),
                                                           QStringLiteral("selected"), error)).object();
        require(some.value(QStringLiteral("comments")).toArray().size() == 2, "The selected note with its reply.");
        document.clearSelection();
        // Less than everything: what the list shows, a type, some pages.
        const auto kindsOf = [&](const QString& scope, const QVariantMap& choices) {
            QStringList kinds;
            for (const auto& c : QJsonDocument::fromJson(exported(model, folder + QStringLiteral("/part.json"), QStringLiteral("json"), scope, error, choices)).object().value(QStringLiteral("comments")).toArray())
                if (c.toObject().value(QStringLiteral("replyTo")).toString().isEmpty()) kinds << c.toObject().value(QStringLiteral("kind")).toString();
            return kinds;
        };
        model.setKinds({QStringLiteral("highlight")});
        const QStringList listed = kindsOf(QStringLiteral("shown"), {});
        require(listed.size() == model.shown() && !listed.isEmpty() && listed.count(QStringLiteral("highlight")) == listed.size(), "Only what the list shows.");
        model.setKinds({});
        require(kindsOf(QStringLiteral("all"), {{QStringLiteral("kinds"), QStringList{QStringLiteral("highlight")}}}) == listed, "The same by choosing the type.");
        const auto first = kindsOf(QStringLiteral("all"), {{QStringLiteral("pages"), QVariantList{1, 1}}});
        const auto later = kindsOf(QStringLiteral("all"), {{QStringLiteral("pages"), QVariantList{2, 3}}});
        require(!first.isEmpty() && !later.isEmpty() && first.size() + later.size() == kindsOf(QStringLiteral("all"), {}).size(), "By pages.");
        kindsOf(QStringLiteral("all"), {{QStringLiteral("pages"), QVariantList{99, 99}}});
        require(error == QStringLiteral("nothing"), "Pages without comments give no file.");
        // Other programs' files hold the same comments, in the PDF's own places.
        const auto own = std::ranges::count_if(list, [](const auto& c) { return c.toObject().value(QStringLiteral("kind")) != QStringLiteral("other"); });
        const QByteArray fdf = exported(model, folder + QStringLiteral("/all.fdf"), QStringLiteral("fdf"), QStringLiteral("all"), error);
        require(error.isEmpty() && fdf.startsWith("%FDF-1.2") && fdf.endsWith("%%EOF\n") && fdf.contains("/F (book.pdf)"), "FDF is written.");
        require(fdf.count("/Type /Annot ") == own + 4 && fdf.count("/IRT ") == 1 + 4 && fdf.count("/StateModel ") == 4 && fdf.count("/QuadPoints ") >= 1, "With every comment.");
        const QByteArray xfdf = exported(model, folder + QStringLiteral("/all.xfdf"), QStringLiteral("xfdf"), QStringLiteral("all"), error);
        // Every stamp and the like is told as left out, also one without words.
        const auto all = document.editor().all();
        const auto others = std::ranges::count_if(all, [](const Annotation* a) { return a->kind == Kind::other && !a->hiddenInPdf; });
        const auto silent = std::ranges::count_if(all, [](const Annotation* a) { return a->kind == Kind::other && !a->hiddenInPdf && a->contents.empty(); });
        require(others > silent && silent > 0, "The book has both.");
        for (const auto& [format, left] : {std::pair{QStringLiteral("fdf"), others}, {QStringLiteral("xfdf"), others}, {QStringLiteral("json"), silent}, {QStringLiteral("csv"), std::ptrdiff_t{0}}}) {
            int leftOut = -1;
            static_cast<void>(exported(model, folder + QStringLiteral("/left.") + format, format, QStringLiteral("all"), error, {}, &leftOut));
            require(leftOut == left, format.toStdString() + " leaves out " + std::to_string(leftOut) + " of " + std::to_string(left));
        }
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
        require(error.isEmpty() && !xml.hasError() && written == own + 4 && answers == 1 + 4, "XFDF is whole: " + std::to_string(written));
        // A group stays one in all three.
        QStringList shapes;
        for (const auto* a : document.editor().onPage(0)) if (a->editable && (a->kind == Kind::rectangle || a->kind == Kind::ellipse)) shapes << QString::fromStdString(a->id);
        document.choose(shapes);
        require(shapes.size() > 1 && document.groupSelected(), "Shapes in a group.");
        const auto among = static_cast<qsizetype>(shapes.size() - 1);
        require(exported(model, folder + QStringLiteral("/group.fdf"), QStringLiteral("fdf"), QStringLiteral("all"), error).count("/RT /Group") == among
                    && exported(model, folder + QStringLiteral("/group.xfdf"), QStringLiteral("xfdf"), QStringLiteral("all"), error).count("replyType=\"group\"") == among
                    && exported(model, folder + QStringLiteral("/group.json"), QStringLiteral("json"), QStringLiteral("all"), error).count("\"group\":") == among + 1,
                "The group is written.");
        require(document.undo(), "Apart again.");
        document.clearSelection();
        exported(model, pdf, QStringLiteral("json"), QStringLiteral("all"), error);
        require(error == QStringLiteral("isPdf"), "Never over the book.");
        exported(model, folder + QStringLiteral("/no such folder/x.json"), QStringLiteral("json"), QStringLiteral("all"), error);
        require(error == QStringLiteral("writeFailed"), "A bad folder is told.");
    }
    checkImport(document, bookmarks.documentId(), pdf, folder, profile);
    const auto found = model.searchComments(QStringLiteral("A reply"), 0);
    require(found.size() == 1 && found[0].toMap().value(QStringLiteral("id")).toString() == note, "Search finds a reply by its comment.");
    require(model.searchComments(QStringLiteral("a REPLY"), 1).isEmpty() && model.searchComments(QStringLiteral(" "), 0).isEmpty(),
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

    // Back to the last saved version: comments and bookmarks together, one step.
    const int before = document.count();
    const int marks = bookmarks.totalCount();
    require(history.undoKind() == QStringLiteral("bookmark.create"), "Undo names what it takes back.");
    require(history.backToPdf(), "There is work to give up.");
    waitFor([&] { return bookmarks.totalCount() == 0 && bookmarks.canUndo(); }, "giving up the bookmarks");
    require(document.unsavedCount() == 0 && document.count() != before, "The comments are the PDF's again.");
    history.undo();
    waitFor([&] { return bookmarks.totalCount() == marks && bookmarks.canRedo(); }, "bringing the bookmarks back");
    require(document.count() == before, "One Undo brings back both.");
    history.redo();
    waitFor([&] { return bookmarks.totalCount() == 0 && bookmarks.canUndo(); }, "and away again");
    require(document.unsavedCount() == 0, "One Redo takes both.");
    history.undo();
    waitFor([&] { return bookmarks.totalCount() == marks && !document.editor().hasUnstored(); }, "and back");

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
    for (const char* font : {"arial.ttf", "segoeui.ttf", "seguisb.ttf"}) // "offscreen" has none
        QFontDatabase::addApplicationFont(QStringLiteral("C:/Windows/Fonts/") + QString::fromLatin1(font));
    if (atlas::app::QpdfInspector::locate().isEmpty()) {
        std::cout << "qpdf not found; comments tests skipped.\n";
        return 0;
    }
    try {
        QTemporaryDir folder;
        require(folder.isValid(), "A temporary folder is required.");
        check(folder.path());
        checkLongSummary();
    } catch (const std::exception& error) {
        std::cerr << "Comments test failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "Comments: list, replies, search and shared undo passed.\n";
    return 0;
}
