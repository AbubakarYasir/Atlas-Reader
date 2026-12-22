// N6.1: annotation model, page geometry for every /Rotate, ink geometry and the
// editing engine with undo (pure C++).

#include "core/annotations/Annotation.h"
#include "core/annotations/AnnotationEditor.h"
#include "core/annotations/ReadingOrder.h"
#include "core/annotations/InkGeometry.h"
#include "core/annotations/PageGeometry.h"
#include "core/annotations/PagePaint.h"
#include "core/bookmarks/Utf8.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace atlas::annotations;

void require(bool condition, std::string_view message) {
    if (!condition) throw std::runtime_error(std::string{message});
}

bool near(double a, double b, double tolerance = 1e-9) { return std::fabs(a - b) <= tolerance; }
bool near(Point a, Point b, double tolerance = 1e-9) { return near(a.x, b.x, tolerance) && near(a.y, b.y, tolerance); }
bool near(const Rect& a, const Rect& b) {
    return near(a.left, b.left) && near(a.top, b.top) && near(a.right, b.right) && near(a.bottom, b.bottom);
}

Annotation inkLine(std::string id, std::uint32_t page, Point from, Point to, int points = 11) {
    Annotation a;
    a.id = std::move(id);
    a.page = page;
    a.kind = Kind::ink;
    Stroke stroke;
    for (int i = 0; i < points; ++i) {
        const double t = static_cast<double>(i) / (points - 1);
        stroke.points.push_back({from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t});
        stroke.pressure.push_back(0.5f);
    }
    a.strokes.push_back(stroke);
    return a;
}

Annotation box(std::string id, Kind kind, Rect rect) {
    Annotation a;
    a.id = std::move(id);
    a.kind = kind;
    a.rect = rect;
    return a;
}

Annotation fromPdf(Annotation a, std::string ref) {
    a.pdfRef = std::move(ref);
    a.state = StorageState::embedded;
    return a;
}

// As a store returns them: drawn in the given order.
StoredAnnotations stored(std::vector<Annotation> annotations) {
    StoredAnnotations out;
    out.annotations = std::move(annotations);
    std::int64_t order = 0;
    for (Annotation& a : out.annotations) a.order = order++;
    return out;
}

AnnotationEditor editorWith(std::vector<Annotation> annotations) {
    AnnotationEditor editor("doc-1");
    require(editor.load(stored(std::move(annotations))).ok, "The test's annotations load.");
    return editor;
}

using Ids = std::vector<std::string>;

std::string drawingOrder(const AnnotationEditor& editor) {
    std::string out;
    for (const Annotation* a : editor.all()) out += a->id;
    return out;
}

void checkPageGeometry() {
    require(normalizedRotation(0) == 0 && normalizedRotation(90) == 90 && normalizedRotation(-90) == 270
                && normalizedRotation(450) == 90 && normalizedRotation(-180) == 180 && normalizedRotation(359) == 0,
            "/Rotate values normalize to 0, 90, 180 or 270.");

    // A crop box away from the origin, wider than tall.
    PageFrame frame;
    frame.box = {50, 100, 650, 500}; // 600 x 400 points
    for (const int rotate : {0, 90, 180, 270}) {
        frame.rotate = rotate;
        const bool turned = rotate == 90 || rotate == 270;
        require(near(frame.displayedWidth(), turned ? 400 : 600) && near(frame.displayedHeight(), turned ? 600 : 400),
                "The displayed size swaps for 90 and 270.");
        for (const Point p : {Point{0, 0}, Point{1, 0}, Point{0, 1}, Point{1, 1}, Point{0.25, 0.75}, Point{0.5, 0.1}}) {
            const PdfPoint user = frame.toPdf(p);
            require(user.x >= 50 - 1e-9 && user.x <= 650 + 1e-9 && user.y >= 100 - 1e-9 && user.y <= 500 + 1e-9,
                    "Fractions map inside the crop box.");
            require(near(frame.fromPdf(user), p), "Page fractions round-trip through PDF user space.");
        }
        const Rect r{0.1, 0.2, 0.4, 0.3};
        const Rect back = frame.fromPdf(frame.toPdf(r));
        require(near(back.left, r.left) && near(back.top, r.top) && near(back.right, r.right) && near(back.bottom, r.bottom),
                "Rects round-trip for every rotation.");
    }
    // The displayed top-left corner for each rotation (the box turned clockwise).
    frame.rotate = 0;
    require(near(frame.toPdf(Point{0, 0}).x, 50) && near(frame.toPdf(Point{0, 0}).y, 500), "Rotate 0: top-left is (x0, y1).");
    frame.rotate = 90;
    require(near(frame.toPdf(Point{0, 0}).x, 50) && near(frame.toPdf(Point{0, 0}).y, 100), "Rotate 90: top-left is (x0, y0).");
    require(near(frame.toPdf(Point{1, 0}).x, 50) && near(frame.toPdf(Point{1, 0}).y, 500), "Rotate 90: top-right is (x0, y1).");
    frame.rotate = 180;
    require(near(frame.toPdf(Point{0, 0}).x, 650) && near(frame.toPdf(Point{0, 0}).y, 100), "Rotate 180: top-left is (x1, y0).");
    frame.rotate = 270;
    require(near(frame.toPdf(Point{0, 0}).x, 650) && near(frame.toPdf(Point{0, 0}).y, 500), "Rotate 270: top-left is (x1, y1).");
    PageFrame empty;
    empty.box = {10, 10, 10, 10};
    require(near(empty.fromPdf(PdfPoint{10, 10}), Point{0, 0}), "A zero-size box gives the origin, not NaN.");
}

void checkModel() {
    Kind kind{};
    for (const Kind k : {Kind::ink, Kind::highlight, Kind::underline, Kind::strikeout, Kind::squiggly, Kind::note,
                         Kind::freeText, Kind::line, Kind::arrow, Kind::rectangle, Kind::ellipse, Kind::polygon, Kind::polyline, Kind::caret, Kind::other}) {
        require(kindFromName(kindName(k), kind) && kind == k, "Kind names round-trip.");
    }
    require(!kindFromName("stamp", kind), "Unknown names are refused.");
    const Annotation ink = inkLine("a", 0, {0.1, 0.2}, {0.5, 0.6});
    const Rect r = bounds(ink);
    require(near(r.left, 0.1) && near(r.top, 0.2) && near(r.right, 0.5) && near(r.bottom, 0.6), "Ink bounds cover its points.");
    Annotation mark;
    mark.kind = Kind::highlight;
    mark.quads = {quadFromRect({0.1, 0.1, 0.5, 0.12}), quadFromRect({0.1, 0.13, 0.3, 0.15})};
    require(near(bounds(mark).bottom, 0.15) && near(bounds(mark).right, 0.5), "Markup bounds cover every line.");
    require(isTextMarkup(Kind::strikeout) && !isTextMarkup(Kind::ink), "Text markup kinds are known.");
    require(unite(Rect{}, r) == r && unite(r, Rect{}) == r, "Uniting with nothing changes nothing.");
}

void checkInkGeometry() {
    const PageSize page{600, 800};
    // Simplify: a straight line collapses to its ends, pressure follows.
    Stroke straight = inkLine("s", 0, {0.1, 0.1}, {0.9, 0.1}, 50).strokes.front();
    Stroke simple = simplify(straight, page, 0.5);
    require(simple.points.size() == 2 && simple.pressure.size() == 2, "A straight stroke keeps only its ends.");
    require(simple.points.front() == straight.points.front() && simple.points.back() == straight.points.back(), "Ends are kept.");
    Stroke corner;
    corner.points = {{0.1, 0.1}, {0.2, 0.1}, {0.3, 0.1}, {0.3, 0.2}, {0.3, 0.3}};
    require(simplify(corner, page, 0.5).points.size() == 3, "A corner is kept.");

    // Hit tests in points.
    Annotation ink = inkLine("i", 0, {0.1, 0.5}, {0.9, 0.5});
    ink.width = 2;
    require(hits(ink, {0.5, 0.5 + 2.0 / 800}, page, 1.0), "Two points from a 2pt stroke hits with 1pt slop.");
    require(!hits(ink, {0.5, 0.5 + 10.0 / 800}, page, 1.0), "Ten points away misses.");
    const Annotation square = box("r", Kind::rectangle, {0.2, 0.2, 0.4, 0.4});
    require(hits(square, {0.2, 0.3}, page, 1.0) && !hits(square, {0.3, 0.3}, page, 1.0),
            "A rectangle is hit on its border, not inside.");
    Annotation filled = square;
    filled.fill = 0xFFFFFFFFu;
    require(hits(filled, {0.3, 0.3}, page, 1.0) && !hits(filled, {0.5, 0.3}, page, 1.0), "A filled one also inside.");
    filled.kind = Kind::ellipse;
    require(hits(filled, {0.3, 0.3}, page, 1.0) && !hits(filled, {0.205, 0.205}, page, 1.0), "Not in the corners of a filled ellipse.");
    {
        AnnotationEditor editor = editorWith({square, inkLine("pen", 0, {0.1, 0.5}, {0.9, 0.5})});
        Style style;
        style.fill = 0x00FF00FFu;
        style.dash = std::vector<float>{4, 2.5f};
        const std::string both[] = {"r", "pen"};
        require(editor.setStyle(both, style).ok && editor.find("r")->fill == 0x00FF00FFu && dashText(editor.find("r")->dash) == "4 2.5",
                "Fill and dashes go to what can have them.");
        require(editor.find("pen")->fill == 0 && editor.find("pen")->dash.empty(), "A pencil line has neither.");
        style.dash = std::vector<float>{0, 0};
        require(!editor.setStyle(both, style).ok, "Lengths of nothing are refused.");
    }
    require(dashFromText("8 3 2 3") == std::vector<float>{8, 3, 2, 3} && dashFromText("") == std::vector<float>{}
                && !dashFromText("4 ") && !dashFromText("4,2") && !dashFromText("-1 2") && !dashFromText("nan 2"),
            "Only lengths a line can have.");
    const Annotation note = box("n", Kind::note, {0.2, 0.2, 0.25, 0.25});
    require(hits(note, {0.22, 0.22}, page, 0.0), "A note is hit anywhere on its icon.");
    const Annotation ring = box("e", Kind::ellipse, {0.2, 0.2, 0.4, 0.4});
    require(hits(ring, {0.4, 0.3}, page, 1.0) && !hits(ring, {0.3, 0.3}, page, 1.0), "An ellipse is hit on its outline.");
    Annotation arrow;
    arrow.kind = Kind::arrow;
    arrow.from = {0.1, 0.1};
    arrow.to = {0.5, 0.5};
    arrow.toEnd = LineEnd::openArrow;
    require(hits(arrow, {0.3, 0.3}, page, 0.5), "A line is hit along its length.");

    // Partial eraser: a vertical pass through the middle cuts the stroke in two.
    const std::vector<Point> pass{{0.5, 0.4}, {0.5, 0.6}};
    const std::vector<Stroke> cut = eraseAlong(ink.strokes, ink.width, pass, 6.0, page).value();
    require(cut.size() == 2, "Erasing through the middle leaves two pieces.");
    for (const Stroke& piece : cut) {
        require(piece.points.size() >= 2 && piece.pressure.size() == piece.points.size(), "Pieces keep pressure per point.");
        for (const Point& p : piece.points) require(std::fabs(p.x - 0.5) * 600 > 7.0 - 1e-6, "Nothing within the eraser survives.");
    }
    require(cut[0].points.front() == ink.strokes[0].points.front() && cut[1].points.back() == ink.strokes[0].points.back(),
            "The untouched ends are exactly where they were.");
    const std::vector<Point> away{{0.5, 0.9}, {0.6, 0.9}};
    require(eraseAlong(ink.strokes, ink.width, away, 6.0, page) == ink.strokes, "An eraser that misses changes nothing.");
    const std::vector<Point> over{{0.0, 0.5}, {1.0, 0.5}};
    require(eraseAlong(ink.strokes, ink.width, over, 6.0, page)->empty(), "Erasing along the whole stroke removes it.");
    require(touchedBy(ink.strokes, ink.width, pass, 6.0, page)
                && !touchedBy(ink.strokes, ink.width, away, 6.0, page), "Whole-stroke erasing knows what it touched.");

    // Selection.
    const std::vector<Point> lasso{{0.4, 0.4}, {0.6, 0.4}, {0.6, 0.6}, {0.4, 0.6}};
    require(insideLasso(ink, lasso), "A lasso around part of a stroke selects it.");
    const std::vector<Point> elsewhere{{0.45, 0.45}, {0.6, 0.45}, {0.6, 0.6}, {0.45, 0.6}};
    require(!insideLasso(square, elsewhere), "A lasso that misses selects nothing.");
    require(intersects(square, Rect{0.35, 0.35, 0.5, 0.5}) && !intersects(square, Rect{0.5, 0.5, 0.6, 0.6}),
            "Rectangle selection uses bounds.");
    require(pointInPolygon({0.5, 0.5}, lasso) && !pointInPolygon({0.7, 0.5}, lasso), "Point in polygon.");

    // Move stays on the page; resize maps boxes.
    Annotation moved = square;
    const Point applied = translate(moved, 0.9, -0.05);
    require(near(applied.x, 0.6) && near(applied.y, -0.05), "A move stops at the page edge.");
    require(near(bounds(moved).right, 1.0) && near(bounds(moved).top, 0.15), "The moved rectangle touches the edge.");
    Annotation grown = square;
    scale(grown, Rect{0.2, 0.2, 0.4, 0.4}, Rect{0.2, 0.2, 0.6, 0.3});
    require(near(grown.rect.right, 0.6) && near(grown.rect.bottom, 0.3), "Resize maps the box.");
    Annotation inkMoved = ink;
    static_cast<void>(translate(inkMoved, 0.0, 0.1));
    require(inkMoved.rect == Rect{} && inkMoved.from == Point{}, "Moving ink leaves unused fields alone.");
}

void checkEditor() {
    int tick = 0;
    Annotation stamp = fromPdf(box("pdf-stamp", Kind::other, {0.5, 0.5, 0.7, 0.6}), "14 0 R");
    stamp.editable = false;
    AnnotationEditor editor = editorWith({fromPdf(box("pdf-note", Kind::note, {0.1, 0.1, 0.13, 0.13}), "12 0 R"), stamp});
    editor.setClock([&] { return "2026-12-10T00:00:" + std::to_string(10 + tick++) + "Z"; });
    const PageSize page{600, 800};

    // Add: validated, Atlas's own, stamped, one undo step.
    Annotation ink = inkLine("ink-1", 0, {0.1, 0.5}, {0.9, 0.5});
    ink.contents = "حاشية: انظر الصفحة ١٢ — see p. 12";
    ink.state = StorageState::embedded;  // a caller cannot claim Embedded
    ink.pdfRef = "99 0 R";
    EditResult r = editor.add(ink);
    require(r.ok && r.change.upserts.size() == 1, "An ink stroke is added.");
    const Annotation* added = editor.find("ink-1");
    require(added->state == StorageState::localOnly && added->pdfRef.empty(), "New annotations are local, never Embedded.");
    require(added->contents == ink.contents, "Arabic and mixed text is kept exactly.");
    require(!added->created.empty() && added->created == added->modified, "New annotations are stamped.");
    require(!editor.add(ink).ok && editor.add(ink).reason == "duplicateId", "IDs are unique.");
    Annotation bad = inkLine("bad", 0, {0.1, 0.1}, {0.2, 0.2});
    bad.strokes[0].points[3].x = std::numeric_limits<double>::quiet_NaN();
    require(editor.add(bad).reason == "invalidGeometry", "NaN geometry is refused.");
    bad = inkLine("bad", 0, {0.1, 0.1}, {0.2, 0.2});
    bad.contents = std::string{"\xC3\x28"};
    require(editor.add(bad).reason == "invalidText", "Invalid UTF-8 is refused, never repaired.");
    bad = inkLine("bad", 0, {0.1, 0.1}, {0.2, 0.2});
    bad.strokes[0].points[0] = {2.0, 0.5};
    require(editor.add(bad).reason == "invalidGeometry", "Points far off the page are refused.");
    Annotation emptyInk;
    emptyInk.id = "empty";
    require(editor.add(emptyInk).reason == "empty", "An ink annotation needs a stroke.");
    require(editor.undoKind() == EditKind::add, "The add is the last undo step.");

    // Editing a PDF annotation makes it a LocalOverride; undo brings back Embedded.
    const std::vector<std::string> note{"pdf-note"};
    r = editor.setStyle(note, Style{0x2F80EDFFu, std::nullopt, std::nullopt});
    require(r.ok && editor.find("pdf-note")->state == StorageState::localOverride, "Editing a PDF note overrides it locally.");
    require(editor.setStyle(note, Style{0x2F80EDFFu, std::nullopt, std::nullopt}).reason == "noChange", "Same style is no change.");
    r = editor.undo();
    require(r.ok && editor.find("pdf-note")->state == StorageState::embedded && editor.find("pdf-note")->color == 0xE5484DFFu,
            "Undo restores the PDF's own note exactly.");
    r = editor.redo();
    require(r.ok && editor.find("pdf-note")->color == 0x2F80EDFFu, "Redo applies it again.");
    require(editor.setContents("pdf-note", "ملاحظة").ok && editor.find("pdf-note")->contents == "ملاحظة", "Note text is edited.");
    require(editor.setDetails(note, "أحمد", "المقدمة").ok && editor.find("pdf-note")->author == "أحمد" && editor.find("pdf-note")->subject == "المقدمة"
                && editor.find("pdf-note")->contents == "ملاحظة", "Who and what about.");
    require(editor.setDetails(note, std::nullopt, "المقدمة").reason == "noChange", "The same again is no change.");
    require(editor.setDetails(note, std::nullopt, std::string(1025, 'x')).reason == "tooLong"
                && editor.setDetails(note, "\xff", std::nullopt).reason == "invalidText", "Not everything is a name.");
    require(editor.undo().ok && editor.find("pdf-note")->subject.empty() && editor.find("pdf-note")->author != "أحمد", "One step takes both back.");
    require(atlas::bookmarks::clipUtf8("aن", 2) == "a" && atlas::bookmarks::clipUtf8("aن", 3) == "aن", "Text is cut between letters.");

    // Read-only PDF types: hide or delete, never edit.
    const std::vector<std::string> stampIds{"pdf-stamp"};
    {
        // A status is said about a comment: the comment, its date and its lock stay as they are.
        const Annotation was = *editor.find("pdf-stamp");
        require(editor.setStatus(stampIds, "accepted", "سعيد").ok && editor.setChecked(stampIds, true, "Sara").ok, "A stamp can be reviewed.");
        const Annotation& now = *editor.find("pdf-stamp");
        require(now.review.status == "accepted" && now.review.statusBy == "سعيد" && !now.review.statusAt.empty() && now.review.checked
                    && now.review.checkedBy == "Sara" && now.modified == was.modified && now.state == StorageState::localOverride,
                "Who said it and when, and the comment's own date.");
        require(editor.setStatus(stampIds, "accepted", "Other").reason == "noChange", "The same status is no change.");
        require(editor.setStatus(stampIds, "perhaps", "").reason == "invalidStatus" && editor.setStatus(stampIds, "", "\xff").reason == "invalidText",
                "Only what other programs know.");
        require(editor.setStatus(stampIds, "", "Other").ok && editor.setChecked(stampIds, false, "Other").ok
                    && *editor.find("pdf-stamp") == was,
                "Taken back, it is as the PDF has it.");
        for (int step = 0; step < 4; ++step) require(editor.undo().ok, "Each is a step.");
        require(*editor.find("pdf-stamp") == was, "Undone.");
        require(editor.importAll({}, {{"pdf-stamp", Review{"rejected", "Omar", "2026-12-20T00:00:00Z", false, {}, {}}}, {"not here", Review{}}}).ok
                    && editor.find("pdf-stamp")->review.statusBy == "Omar" && editor.undo().ok && *editor.find("pdf-stamp") == was,
                "A file's status comes over in one step.");
    }
    require(editor.translate(stampIds, 0.1, 0.0).reason == "readOnly", "A stamp cannot be moved.");
    require(editor.setHidden(stampIds, true).ok && editor.find("pdf-stamp")->state == StorageState::embedded,
            "Hiding never changes what is stored.");
    require(editor.at(0, {0.6, 0.55}, page, 1.0) == nullptr, "Hidden annotations are not hit.");
    require(editor.setHidden(stampIds, false).ok, "Shown again.");

    // Delete: Atlas's own go for good; the PDF's are marked for removal.
    const std::vector<std::string> both{"ink-1", "pdf-stamp"};
    const std::size_t before = editor.size();
    r = editor.remove(both);
    require(r.ok && r.change.removals == std::vector<std::string>{"ink-1"} && r.change.upserts.size() == 1,
            "Deleting removes Atlas's stroke and marks the PDF stamp.");
    require(editor.size() == before - 1 && editor.find("pdf-stamp")->state == StorageState::locallyHidden,
            "The stamp waits to be removed from the PDF on save.");
    require(editor.onPage(0).size() == 1 && editor.all(true).size() == 2, "Deleted ones drop out of the page.");
    require(editor.translate(stampIds, 0.1, 0.0).reason == "deleted", "A deleted annotation cannot be edited.");
    r = editor.undo();
    require(r.ok && editor.find("ink-1") && editor.find("pdf-stamp")->state == StorageState::embedded,
            "Undo brings both back with the same IDs.");
    require(editor.all().size() == 3 && editor.all()[2]->id == "ink-1", "Undo puts them back in drawing order.");

    // Move a selection together, limited by the edge.
    const std::vector<std::string> inkIds{"ink-1"};
    r = editor.translate(inkIds, 0.5, 0.0);
    require(r.ok && near(bounds(*editor.find("ink-1")).right, 1.0), "A move stops at the page edge.");
    require(editor.translate(inkIds, 0.5, 0.0).reason == "noChange", "Nothing moves past the edge.");
    r = editor.undo();
    require(near(bounds(*editor.find("ink-1")).right, 0.9), "Undo moves it back.");

    // Partial erase cuts the stroke; undo restores it.
    const std::vector<Point> pass{{0.5, 0.4}, {0.5, 0.6}};
    r = editor.erase(0, pass, 6.0, page, true);
    require(r.ok && editor.find("ink-1")->strokes.size() == 2, "The eraser cut the stroke in two.");
    require(editor.undoKind() == EditKind::erase, "One undo step for the eraser pass.");
    r = editor.undo();
    require(editor.find("ink-1")->strokes.size() == 1 && editor.find("ink-1")->strokes[0].points.size() == 11,
            "Undo restores the whole stroke.");
    r = editor.erase(0, pass, 6.0, page, false);
    require(r.ok && !editor.find("ink-1"), "The stroke eraser removes the whole annotation.");
    require(editor.erase(0, pass, 6.0, page, false).reason == "noChange", "Erasing nothing is no change.");
    require(editor.undo().ok && editor.find("ink-1"), "And undo brings it back.");

    // Duplicate: new IDs, local, moved.
    const std::vector<std::string> copyIds{"ink-2"};
    require(editor.duplicate(inkIds, std::vector<std::string>{"pdf-note"}, 0, 0.05).reason == "duplicateId",
            "Copies need unused IDs.");
    r = editor.duplicate(inkIds, copyIds, 0.0, 0.05);
    require(r.ok && editor.find("ink-2")->state == StorageState::localOnly && near(bounds(*editor.find("ink-2")).top, 0.55),
            "A duplicate is a new local annotation, offset.");

    // Conflicts must be resolved first; hit test finds the top one.
    Annotation conflicted = fromPdf(box("pdf-rect", Kind::rectangle, {0.2, 0.2, 0.4, 0.4}), "20 0 R");
    conflicted.state = StorageState::conflict;
    require(editor.load(stored({conflicted, inkLine("top", 0, {0.2, 0.3}, {0.4, 0.3})})).ok, "Another document loads.");
    require(!editor.canUndo() && !editor.canRedo(), "Loading clears history.");
    const std::vector<std::string> conflictIds{"pdf-rect"};
    require(editor.setStyle(conflictIds, Style{std::nullopt, 0.5f, std::nullopt}).reason == "resolveFirst",
            "A conflict must be resolved before an edit.");
    require(editor.remove(conflictIds).reason == "resolveFirst", "Or a delete.");
    require(editor.at(0, {0.2, 0.3}, page, 1.0)->id == "top", "The topmost annotation is hit first.");
    require(editor.setStyle(std::vector<std::string>{"top"}, Style{std::nullopt, 1.5f, std::nullopt}).reason == "invalidStyle",
            "Opacity above 1 is refused.");

    // History is capped.
    require(editor.load({}).ok, "An empty document loads.");
    for (std::size_t i = 0; i < AnnotationEditor::maxHistory + 20; ++i) {
        require(editor.add(inkLine("h" + std::to_string(i), 1, {0.1, 0.1}, {0.2, 0.2})).ok, "History fill.");
    }
    std::size_t undone = 0;
    while (editor.undo().ok) ++undone;
    require(undone == AnnotationEditor::maxHistory && editor.size() == 20, "Undo history keeps the last 500 steps.");
}

// Review 1: undo of an eraser pass puts several annotations back in order.
void checkUndoKeepsDrawingOrder() {
    AnnotationEditor editor = editorWith({inkLine("A", 0, {0.1, 0.5}, {0.9, 0.5}), inkLine("B", 0, {0.1, 0.5}, {0.9, 0.5}),
                                          inkLine("C", 0, {0.1, 0.1}, {0.9, 0.1})});
    const std::vector<Point> spot{{0.5, 0.5}};
    require(editor.erase(0, spot, 5, {600, 800}, false).ok && drawingOrder(editor) == "C", "One pass removes two strokes.");
    require(editor.undo().ok && drawingOrder(editor) == "ABC", "Undo restores the drawing order.");
    require(editor.redo().ok && editor.undo().ok && drawingOrder(editor) == "ABC", "And again after redo.");

    // Orders come from the store and are kept per page.
    Annotation low = inkLine("low", 0, {0.1, 0.1}, {0.2, 0.1});
    Annotation high = inkLine("high", 0, {0.1, 0.1}, {0.2, 0.1});
    Annotation next = inkLine("next", 1, {0.1, 0.1}, {0.2, 0.1});
    low.order = 3;
    high.order = 7;
    next.order = 3;
    StoredAnnotations document;
    document.annotations = {next, high, low};
    require(editor.load(document).ok && drawingOrder(editor) == "lowhighnext", "Stored order decides, not the list's.");
    require(editor.add(inkLine("new", 0, {0.1, 0.1}, {0.2, 0.1})).ok && editor.find("new")->order > 7
                && editor.onPage(0).back()->id == "new" && editor.onPage(1).size() == 1 && editor.onPage(9).empty(),
            "New annotations go on top of their page.");
}

// Review 2, 7 and 8: contact is measured between lines, with the ink's width.
void checkEraserContact() {
    const PageSize page{600, 800};
    const Annotation line = inkLine("i", 0, {0.1, 0.5}, {0.9, 0.5}, 2);
    const std::vector<Point> across{{0.5, 0.4}, {0.5, 0.6}};
    require(touchedBy(line.strokes, line.width, across, 6, page), "An eraser that crosses between points touches.");
    const std::vector<Stroke> cut = eraseAlong(line.strokes, 2.0, across, 6, page).value();
    require(cut.size() == 2 && near(cut[0].points.back(), {0.5 - 7.0 / 600, 0.5}) && near(cut[1].points.front(), {0.5 + 7.0 / 600, 0.5})
                && cut[0].points.size() == 2 && near(cut[0].pressure.back(), 0.5),
            "The cut ends exactly at the eraser's edge, half a stroke width further out.");
    require(eraseAlong(cut, 2.0, across, 6, page) == cut, "The same pass again changes nothing.");

    // 3.9 pt away with a 4 pt radius, between any samples.
    const std::vector<Stroke> flat{{{{0, 0.5}, {1, 0.5}}, {}}};
    const std::vector<Point> spot{{0.51, 0.539}};
    require(eraseAlong(flat, 0.0, spot, 4, {100, 100})->size() == 2, "A shallow touch still cuts.");
    const std::vector<Point> justMissed{{0.51, 0.541}};
    require(eraseAlong(flat, 0.0, justMissed, 4, {100, 100}) == flat, "A near miss does not.");

    // A long, fast eraser move over a stroke that lies between its two positions.
    const Annotation small = inkLine("s", 0, {0.5, 0.49}, {0.5, 0.51});
    const std::vector<Point> fast{{0.0, 0.5}, {1.0, 0.5}};
    require(touchedBy(small.strokes, small.width, fast, 6, page) && eraseAlong(small.strokes, small.width, fast, 20, page)->empty(),
            "The eraser sweeps the line between its positions.");

    // 4 pt from the centre of a 10 pt line: inside the ink.
    const std::vector<Point> inside{{0.5, 0.5 + 4.0 / 800}};
    require(touchedBy(line.strokes, 10, inside, 1, page) && !touchedBy(line.strokes, 2, inside, 1, page),
            "Wide ink is touched where it is drawn.");
    require(eraseAlong(line.strokes, 10, inside, 1, page)->size() == 2, "And cut there.");

    // Points, not fractions: 0.02 is 12 pt across this page and 16 pt down it.
    const std::vector<Stroke> upright{{{{0.5, 0.1}, {0.5, 0.9}}, {}}};
    const std::vector<Point> beside{{0.52, 0.5}};
    const std::vector<Point> below{{0.5, 0.52}};
    require(touchedBy(upright, 0, beside, 14, page) && !touchedBy(line.strokes, 0, below, 14, page), "Distances are in points.");

    // A dot and a stroke with a repeated point.
    const std::vector<Stroke> dots{{{{0.5, 0.5}}, {}}, {{{0.1, 0.1}}, {}}};
    require(eraseAlong(dots, 2, across, 6, page)->size() == 1, "A dot is erased when touched, else kept.");
    const std::vector<Stroke> repeated{{{{0.1, 0.5}, {0.5, 0.5}, {0.5, 0.5}, {0.9, 0.5}}, {}}};
    require(eraseAlong(repeated, 2, across, 6, page)->size() == 2, "A repeated point does not survive the cut.");
}

// Review 3: erasing adds only the cut ends, and never passes the limit.
void checkEraseLimit() {
    Annotation zigzag = inkLine("z", 0, {0, 0.5}, {1, 0.5}, 101);
    for (int i = 0; i <= 100; ++i) zigzag.strokes[0].points[static_cast<std::size_t>(i)] = {i % 2 ? 1.0 : 0.0, 0.5};
    const std::vector<Point> middle{{0.5, 0.5}};
    std::size_t points = 0;
    for (const Stroke& s : eraseAlong(zigzag.strokes, 0, middle, 1, {600, 800}).value()) points += s.points.size();
    require(points == 301, "Each cut adds its two ends and nothing else.");

    Annotation full = inkLine("full", 0, {0, 0.5}, {1, 0.5}, static_cast<int>(maxPointsPerAnnotation));
    for (std::size_t i = 0; i < full.strokes[0].points.size(); ++i) full.strokes[0].points[i] = {i % 2 ? 1.0 : 0.0, 0.5};
    AnnotationEditor editor = editorWith({full, inkLine("other", 0, {0.4, 0.5}, {0.6, 0.5})});
    require(editor.erase(0, middle, 1, {600, 800}, true).reason == "tooLarge", "A cut past the limit is refused.");
    require(*editor.find("full") == *editor.all()[0] && editor.find("full")->strokes == full.strokes
                && editor.find("other")->strokes.size() == 1 && !editor.canUndo() && !editor.isErasing(),
            "And nothing on the page changed.");
}

// Review 4: a long zigzag needs neither a deep call stack nor quadratic time.
void checkSimplifyLongStroke() {
    Stroke stroke;
    for (int i = 0; i < 30'000; ++i) stroke.points.push_back(i > 0 && i % 1024 == 0 ? Point{0, 0} : i % 2 ? Point{0, 1} : Point{1, 0});
    stroke.points.push_back({0, 0});
    require(simplify(stroke, {600, 600}, 0.5).points.size() == stroke.points.size(), "Every corner of a long zigzag is kept.");
    const Stroke straight = inkLine("s", 0, {0.1, 0.1}, {0.9, 0.1}, 5000).strokes.front();
    require(simplify(straight, {600, 800}, 0.5).points.size() == 6, "A long straight stroke keeps its ends and block ends.");
}

// Review 5, 10 and 11, and the load contract.
void checkLoad() {
    AnnotationEditor editor = editorWith({inkLine("kept", 0, {0.1, 0.1}, {0.2, 0.1})});
    Annotation first = box("X", Kind::note, {0.1, 0.1, 0.2, 0.2});
    Annotation second = first;
    second.contents = "two";
    Annotation lost = box("lost", Kind::note, {0.1, 0.1, 0.2, 0.2});
    lost.state = StorageState::embedded;
    Annotation claimed = box("claimed", Kind::note, {0.1, 0.1, 0.2, 0.2});
    claimed.pdfRef = "9 0 R";
    Annotation broken = box("broken", Kind::note, {0.1, 0.1, 5.0, 0.2});
    LoadResult result = editor.load(stored({first, second, lost, claimed, broken}));
    require(!result.ok && result.rejected.size() == 4, "Every bad annotation is reported at once.");
    require(result.rejected[0].id == "X" && result.rejected[0].index == 1 && result.rejected[0].reason == "duplicateId",
            "Two annotations cannot share an ID.");
    require(result.rejected[1].reason == "missingSource", "Embedded needs a place in the PDF.");
    require(result.rejected[2].reason == "unexpectedSource", "Atlas's own cannot have one.");
    require(result.rejected[3].reason == "invalidGeometry", "Fields are checked.");
    require(editor.size() == 1 && editor.find("kept"), "A refused load keeps what was there.");

    StoredAnnotations sameOrder = stored({inkLine("a", 0, {0.1, 0.1}, {0.2, 0.1}), inkLine("b", 0, {0.1, 0.1}, {0.2, 0.1})});
    sameOrder.annotations[1].order = 0;
    require(editor.load(sameOrder).rejected.at(0).reason == "duplicateOrder", "One place in the drawing order each.");
    sameOrder.annotations[1].order = -1;
    require(editor.load(sameOrder).rejected.at(0).reason == "invalidOrder", "Orders start at 0.");

    // The PDF's versions are checked against the annotations they belong to.
    StoredAnnotations document = stored({fromPdf(box("n", Kind::note, {0.1, 0.1, 0.2, 0.2}), "3 0 R")});
    Annotation different = document.annotations[0];
    different.contents = "other text";
    Annotation stranger = fromPdf(box("stranger", Kind::note, {0.1, 0.1, 0.2, 0.2}), "4 0 R");
    document.pdfVersions = {different, stranger};
    result = editor.load(document);
    require(result.rejected.size() == 2 && result.rejected[0].inPdfVersions && result.rejected[0].reason == "falseEmbedded"
                && result.rejected[1].reason == "notFound",
            "Embedded must equal the PDF's version.");

    // An annotation written inside /Annots has an index and no reference.
    Annotation inlined = box("inlined", Kind::note, {0.1, 0.1, 0.2, 0.2});
    inlined.pdfIndex = 4;
    inlined.state = StorageState::embedded;
    editor = editorWith({inlined});
    const EditResult removed = editor.remove(Ids{"inlined"});
    require(removed.ok && removed.change.removals.empty() && editor.find("inlined")->state == StorageState::locallyHidden,
            "It is marked for the next save, never dropped.");

    // A type Atlas cannot edit is read-only whatever the flag says.
    editor = editorWith({fromPdf(box("stamp", Kind::other, {0.1, 0.1, 0.2, 0.2}), "5 0 R")});
    const Ids stamp{"stamp"};
    require(!editor.find("stamp")->editable, "The flag is corrected on load.");
    require(editor.setContents("stamp", "x").reason == "readOnly" && editor.translate(stamp, 0.1, 0).reason == "readOnly"
                && editor.scale(stamp, {0.1, 0.1, 0.2, 0.2}, {0.1, 0.1, 0.3, 0.3}).reason == "readOnly"
                && editor.setStyle(stamp, Style{0xFFu, std::nullopt, std::nullopt}).reason == "readOnly"
                && editor.duplicate(stamp, Ids{"copy"}, 0, 0).reason == "readOnly"
                && editor.add(box("made", Kind::other, {0.1, 0.1, 0.2, 0.2})).reason == "readOnly"
                && editor.paste({box("made", Kind::other, {0.1, 0.1, 0.2, 0.2})}, 0, 0).reason == "readOnly",
            "Every edit of it is refused.");
    require(editor.find("stamp")->state == StorageState::embedded && !editor.canUndo(), "And it stays as the PDF has it.");
}

// Review 6: sizes that make no sense never select or erase anything.
void checkUnusableSizes() {
    constexpr double inf = std::numeric_limits<double>::infinity();
    constexpr double nan = std::numeric_limits<double>::quiet_NaN();
    AnnotationEditor editor = editorWith({inkLine("a", 0, {0.1, 0.1}, {0.2, 0.1}), inkLine("b", 0, {0.8, 0.9}, {0.9, 0.9})});
    const std::vector<Point> spot{{0.5, 0.5}};
    for (const PageSize size : {PageSize{0, 0}, PageSize{600, 0}, PageSize{-600, 800}, PageSize{nan, 800}, PageSize{600, inf}}) {
        require(editor.erase(0, spot, 1, size, false).reason == "invalidGeometry", "A page without a size erases nothing.");
        require(editor.at(0, {0.1, 0.1}, size, 1) == nullptr, "And has nothing to hit.");
        const Stroke corner{{{0.1, 0.1}, {0.5, 0.1}, {0.5, 0.5}}, {}};
        require(simplify(corner, size, 0.5) == corner, "And simplifies nothing.");
        require(!touchedBy({corner}, 1, spot, 5000, size) && eraseAlong({corner}, 1, spot, 5000, size)->size() == 1,
                "Nor do the geometry functions.");
    }
    for (const double radius : {0.0, -1.0, inf, nan}) {
        require(editor.erase(0, spot, radius, {600, 800}, false).reason == "invalidGeometry", "Nor does such a radius.");
    }
    require(editor.erase(0, std::vector<Point>{{nan, 0.5}}, 1, {600, 800}, false).reason == "invalidGeometry", "Nor such a path.");
    require(editor.size() == 2 && !editor.isErasing(), "Both strokes are still there.");
}

// Review 9: back to the PDF's content is Embedded again, also after a restart.
void checkBackToEmbedded() {
    Annotation note = fromPdf(box("n", Kind::note, {0.1, 0.1, 0.2, 0.2}), "1 0 R");
    note.contents = "A";
    note.modified = "2020-01-01T00:00:00Z";
    AnnotationEditor editor = editorWith({note});
    editor.setClock([] { return std::string{"2026-12-22T00:00:00Z"}; });
    require(editor.setContents("n", "B").ok && editor.find("n")->state == StorageState::localOverride, "Changed.");
    require(editor.setHidden(Ids{"n"}, true).ok, "Hiding is a view setting.");
    require(editor.setContents("n", "A").ok && editor.find("n")->state == StorageState::embedded
                && editor.find("n")->modified == note.modified && editor.find("n")->hidden,
            "The PDF's own text again: Embedded, with the PDF's date.");
    require(editor.undo().ok && editor.find("n")->state == StorageState::localOverride, "Undo brings the override back.");

    StoredAnnotations document = stored({note});
    document.annotations[0].contents = "B";
    document.annotations[0].state = StorageState::localOverride;
    require(editor.load(document).ok && editor.setContents("n", "A").ok && editor.find("n")->state == StorageState::localOverride,
            "Without the PDF's version nothing is claimed.");
    document.pdfVersions = {note};
    require(editor.load(document).ok && editor.setContents("n", "A").ok && editor.find("n")->state == StorageState::embedded,
            "With it the match is found after a restart too.");
}

// Review 12, 13 and 14: selections are resized and copied whole or not at all.
void checkSelectionEdits() {
    AnnotationEditor editor = editorWith({box("r", Kind::rectangle, {0.2, 0.2, 0.4, 0.4}), inkLine("flat", 0, {0.1, 0.5}, {0.9, 0.5}),
                                          inkLine("dot", 0, {0.5, 0.5}, {0.5, 0.5}, 2)});
    const Ids r{"r"};
    require(editor.scale(r, {0.2, 0.2, 0.4, 0.4}, {1.1, 0.2, 1.3, 0.4}).reason == "invalidGeometry"
                && near(editor.find("r")->rect.width(), 0.2),
            "A box off the page is refused and nothing collapses.");
    require(editor.scale(r, {0.2, 0.2, 0.4, 0.4}, {0.8, 0.2, 1.3, 0.4}).ok && near(editor.find("r")->rect.left, 0.8)
                && near(editor.find("r")->rect.right, 1.0),
            "A box partly off the page ends at the edge.");
    const double nan = std::numeric_limits<double>::quiet_NaN();
    require(editor.scale(r, {0.2, 0.2, 0.4, 0.4}, {nan, 0.2, 0.5, 0.4}).reason == "invalidGeometry", "NaN is refused.");
    require(editor.scale(Ids{"flat"}, {0.1, 0.5, 0.9, 0.5}, {0.1, 0.5, 0.5, 0.5}).ok
                && near(bounds(*editor.find("flat")), Rect{0.1, 0.5, 0.5, 0.5}),
            "A flat line is resized along its length.");
    require(editor.scale(Ids{"dot"}, {0.5, 0.5, 0.5, 0.5}, {0.4, 0.4, 0.6, 0.6}).reason == "noChange", "A dot has no size.");

    require(editor.duplicate(r, Ids{"copy"}, nan, 0).reason == "invalidGeometry" && !editor.find("copy"), "NaN offsets are refused.");
    require(editor.duplicate(Ids{"r", "r"}, Ids{"c1", "c2"}, 0, 0).reason == "duplicateId", "One copy per annotation.");

    const Ids twice{"flat", "flat"};
    require(editor.translate(twice, 0.1, 0).ok && near(bounds(*editor.find("flat")).left, 0.2), "Listed twice, moved once.");
    require(editor.scale(twice, {0.2, 0.5, 0.6, 0.5}, {0.2, 0.5, 0.4, 0.5}).ok && near(bounds(*editor.find("flat")).right, 0.4),
            "And resized once.");
}

// Review 15: every kind of geometry counts towards the limit.
void checkGeometryLimits() {
    Annotation mark;
    mark.id = "h";
    mark.kind = Kind::highlight;
    mark.quads.assign(maxPointsPerAnnotation / 4, quadFromRect({0.1, 0.1, 0.2, 0.2}));
    require(validate(mark).empty(), "Up to the limit.");
    mark.quads.push_back(mark.quads.front());
    require(validate(mark) == "tooLarge", "Too many quads are refused.");
    Annotation ink = inkLine("i", 0, {0.1, 0.1}, {0.2, 0.1});
    ink.strokes.resize(2);
    require(validate(ink) == "empty", "An empty stroke is refused.");
}

void checkLassoAndQuads() {
    const std::vector<Point> middle{{0.4, 0.4}, {0.6, 0.4}, {0.6, 0.6}, {0.4, 0.6}};
    require(insideLasso(inkLine("a", 0, {0.1, 0.5}, {0.9, 0.5}, 2), middle), "A lasso around a stroke's middle selects it.");
    Annotation diagonal;
    diagonal.kind = Kind::line;
    diagonal.from = {0.1, 0.1};
    diagonal.to = {0.9, 0.9};
    const std::vector<Point> corner{{0.85, 0.05}, {0.95, 0.05}, {0.95, 0.15}, {0.85, 0.15}};
    require(!insideLasso(diagonal, corner) && insideLasso(diagonal, middle), "A line is selected where it is drawn.");

    // Text running at 45 degrees on a square page.
    const PageSize page{100, 100};
    Annotation mark;
    mark.id = "q";
    mark.kind = Kind::highlight;
    mark.width = 0;
    mark.quads = {{{0.2, 0.3}, {0.6, 0.7}, {0.5, 0.8}, {0.1, 0.4}}};
    require(near(bounds(mark), Rect{0.1, 0.3, 0.6, 0.8}), "Bounds cover all four corners.");
    require(hits(mark, {0.35, 0.55}, page, 0) && !hits(mark, {0.55, 0.35}, page, 1), "A rotated quad is hit only on the text.");
    const std::vector<Point> empty{{0.5, 0.3}, {0.65, 0.3}, {0.65, 0.4}, {0.5, 0.4}};
    require(!insideLasso(mark, empty), "And not selected through the empty corner of its bounds.");
    AnnotationEditor editor = editorWith({mark});
    require(editor.translate(Ids{"q"}, 0.1, 0).ok && near(editor.find("q")->quads[0].bottomLeft, {0.2, 0.4}), "It moves whole.");
}

// Insert Text and Replace Text: a small mark under a line, with or without struck words.
void checkCaret() {
    const PageSize page{600, 800};
    Annotation insert;
    insert.id = "i";
    insert.kind = Kind::caret;
    insert.rect = caretOnLine(300, 400, 412, page.width, page.height);
    require(near((insert.rect.left + insert.rect.right) / 2, 0.5) && insert.rect.top * page.height > 406 && insert.rect.top * page.height < 412,
            "It stands under the place, its tip among the letters.");
    const Rect corner = caretOnLine(600, 790, 800, page.width, page.height);
    require(corner.right <= 1 && corner.bottom <= 1 && !corner.empty(), "At the edge it stays on the page.");
    Annotation replace = insert;
    replace.id = "r";
    replace.quads = {quadFromRect({0.2, 0.5, 0.5, 0.515})};
    require(std::string_view{shownKindName(insert)} == "insertText" && std::string_view{shownKindName(replace)} == "replaceText", "Each by its name.");
    require(near(bounds(replace).left, 0.2) && near(bounds(replace).bottom, insert.rect.bottom), "The words and the mark are one.");
    require(hits(replace, {0.25, 0.507}, page, 1) && !hits(insert, {0.25, 0.507}, page, 1) && hits(insert, {0.5, (insert.rect.top + insert.rect.bottom) / 2}, page, 1),
            "A click on either finds it.");
    const std::vector<Point> aroundWords{{0.19, 0.49}, {0.45, 0.49}, {0.45, 0.52}, {0.19, 0.52}};
    require(insideLasso(replace, aroundWords) && !insideLasso(insert, aroundWords), "A lasso round the words takes the one that has them.");
    require(followsWords(Kind::caret) && !isTextMarkup(Kind::caret), "It keeps to its words, and does not become a highlight.");
    AnnotationEditor editor = editorWith({insert, replace});
    require(near(editor.find("r")->quads[0].topLeft, {0.2, 0.5}), "Both are valid.");
    Annotation nowhere = insert;
    nowhere.id = "n";
    nowhere.rect = {};
    require(!editor.add(nowhere).ok, "One without a place is refused.");
    require(editor.remove(Ids{"r"}).ok && !editor.find("r") && editor.undo().ok && editor.find("r")->quads.size() == 1, "Deleted and back as one.");
}

// Storing: sequence numbers, revisions, tombstones and what to write again.
void checkStoring() {
    StoredAnnotations document = stored({fromPdf(box("n", Kind::note, {0.1, 0.1, 0.2, 0.2}), "1 0 R")});
    document.revision = 7;
    document.sourceRevision = "sha-1";
    AnnotationEditor editor("doc-1");
    require(editor.load(document).ok && editor.revision() == 7 && !editor.hasUnstored(), "A loaded document is stored.");

    const EditResult added = editor.add(inkLine("i", 0, {0.1, 0.5}, {0.9, 0.5}));
    const EditResult removed = editor.remove(Ids{"i"});
    const EditResult undone = editor.undo();
    require(added.change.sequence < removed.change.sequence && removed.change.sequence < undone.change.sequence,
            "Changes are numbered without waiting for the store.");
    require(added.change.restores.empty() && undone.change.restores == Ids{"i"}, "Only undoing a removal is a restore.");
    require(editor.saveSnapshot().refusal == "notStored", "A save waits for the store.");

    require(editor.confirm(added.change.sequence, 8) && editor.confirm(removed.change.sequence, 9) && editor.revision() == 9,
            "Confirmed in order.");
    require(!editor.confirm(added.change.sequence, 10) && !editor.confirm(undone.change.sequence + 1, 10)
                && !editor.confirm(undone.change.sequence, 9) && editor.revision() == 9,
            "Old, unknown and backward answers are refused.");

    // The undo was not written. A later edit must still ask for the restore.
    require(editor.translate(Ids{"i"}, 0, 0.1).change.restores == Ids{"i"}, "The tombstone may still be there.");
    const AnnotationChange again = editor.unstored();
    require(again.upserts.size() == 1 && again.restores == Ids{"i"} && again.removals.empty()
                && near(bounds(again.upserts[0]).top, 0.6),
            "What failed is written again as one change.");
    require(editor.confirm(again.sequence, 10) && !editor.hasUnstored() && editor.unstored().empty(), "Then all is stored.");
    require(editor.translate(Ids{"i"}, 0, 0.1).change.restores.empty(), "And the tombstone is gone.");

    require(editor.undo().ok && editor.undo().ok && editor.undo().ok && !editor.find("i"), "Back to the start.");
    require(editor.add(inkLine("i", 0, {0.1, 0.5}, {0.9, 0.5})).reason == "duplicateId", "A removed ID is not used for something new.");

    const std::uint64_t late = editor.unstored().sequence;
    require(editor.load(document).ok && editor.add(inkLine("j", 0, {0.1, 0.5}, {0.9, 0.5})).ok && !editor.confirm(late, 20)
                && editor.hasUnstored(),
            "An answer from before a load confirms nothing.");
}

void checkRestoreDeleted() {
    Annotation note = fromPdf(box("n", Kind::note, {0.1, 0.1, 0.2, 0.2}), "1 0 R");
    AnnotationEditor editor = editorWith({note});
    require(editor.restore(Ids{"n"}).reason == "notDeleted", "Only deleted ones come back.");
    require(editor.remove(Ids{"n"}).ok && editor.restore(Ids{"n", "n"}).ok && editor.find("n")->state == StorageState::embedded,
            "An unchanged one is Embedded again.");
    require(editor.undo().ok && editor.find("n")->state == StorageState::locallyHidden, "Restoring is one undo step.");

    // Deleted in an earlier session.
    StoredAnnotations document = stored({note});
    document.annotations[0].state = StorageState::locallyHidden;
    require(editor.load(document).ok && editor.restore(Ids{"n"}).ok && editor.find("n")->state == StorageState::localOverride,
            "Without the PDF's version it is not called Embedded.");
    document.pdfVersions = {note};
    require(editor.load(document).ok && editor.restore(Ids{"n"}).ok && editor.find("n")->state == StorageState::embedded,
            "With it, it is.");
}

void checkRevert() {
    Annotation note = fromPdf(inkLine("n", 0, {0.1, 0.1}, {0.2, 0.2}), "1 0 R");
    Annotation other = fromPdf(inkLine("m", 1, {0.1, 0.1}, {0.2, 0.2}), "2 0 R");
    AnnotationEditor editor = editorWith({note, other});
    const Annotation first = *editor.find("n");
    const Annotation second = *editor.find("m");
    require(editor.revert().reason == "noChange", "Nothing to go back from.");
    require(editor.translate(Ids{"n"}, 0.1, 0.1).ok && editor.remove(Ids{"m"}).ok && editor.add(inkLine("own", 0, {0.3, 0.3}, {0.4, 0.4})).ok, "One of each.");
    const EditResult back = editor.revert();
    require(back.ok && back.change.upserts.size() == 2 && back.change.removals == Ids{"own"}, "Everything that differs from the PDF is stored as one change.");
    require(*editor.find("n") == first && *editor.find("m") == second && editor.find("own") == nullptr, "All as the PDF has it.");
    require(editor.undo().ok && editor.find("own") && editor.find("n")->state == StorageState::localOverride
                && editor.find("m")->state == StorageState::locallyHidden, "One step brings the work back.");
    require(editor.redo().ok && *editor.find("n") == first && editor.find("own") == nullptr, "And away again.");
}

void checkEraserGesture() {
    const PageSize page{600, 800};
    Annotation pdfInk = fromPdf(inkLine("pdf", 0, {0.1, 0.6}, {0.9, 0.6}), "1 0 R");
    const std::vector<Annotation> loaded{inkLine("own", 0, {0.1, 0.5}, {0.9, 0.5}), pdfInk, inkLine("small", 0, {0.3, 0.2}, {0.301, 0.2}),
                                         inkLine("elsewhere", 1, {0.1, 0.5}, {0.9, 0.5})};
    AnnotationEditor editor = editorWith(loaded);
    const std::vector<Annotation> before = [&] {
        std::vector<Annotation> out;
        for (const Annotation* a : editor.all(true)) out.push_back(*a);
        return out;
    }();
    const auto unchanged = [&] {
        const std::vector<const Annotation*> now = editor.all(true);
        return std::equal(now.begin(), now.end(), before.begin(), before.end(), [](const Annotation* a, const Annotation& b) { return *a == b; });
    };
    require(editor.extendErase(std::vector<Point>{{0.5, 0.5}}).reason == "notErasing", "Nothing to extend yet.");
    require(editor.beginErase(0, 6, page, true).ok && editor.isErasing(), "Pen down.");
    require(editor.extendErase(std::vector<Point>{{0.3, 0.1}}).reason == "noChange", "Nothing there.");
    // One fast step passes over "small", "own" and "pdf" at once.
    EditResult step = editor.extendErase(std::vector<Point>{{0.3, 0.9}});
    require(step.ok && step.ids == Ids{"own", "pdf", "small"} && step.change.empty() && step.change.sequence == 0,
            "The step from the last position is swept; there is something to redraw and nothing to store.");
    require(editor.find("own")->strokes.size() == 2 && !editor.find("small"), "The page shows the cut at once.");
    require(editor.undo().reason == "busy" && !editor.canUndo() && editor.remove(Ids{"own"}).reason == "busy"
                && editor.add(inkLine("x", 0, {0.1, 0.1}, {0.2, 0.1})).reason == "busy" && editor.saveSnapshot().refusal == "busy"
                && editor.beginErase(0, 6, page, true).reason == "busy" && !editor.hasUnstored(),
            "Nothing else happens during the gesture.");
    editor.cancelErase();
    require(unchanged() && !editor.canUndo() && !editor.isErasing(), "Cancelling leaves no trace.");

    require(editor.beginErase(0, 6, page, true).ok && editor.extendErase(std::vector<Point>{{0.3, 0.1}, {0.3, 0.9}}).ok
                && editor.extendErase(std::vector<Point>{{0.7, 0.9}, {0.7, 0.1}}).ok,
            "A drag down and up again.");
    const EditResult done = editor.commitErase();
    require(done.ok && done.change.upserts.size() == 2 && done.change.removals == Ids{"small"} && done.change.sequence > 0,
            "Pen up gives one change.");
    require(editor.find("own")->strokes.size() == 3 && editor.find("pdf")->state == StorageState::localOverride
                && editor.find("elsewhere")->strokes.size() == 1,
            "Both passes cut, on this page only.");
    require(editor.undo().ok && unchanged() && !editor.canUndo(), "One undo step for the whole drag.");
    require(editor.beginErase(0, 6, page, true).ok && editor.commitErase().reason == "noChange" && editor.canRedo(),
            "A drag over nothing leaves history alone.");

    // A write that fails during a gesture is written again without the preview.
    require(editor.beginErase(0, 6, page, false).ok && editor.extendErase(std::vector<Point>{{0.3, 0.5}}).ok && !editor.find("own"),
            "The stroke eraser previews too.");
    const AnnotationChange again = editor.unstored();
    require(again.removals.empty() && std::any_of(again.upserts.begin(), again.upserts.end(), [&](const Annotation& a) { return a == before[0]; }),
            "The preview is not stored.");
    editor.cancelErase();
}

void checkPaste() {
    AnnotationEditor editor = editorWith({inkLine("under", 2, {0.1, 0.1}, {0.2, 0.1})});
    std::vector<Annotation> clipboard{fromPdf(box("p1", Kind::rectangle, {0.1, 0.1, 0.3, 0.3}), "8 0 R"),
                                      box("p2", Kind::ellipse, {0.7, 0.1, 0.9, 0.3})};
    for (Annotation& a : clipboard) a.page = 2;
    clipboard[0].order = 50;
    std::vector<Annotation> bad = clipboard;
    bad[1].id = "under";
    require(editor.paste(bad, 0, 0).reason == "duplicateId" && editor.size() == 1, "All or none.");
    bad[1].id = "p2";
    bad[1].rect = {};
    require(editor.paste(bad, 0, 0).reason == "empty" && editor.size() == 1, "Also for a bad one.");
    require(editor.paste({}, 0, 0).reason == "nothingSelected", "Nothing to paste.");
    const EditResult pasted = editor.paste(clipboard, 0.5, 0);
    require(pasted.ok && drawingOrder(editor) == "underp1p2" && pasted.change.upserts.size() == 2, "On top, in the given order.");
    require(near(editor.find("p1")->rect.left, 0.2) && near(editor.find("p2")->rect.right, 1.0),
            "Moved together, so the space between them stays.");
    require(editor.find("p1")->state == StorageState::localOnly && !isFromPdf(*editor.find("p1")), "They are Atlas's own.");
    require(editor.undoKind() == EditKind::paste && editor.undo().ok && editor.size() == 1, "One undo step.");
}

void checkSaveSnapshot() {
    Annotation changed = fromPdf(box("changed", Kind::note, {0.1, 0.1, 0.2, 0.2}), "2 0 R");
    changed.state = StorageState::localOverride;
    Annotation deleted = fromPdf(box("deleted", Kind::note, {0.1, 0.1, 0.2, 0.2}), "3 0 R");
    deleted.state = StorageState::locallyHidden;
    Annotation pending = inkLine("pending", 0, {0.1, 0.1}, {0.2, 0.1});
    pending.state = StorageState::pendingEmbed;
    StoredAnnotations document = stored({fromPdf(box("same", Kind::note, {0.1, 0.1, 0.2, 0.2}), "1 0 R"), changed, deleted,
                                         inkLine("own", 0, {0.1, 0.1}, {0.2, 0.1}), pending});
    document.revision = 4;
    document.sourceRevision = "sha-1";
    AnnotationEditor editor("doc-1");
    require(editor.load(document).ok, "Loads.");
    const SaveSnapshot snapshot = editor.saveSnapshot();
    require(snapshot.refusal.empty() && snapshot.documentId == "doc-1" && snapshot.revision == 4 && snapshot.sourceRevision == "sha-1",
            "Bound to what it was made from.");
    require(snapshot.creations.size() == 2 && snapshot.creations[0].id == "own" && snapshot.creations[1].id == "pending"
                && snapshot.overrides.size() == 1 && snapshot.overrides[0].id == "changed" && snapshot.deletions.size() == 1
                && snapshot.deletions[0].id == "deleted",
            "New, changed and deleted are told apart; unchanged ones are left out.");
    const EditResult edit = editor.translate(Ids{"own"}, 0.1, 0);
    require(near(bounds(snapshot.creations[0]).left, 0.1) && editor.saveSnapshot().refusal == "notStored", "A copy, not a view.");
    require(editor.confirm(edit.change.sequence, 5) && editor.saveSnapshot().revision == 5, "The next one has the new revision.");
    document.annotations[1].state = StorageState::conflict;
    require(editor.load(document).ok && editor.saveSnapshot().refusal == "resolveFirst", "Conflicts are settled before a save.");
}

void checkReplies() {
    AnnotationEditor editor("doc-1");
    require(editor.add(box("a", Kind::rectangle, {0.1, 0.1, 0.4, 0.4})).ok, "A comment.");
    Annotation reply = box("r1", Kind::note, {0.1, 0.1, 0.13, 0.13});
    reply.replyTo = "a";
    require(editor.add(reply).ok, "A reply.");
    reply.id = "r2";
    reply.replyTo = "r1";
    require(editor.add(reply).ok && editor.repliesTo("a").size() == 2, "A reply to a reply belongs to the same comment.");
    const Annotation* hit = editor.at(0, {0.11, 0.11}, {600, 800}, 2);
    require(hit == nullptr || hit->id == "a", "Replies are not on the page.");
    require(planPagePaint(editor, 0, {600, 800}).draw.size() == 1, "Replies are not drawn.");
    require(editor.remove(Ids{"a"}).ok && editor.all().empty(), "They go with their comment.");
    require(editor.undo().ok && editor.all().size() == 3 && editor.repliesTo("a").size() == 2, "One undo brings all back.");
    reply.id = "r3";
    reply.kind = Kind::ink;
    require(!editor.add(reply).ok, "Only a note can be a reply.");

    // What was said about a drawing goes when all of the drawing is rubbed out, and comes back with it.
    const auto answer = [](std::string id, std::string to) {
        Annotation a = box(std::move(id), Kind::note, {0.1, 0.1, 0.12, 0.12});
        a.replyTo = std::move(to);
        return a;
    };
    AnnotationEditor drawn = editorWith({inkLine("ink", 0, {0.2, 0.2}, {0.3, 0.2}), answer("said", "ink")});
    const std::vector<Point> along{{0.2, 0.2}, {0.3, 0.2}};
    require(drawn.erase(0, along, 20, {600, 800}, true).ok && drawn.all(true).empty(), "Nothing answers a drawing that is not there.");
    require(drawn.undo().ok && drawn.all().size() == 2 && drawn.repliesTo("ink").size() == 1, "One undo brings both back.");
    require(drawn.setLocked(Ids{"said"}, true).ok && !drawn.erase(0, along, 20, {600, 800}, false).ok && drawn.all().size() == 2,
            "A locked answer keeps its drawing, as when it is deleted.");

    // A deleted comment of the PDF is still known until the save, but nobody can answer it.
    AnnotationEditor pdf = editorWith({fromPdf(box("p", Kind::rectangle, {0.1, 0.1, 0.4, 0.4}), "1 0 R"), fromPdf(answer("q", "p"), "2 0 R")});
    require(pdf.remove(Ids{"p"}).ok && pdf.add(answer("late", "p")).reason == "deleted" && pdf.add(answer("lost", "nobody")).reason == "notFound", "Refused.");
    require(pdf.importAll({answer("in", "p")}).ok && pdf.find("in")->replyTo.empty(), "Out of a file it comes in as a note of its own.");
    require(pdf.restore(Ids{"q"}).ok && pdf.find("p")->state == StorageState::embedded, "An answer comes back with what it answers.");
}

void checkJoinedSteps() {
    AnnotationEditor editor = editorWith({box("a", Kind::rectangle, {0.1, 0.1, 0.2, 0.2}), box("b", Kind::rectangle, {0.3, 0.1, 0.4, 0.2})});
    require(editor.translate(Ids{"b"}, 0, 0.1).ok, "A step before.");
    const auto mark = editor.undoStamp();
    editor.joinSteps(mark);
    require(editor.undoStamp() == mark, "Nothing done since: nothing to join.");
    Style style;
    style.color = 0x0B4FAEFFu;
    require(editor.setStyle(Ids{"a"}, style).ok && editor.translate(Ids{"a", "b"}, 0.05, 0).ok && editor.setLocked(Ids{"a"}, true).ok, "Three steps.");
    const auto last = editor.undoStamp();
    editor.joinSteps(mark);
    require(editor.undoStamp() == last && editor.undo().ok && editor.undoStamp() == mark, "They are one.");
    require(near(editor.find("a")->rect.left, 0.1) && !editor.find("a")->locked && editor.find("a")->color != 0x0B4FAEFFu
                && near(editor.find("b")->rect.left, 0.3) && near(editor.find("b")->rect.top, 0.2), "All three are taken back, the one before stays.");
    require(editor.redo().ok && editor.find("a")->locked && near(editor.find("a")->rect.left, 0.15) && near(editor.find("b")->rect.left, 0.35), "One redo brings them again.");
    require(editor.undo().ok && editor.undo().ok && near(editor.find("b")->rect.top, 0.1) && !editor.canUndo(), "Two steps in all.");
}

void checkTakeBackAndCopies() {
    Annotation mark = fromPdf(box("pdf", Kind::rectangle, {0.1, 0.1, 0.2, 0.2}), "1 0 R");
    mark.pdfName = "name-in-pdf";
    mark.hiddenInPdf = true;
    AnnotationEditor editor("doc-1");
    require(editor.load(stored({mark})).ok, "Loads.");
    require(editor.translate(Ids{"pdf"}, 0.1, 0).ok && editor.takeBack().ok, "A drag that is given up.");
    require(near(editor.find("pdf")->rect.left, 0.1) && !editor.canUndo() && !editor.canRedo(), "It leaves no step behind.");
    require(editor.translate(Ids{"pdf"}, 0.1, 0).ok && editor.undo().ok && editor.canRedo(), "A move that was undone.");
    require(editor.translate(Ids{"pdf"}, 0, 0.1).ok && editor.takeBack().ok && editor.canRedo() && editor.redo().ok
                && near(editor.find("pdf")->rect.left, 0.2) && near(editor.find("pdf")->rect.top, 0.1) && editor.undo().ok,
            "A drag that is given up takes no redo away.");
    require(editor.translate(Ids{"pdf"}, 0, 0.1).ok && !editor.canRedo() && editor.undo().ok && editor.redo().ok && editor.undo().ok, "A real one does.");
    require(editor.load(stored({mark})).ok, "Loads again.");
    require(editor.duplicate(Ids{"pdf"}, Ids{"copy"}, 0.05, 0.05).ok, "A copy.");
    const Annotation* copy = editor.find("copy");
    require(editor.setStatus(Ids{"pdf"}, "accepted", "Omar").ok && editor.duplicate(Ids{"pdf"}, Ids{"second"}, 0.05, 0.05).ok
                && editor.find("second")->review == Review{} && editor.undo().ok && editor.undo().ok,
            "What was said of a comment is not said of its copy.");
    copy = editor.find("copy");
    require(copy->pdfName.empty() && !copy->hiddenInPdf && !isFromPdf(*copy), "The name and hidden mark stay with the original.");
}

void checkShapesAndLooks() {
    AnnotationEditor editor("doc-1");
    Annotation five = box("five", Kind::polygon, {});
    five.rect = {};
    five.strokes = {Stroke{{{0.2, 0.2}, {0.4, 0.2}, {0.4, 0.4}, {0.2, 0.4}}, {}}};
    require(editor.add(five).ok && gripsOf(*editor.find("five")).size() == 4, "A polygon has a grip at every corner.");
    require(editor.movePoint("five", 2, {0.5, 0.5}).ok && near(editor.find("five")->strokes[0].points[2].x, 0.5)
                && near(editor.find("five")->strokes[0].points[0].x, 0.2),
            "One corner moves, the others stay.");
    require(!editor.movePoint("five", 4, {0.1, 0.1}).ok, "There is no fifth corner.");
    require(editor.undo().ok && near(editor.find("five")->strokes[0].points[2].x, 0.4), "One step.");
    Annotation two = five;
    two.id = "two";
    two.strokes[0].points.resize(2);
    require(!editor.add(two).ok, "Two corners are no polygon.");

    // A line gets its name from its ends.
    Annotation line;
    line.id = "line";
    line.kind = Kind::line;
    line.from = {0.1, 0.6};
    line.to = {0.3, 0.6};
    require(editor.add(line).ok, "A line.");
    Style ends;
    ends.toEnd = LineEnd::closedArrow;
    require(editor.setStyle(Ids{"line"}, ends).ok && editor.find("line")->kind == Kind::arrow, "With an end it is an arrow.");
    ends.toEnd = LineEnd::none;
    require(editor.setStyle(Ids{"line"}, ends).ok && editor.find("line")->kind == Kind::line, "Without one, a line again.");

    // A callout moved alone keeps pointing at the same thing.
    Annotation callout = box("callout", Kind::freeText, {0.5, 0.6, 0.7, 0.7});
    callout.contents = "here";
    callout.strokes = {Stroke{{{0.3, 0.9}, pointerStart(callout.rect, {0.3, 0.9})}, {}}};
    require(editor.add(callout).ok && isCallout(*editor.find("callout")) && shownKindName(*editor.find("callout")) == std::string{"callout"}, "A callout.");
    require(editor.translate(Ids{"callout"}, 0.1, -0.2).ok, "Moved.");
    const Annotation& moved = *editor.find("callout");
    require(near(moved.rect.left, 0.6) && near(moved.strokes[0].points[0].x, 0.3) && near(moved.strokes[0].points[0].y, 0.9), "The tip stays.");
    require(moved.strokes[0].points.back() == pointerStart(moved.rect, {0.3, 0.9}), "The line leaves the box at its nearest side.");

    // Turned round their middle, on a page twice as high as it is wide.
    {
        constexpr PageSize tall{300, 600};
        AnnotationEditor turning("doc-1");
        require(turning.add(box("r", Kind::rectangle, {0.2, 0.4, 0.6, 0.5})).ok, "A box of 120 by 60 points.");
        require(turning.rotate(Ids{"r"}, 90, tall).ok, "On its side.");
        const Annotation side = *turning.find("r");
        require(side.turn == 0.0f && near(side.rect.width(), 0.2) && near(side.rect.height(), 0.2) && near(middleOf(side.rect).x, 0.4),
                "A box on its side is another box.");
        require(turning.undo().ok && turning.rotate(Ids{"r"}, -30, tall).ok, "Thirty degrees the other way.");
        const Annotation tilted = *turning.find("r");
        require(near(tilted.turn, 330.0) && near(tilted.rect.left, 0.2) && near(tilted.rect.top, 0.4) && near(tilted.rect.right, 0.6) && near(tilted.rect.bottom, 0.5), "The upright box stays the same.");
        const Rect all = bounds(tilted); // 120 cos 30 + 60 sin 30 points wide
        require(near(all.width() * 300, 120 * 0.8660254 + 30, 0.001) && near(all.height() * 600, 60 * 0.8660254 + 60, 0.001), "And covers more of the page.");
        const Point corner = turned({0.6, 0.4}, middleOf(tilted.rect), 330, 0.5);
        require(corner.y < 0.4 && hits(tilted, corner, tall, 0.5) && !hits(tilted, {0.6, 0.4}, tall, 0.5), "It is touched where it is seen.");
        // Dragging one corner leaves the opposite one where it was.
        const Point still = turned({0.2, 0.5}, middleOf(tilted.rect), 330, 0.5);
        require(turning.scale(Ids{"r"}, tilted.rect, {0.2, 0.35, 0.7, 0.5}).ok, "Larger.");
        const Annotation& larger = *turning.find("r");
        const Point now = turned({larger.rect.left, larger.rect.bottom}, middleOf(larger.rect), larger.turn, larger.aspect);
        require(near(now.x, still.x) && near(now.y, still.y) && near(larger.rect.width(), 0.5), "The corner that was not dragged stays.");
        require(turning.rotate(Ids{"r"}, 30, tall).ok && turning.find("r")->turn == 0.0f, "And straight again.");
        Annotation text = box("t", Kind::freeText, {0.05, 0.02, 0.45, 0.06});
        text.contents = "words";
        require(turning.add(text).ok && turning.rotate(Ids{"t"}, 90, tall).ok && turning.find("t")->turn == 90.0f, "Words stay turned.");
        require(bounds(*turning.find("t")).top >= -1e-9, "Nothing is turned off the page.");
        Annotation twoPoints = line;
        twoPoints.id = "l";
        twoPoints.from = {0.2, 0.8};
        twoPoints.to = {0.6, 0.8};
        require(turning.add(twoPoints).ok && turning.rotate(Ids{"l"}, 90, tall).ok, "A line.");
        require(near(turning.find("l")->from.x, 0.4) && near(turning.find("l")->from.y, 0.7) && near(turning.find("l")->to.y, 0.9), "Its ends go round.");
        require(turning.rotate(Ids{"r", "l"}, 180, tall).ok && turning.undo().ok, "Several at once are one step.");
        Annotation mark = box("m", Kind::highlight, {});
        mark.rect = {};
        mark.quads = {quadFromRect({0.1, 0.1, 0.2, 0.2})};
        require(turning.add(mark).ok && turning.rotate(Ids{"m"}, 90, tall).reason == "cannotTurn", "A mark lies on its words.");
        Annotation odd = tilted;
        odd.id = "odd";
        odd.kind = Kind::note;
        require(!turning.add(odd).ok, "A note has no turn.");
    }

    // Order on the page.
    AnnotationEditor page("doc-1");
    require(page.add(box("a", Kind::rectangle, {0.1, 0.1, 0.2, 0.2})).ok && page.add(box("b", Kind::rectangle, {0.35, 0.3, 0.45, 0.35})).ok
                && page.add(box("c", Kind::rectangle, {0.8, 0.5, 0.9, 0.7})).ok,
            "Three boxes.");
    const Ids three{"a", "b", "c"};
    const auto at = [&page](const char* id) { return page.find(id)->rect; };
    require(page.align(three, Align::left).ok && near(at("a").left, 0.8) && near(at("b").left, 0.8) && near(at("c").left, 0.8) && near(at("a").width(), 0.1),
            "All along the left edge of the last one chosen.");
    require(page.undo().ok && near(at("c").left, 0.8), "One step for all.");
    require(page.distribute(three, false).ok && near(at("b").left - at("a").right, at("c").left - at("b").right) && near(at("a").left, 0.1)
                && near(at("c").right, 0.9),
            "Even gaps, and the outer two stay.");
    require(!page.distribute(Ids{"a", "b"}, true).ok, "Two have only one gap.");
    require(page.matchSize(three, SameSize::height).ok && near(at("a").height(), 0.2) && near(at("a").width(), 0.1), "As high as the last one chosen.");
    require(page.align(Ids{"a"}, Align::center, true).ok && near(at("a").left, 0.45), "In the middle of the page.");
    require(page.align(Ids{"a"}, Align::both, true).ok && near(at("a").top, 0.4), "Down the page too.");

    // A group is lined up, copied and mended as one.
    AnnotationEditor grouped("doc-1");
    for (const auto& [id, left] : {std::pair{"a", 0.1}, std::pair{"b", 0.3}, std::pair{"c", 0.6}}) {
        require(grouped.add(box(id, Kind::rectangle, {left, 0.1 + left / 2, left + 0.1, 0.2 + left / 2})).ok, "A box.");
    }
    require(grouped.group(Ids{"b", "a"}).ok && grouped.groupOf("a") == Ids{"a", "b"} && grouped.groupOf("c") == Ids{"c"}, "Two are a group.");
    require(grouped.undoKind() == EditKind::group, "Undo names it.");
    require(grouped.align(Ids{"a", "b", "c"}, Align::right).ok && near(grouped.find("b")->rect.right, 0.7) && near(grouped.find("a")->rect.right, 0.5),
            "Its two keep their distance.");
    require(grouped.align(Ids{"a", "b"}, Align::left).reason == "nothingSelected", "Alone it has nothing to be lined up with.");
    require(grouped.duplicate(Ids{"a", "b"}, Ids{"a2", "b2"}, 0, 0.1).ok && grouped.groupOf("a2") == Ids{"a2", "b2"}, "The copies are a group of their own.");
    require(grouped.remove(Ids{"a"}).ok && grouped.find("b")->group.empty(), "One alone is no group.");
    require(grouped.undo().ok && grouped.groupOf("b").size() == 2 && grouped.ungroup(Ids{"a", "b"}).ok && grouped.groupOf("b").size() == 1
                && grouped.undoKind() == EditKind::ungroup, "And apart again.");

    // Pencil drawings become one.
    AnnotationEditor pencil("doc-1");
    const auto drawn = [&pencil](const char* id, double top, const char* words) {
        Annotation a;
        a.id = id;
        a.kind = Kind::ink;
        a.width = 2;
        a.contents = words;
        a.strokes = {Stroke{{{0.1, top}, {0.3, top}}, {}}};
        require(pencil.add(a).ok, "A drawing.");
    };
    const auto answered = [&pencil](const char* id, const char* to) {
        Annotation reply = box(id, Kind::note, {0.1, 0.1, 0.12, 0.12});
        reply.replyTo = to;
        require(pencil.add(reply).ok, "A reply.");
    };
    drawn("one", 0.1, "first");
    drawn("two", 0.2, "");
    drawn("three", 0.3, "third");
    answered("said", "two");
    require(pencil.combine(Ids{"three", "one", "two"}).ok && pencil.size() == 2 && pencil.undoKind() == EditKind::combine,
            "Three drawings are one, and its reply.");
    require(pencil.find("two")->strokes.size() == 3 && near(pencil.find("two")->strokes[0].points[0].y, 0.1) && pencil.find("two")->contents == "first\nthird",
            "All their lines and words, in the one that was answered.");
    require(pencil.undo().ok && pencil.size() == 4 && pencil.find("two")->strokes.size() == 1, "One step.");
    answered("said too", "one");
    require(pencil.combine(Ids{"one", "two"}).reason == "severalReplies" && pencil.combine(Ids{"one"}).reason == "nothingSelected", "No reply is lost.");

    // Locked: nothing but unlocking.
    require(page.setLocked(Ids{"b"}, true).ok, "Locked.");
    const Annotation before = *page.find("b");
    require(page.translate(Ids{"b"}, 0.1, 0).reason == "locked" && page.remove(Ids{"b"}).reason == "locked"
                && page.align(three, Align::top).reason == "locked" && page.setContents("b", "words").reason == "locked"
                && *page.find("b") == before,
            "A locked one refuses changes and stays as it was.");
    require(page.setLocked(Ids{"b"}, false).ok && page.remove(Ids{"b"}).ok, "Unlocked, it can go.");

    // The same words marked another way, and other words for the same mark.
    AnnotationEditor marks("doc-1");
    Annotation mark = box("m", Kind::highlight, {});
    mark.rect = {};
    mark.quads = {quadFromRect({0.1, 0.1, 0.5, 0.12})};
    mark.contents = "why this matters";
    require(marks.add(mark).ok && marks.setMarkup(Ids{"m"}, Kind::squiggly).ok && marks.find("m")->kind == Kind::squiggly
                && marks.find("m")->quads == mark.quads,
            "Highlight to squiggly, over the same words.");
    require(marks.setQuads("m", {quadFromRect({0.1, 0.1, 0.8, 0.12}), quadFromRect({0.1, 0.13, 0.3, 0.15})}).ok
                && marks.find("m")->quads.size() == 2 && marks.find("m")->contents == "why this matters",
            "More words under it, and its note is kept.");
    require(!marks.setQuads("m", {}).ok && !marks.setMarkup(Ids{"m"}, Kind::note).ok, "Never without words, never something else.");

    const TextLook look{"Urdu Typesetting", true, false, true, false, TextAlign::center};
    require(textLookFromText(textLookText(look)) == look && textLookText({}).empty() && !textLookFromText("align=around"), "A look is written and read back.");
    TextLook wide{"Amiri"};
    wide.align = TextAlign::justify;
    wide.flow = TextFlow::rightToLeft;
    wide.spacing = 1.15f;
    wide.icon = "Help";
    require(textLookFromText(textLookText(wide)) == wide && !textLookFromText("spacing=fast") && !textLookFromText("spacing=90"), "Spacing, direction and picture too.");
    for (int i = 0; i <= static_cast<int>(LineEnd::slash); ++i) {
        const auto end = static_cast<LineEnd>(i);
        require(lineEndFromName(lineEndName(end)) == end, "Every line end has its own name.");
    }
}

void checkReadingOrder() {
    const auto mark = [](const char* id, std::uint32_t page, double left, double top) {
        Annotation a;
        a.id = id;
        a.kind = Kind::highlight;
        a.page = page;
        a.quads = {quadFromRect({left, top, left + 0.2, top + 0.02}), quadFromRect({0.1, top + 0.03, 0.9, top + 0.05})};
        return a;
    };
    std::vector<Annotation> all{mark("low", 0, 0.1, 0.5), mark("left", 0, 0.1, 0.201), mark("right", 0, 0.6, 0.2),
                                box("shape", Kind::rectangle, {0.35, 0.2, 0.55, 0.9}), mark("next page", 1, 0.1, 0.1)};
    Annotation reply;
    reply.id = "reply";
    reply.kind = Kind::note;
    reply.rect = {0.1, 0.9, 0.12, 0.92};
    reply.replyTo = "left";
    all.push_back(reply);
    const auto order = [&all](bool rtl) {
        std::vector<const Annotation*> list;
        for (const Annotation& a : all) list.push_back(&a);
        std::string names;
        for (const Annotation* a : inReadingOrder(list, [rtl](std::uint32_t) { return rtl; })) names += a->id + ",";
        return names;
    };
    require(order(false) == "left,reply,shape,right,low,next page,", "Left to right along a line: " + order(false));
    require(order(true) == "right,shape,left,reply,low,next page,", "Right to left on a page of Arabic: " + order(true));
}

void checkTypedText() {
    Annotation boxed = box("tb", Kind::freeText, {0.5, 0.1, 0.8, 0.2});
    boxed.contents = "in a box";
    boxed.width = 1;
    Annotation typed = box("t", Kind::freeText, {0.1, 0.1, 0.3, 0.15});
    typed.width = 0;
    typed.contents = "one";
    AnnotationEditor editor("doc-1");
    require(editor.add(boxed).ok && editor.setText(std::vector<TextEdit>{{"tb", "more words", boxed.rect, 18, {}}}).ok && isTextBox(*editor.find("tb")), "A box stays a box when its words change.");
    require(editor.undo().ok && editor.find("tb")->contents == "in a box", "Its old words come back.");
    require(editor.add(typed).ok && editor.setText(std::vector<TextEdit>{{"t", "one two", {0.1, 0.1, 0.5, 0.15}, 18, {}}}).ok, "New words.");
    require(near(editor.find("t")->rect.right, 0.5) && editor.find("t")->fontSize == 18, "The box and size follow.");
    require(editor.undo().ok && editor.find("t")->contents == "one" && near(editor.find("t")->rect.right, 0.3), "One step.");
    require(editor.undoStamp() != 0 && editor.redoStamp() > editor.undoStamp(), "Steps are numbered in the order they were made.");
}

} // namespace

int main() {
    try {
        checkPageGeometry();
        checkModel();
        for (int kind = 0; kind <= static_cast<int>(EditKind::revert); ++kind) require(editKindName(static_cast<EditKind>(kind)) != "unknown", "Undo has a name for every step.");
        checkShapesAndLooks();
        checkReadingOrder();
        checkInkGeometry();
        checkEditor();
        checkUndoKeepsDrawingOrder();
        checkEraserContact();
        checkEraseLimit();
        checkSimplifyLongStroke();
        checkLoad();
        checkUnusableSizes();
        checkBackToEmbedded();
        checkSelectionEdits();
        checkGeometryLimits();
        checkLassoAndQuads();
        checkCaret();
        checkStoring();
        checkRestoreDeleted();
        checkRevert();
        checkEraserGesture();
        checkPaste();
        checkSaveSnapshot();
        checkReplies();
        checkJoinedSteps();
        checkTakeBackAndCopies();
        checkTypedText();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << "annotation core: all checks passed\n";
    return 0;
}
