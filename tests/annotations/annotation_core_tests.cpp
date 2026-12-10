// N6.1: annotation model, page geometry for every /Rotate, ink geometry and the
// editing engine with undo (pure C++).

#include "core/annotations/Annotation.h"
#include "core/annotations/AnnotationEditor.h"
#include "core/annotations/InkGeometry.h"
#include "core/annotations/PageGeometry.h"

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
                         Kind::freeText, Kind::line, Kind::arrow, Kind::rectangle, Kind::ellipse, Kind::other}) {
        require(kindFromName(kindName(k), kind) && kind == k, "Kind names round-trip.");
    }
    require(!kindFromName("stamp", kind), "Unknown names are refused.");
    const Annotation ink = inkLine("a", 0, {0.1, 0.2}, {0.5, 0.6});
    const Rect r = bounds(ink);
    require(near(r.left, 0.1) && near(r.top, 0.2) && near(r.right, 0.5) && near(r.bottom, 0.6), "Ink bounds cover its points.");
    Annotation mark;
    mark.kind = Kind::highlight;
    mark.quads = {{0.1, 0.1, 0.5, 0.12}, {0.1, 0.13, 0.3, 0.15}};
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
    const Annotation note = box("n", Kind::note, {0.2, 0.2, 0.25, 0.25});
    require(hits(note, {0.22, 0.22}, page, 0.0), "A note is hit anywhere on its icon.");
    const Annotation ring = box("e", Kind::ellipse, {0.2, 0.2, 0.4, 0.4});
    require(hits(ring, {0.4, 0.3}, page, 1.0) && !hits(ring, {0.3, 0.3}, page, 1.0), "An ellipse is hit on its outline.");
    Annotation arrow;
    arrow.kind = Kind::arrow;
    arrow.from = {0.1, 0.1};
    arrow.to = {0.5, 0.5};
    require(hits(arrow, {0.3, 0.3}, page, 0.5), "A line is hit along its length.");

    // Partial eraser: a vertical pass through the middle cuts the stroke in two.
    const std::vector<Point> pass{{0.5, 0.4}, {0.5, 0.6}};
    const std::vector<Stroke> cut = eraseAlong(ink.strokes, pass, 6.0, page);
    require(cut.size() == 2, "Erasing through the middle leaves two pieces.");
    for (const Stroke& piece : cut) {
        require(piece.points.size() >= 2 && piece.pressure.size() == piece.points.size(), "Pieces keep pressure per point.");
        for (const Point& p : piece.points) require(std::fabs(p.x - 0.5) * 600 > 6.0, "Nothing within the eraser survives.");
    }
    require(cut[0].points.front() == ink.strokes[0].points.front() && cut[1].points.back() == ink.strokes[0].points.back(),
            "The untouched ends are exactly where they were.");
    const std::vector<Point> away{{0.5, 0.9}, {0.6, 0.9}};
    require(eraseAlong(ink.strokes, away, 6.0, page) == ink.strokes, "An eraser that misses changes nothing.");
    const std::vector<Point> over{{0.0, 0.5}, {1.0, 0.5}};
    require(eraseAlong(ink.strokes, over, 6.0, page).empty(), "Erasing along the whole stroke removes it.");
    require(touchedBy(ink, pass, 6.0, page) && !touchedBy(ink, away, 6.0, page), "Whole-stroke erasing knows what it touched.");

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
    AnnotationEditor editor("doc-1", {fromPdf(box("pdf-note", Kind::note, {0.1, 0.1, 0.13, 0.13}), "12 0 R"), stamp});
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

    // Read-only PDF types: hide or delete, never edit.
    const std::vector<std::string> stampIds{"pdf-stamp"};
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
    editor.reset({conflicted, inkLine("top", 0, {0.2, 0.3}, {0.4, 0.3})});
    require(!editor.canUndo() && !editor.canRedo(), "Reset clears history.");
    const std::vector<std::string> conflictIds{"pdf-rect"};
    require(editor.setStyle(conflictIds, Style{std::nullopt, 0.5f, std::nullopt}).reason == "resolveFirst",
            "A conflict must be resolved before an edit.");
    require(editor.remove(conflictIds).reason == "resolveFirst", "Or a delete.");
    require(editor.at(0, {0.2, 0.3}, page, 1.0)->id == "top", "The topmost annotation is hit first.");
    require(editor.setStyle(std::vector<std::string>{"top"}, Style{std::nullopt, 1.5f, std::nullopt}).reason == "invalidStyle",
            "Opacity above 1 is refused.");

    // History is capped.
    editor.reset({});
    for (std::size_t i = 0; i < AnnotationEditor::maxHistory + 20; ++i) {
        require(editor.add(inkLine("h" + std::to_string(i), 1, {0.1, 0.1}, {0.2, 0.2})).ok, "History fill.");
    }
    std::size_t undone = 0;
    while (editor.undo().ok) ++undone;
    require(undone == AnnotationEditor::maxHistory && editor.size() == 20, "Undo history keeps the last 500 steps.");
}

} // namespace

int main() {
    try {
        checkPageGeometry();
        checkModel();
        checkInkGeometry();
        checkEditor();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << "annotation core: all checks passed\n";
    return 0;
}
