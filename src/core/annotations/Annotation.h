#pragma once

// N6.1 annotation model (pure C++; no Qt, SQL or engine types).
//
// Coordinates are fractions (0–1) of the page as displayed at view rotation 0
// (the PDF's own /Rotate applied), origin top-left: the same frame as the
// location envelope (ADR-0008). PageGeometry converts them to PDF user space
// when a save writes them; nothing else in Atlas needs PDF units. Widths are in
// points (1/72 inch) so a stroke keeps its thickness at every zoom.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace atlas::annotations {

// Stroke points plus quad corners one annotation may hold.
inline constexpr std::size_t maxPointsPerAnnotation = 100'000;

enum class Kind : std::uint8_t {
    ink,       // free-hand pen or highlighter strokes
    highlight, // text markup: one quad per line
    underline,
    strikeout,
    squiggly,
    note,      // sticky note at a point (rect is its icon)
    freeText,  // typed words; with a line width, inside a drawn box; a callout has its pointer in strokes[0]
    line,      // plain at both ends
    arrow,     // a line with something at one end or both
    rectangle,
    ellipse,
    polygon,   // corners in strokes[0], joined all round
    polyline,  // points in strokes[0], open at both ends
    caret,     // where words go in (rect); with quads, what they take the place of is struck out
    other,     // a PDF annotation type Atlas shows but does not edit (stamp, link, widget, …)
};

// Same states and meaning as bookmarks (DATA_AND_SAFETY.md): nothing is
// Embedded before a validated write and reopen.
enum class StorageState : std::uint8_t {
    embedded,      // in the PDF as last read, unchanged
    localOnly,     // made in Atlas, not in the PDF
    pendingEmbed,  // local, to be written when the PDF can be changed
    localOverride, // in the PDF, changed in Atlas
    locallyHidden, // in the PDF, deleted in Atlas: removed from the PDF on the next save
    conflict,      // local work and the PDF disagree; needs a decision
};

struct Point final {
    double x{};
    double y{};
    friend bool operator==(const Point&, const Point&) = default;
};

struct Rect final {
    double left{};
    double top{};
    double right{};
    double bottom{};
    [[nodiscard]] double width() const noexcept { return right - left; }
    [[nodiscard]] double height() const noexcept { return bottom - top; }
    [[nodiscard]] bool empty() const noexcept { return !(right > left) || !(bottom > top); }
    friend bool operator==(const Rect&, const Rect&) = default;
};

// One line of text markup. Corners are named as the reader sees the text upright,
// so an underline follows bottomLeft to bottomRight on rotated text too.
struct Quad final {
    Point topLeft{};
    Point topRight{};
    Point bottomRight{};
    Point bottomLeft{};
    friend bool operator==(const Quad&, const Quad&) = default;
};

struct Stroke final {
    std::vector<Point> points;
    std::vector<float> pressure; // empty, or one value (0–1) per point
    friend bool operator==(const Stroke&, const Stroke&) = default;
};

// The PDF's own styles for the end of a line (ISO 32000-1, table 176).
enum class LineEnd : std::uint8_t {
    none,
    openArrow,
    closedArrow,
    reverseOpenArrow,
    reverseClosedArrow,
    butt,
    circle,
    square,
    diamond,
    slash,
};

enum class TextAlign : std::uint8_t { natural, left, center, right, justify }; // natural: where the script begins
enum class TextFlow : std::uint8_t { natural, leftToRight, rightToLeft }; // natural: as the words of each paragraph say

// How typed words look, beside their colour and size, and which picture a note has.
struct TextLook final {
    std::string family; // empty: Atlas's own choice
    bool bold{false};
    bool italic{false};
    bool underline{false};
    bool strikeout{false};
    TextAlign align{TextAlign::natural};
    TextFlow flow{TextFlow::natural};
    float spacing{1.0f};  // from line to line; 2 is double
    std::string icon;     // of a note: its /Name in the PDF ("Note", "Help"); empty when nobody has said
    friend bool operator==(const TextLook&, const TextLook&) = default;
};

// What reviewers said of a comment. Other people's are read from the PDF; the last one counts.
struct Review final {
    std::string status;    // one of reviewStatuses, or empty
    std::string statusBy;
    std::string statusAt;  // ISO 8601 UTC, like the dates of the comment
    bool checked{false};   // a tick beside it in the list
    std::string checkedBy;
    std::string checkedAt;
    friend bool operator==(const Review&, const Review&) = default;
};
inline constexpr std::array<std::string_view, 6> reviewStatuses{"accepted", "rejected", "cancelled", "completed", "deferred", "future"};

struct Annotation final {
    std::string id;           // Atlas's ID (UUID text); stable across saves
    std::uint32_t page{};     // zero-based page index
    std::int64_t order{};     // drawing order on the page, lowest first; the editor numbers new ones
    Kind kind{Kind::ink};
    StorageState state{StorageState::localOnly};
    std::uint32_t color{0xE5484DFFu}; // 0xRRGGBBAA
    float opacity{1.0f};      // 0–1 (highlighter presets use less than 1)
    float width{1.5f};        // stroke or border width in points
    float fontSize{12.0f};    // free text, in points
    std::uint32_t fill{0};    // inside a shape, a line's ends or a text box, 0xRRGGBBFF; 0 for none
    std::uint32_t frame{0};   // a text box's line, 0xRRGGBBFF; 0: the colour of its words
    std::vector<float> dash;  // lines and shapes: lengths of line and gap in points; empty: unbroken
    float cloud{0};           // a shape drawn as a cloud: 1 small bumps, 2 large; 0 for none
    LineEnd fromEnd{LineEnd::none}; // arrow and polyline; for a callout, its tip
    LineEnd toEnd{LineEnd::none};
    TextLook text;            // free text
    std::vector<Stroke> strokes; // ink; the points of a polygon, a polyline or a callout's pointer
    std::vector<Quad> quads;     // text markup, one per line
    Rect rect{};                 // note icon, text box, rectangle or ellipse bounds
    // A turned rectangle, ellipse or typed text: `rect` is where it would stand upright, and it is
    // drawn turned round its middle, in degrees clockwise from 0 to under 360. Other kinds turn
    // their points. `aspect` is width over height of the page, which fractions alone do not tell.
    float turn{0};
    float aspect{1};
    Point from{};                // line and arrow
    Point to{};
    std::string contents;     // note or comment text, UTF-8 exactly as typed
    std::string author;       // from Preferences → Identity, as typed
    std::string subject;      // a heading the reader or another program gave it
    Review review;
    std::string created;      // ISO 8601 UTC
    std::string modified;     // ISO 8601 UTC
    bool hidden{false};       // shown or hidden in Atlas (C16); never a deletion
    // A reply: the ID of the annotation it answers. Always a note, listed with that
    // annotation and never drawn. A fresh reading of a PDF has the object reference
    // here ("12 0 R") until reconcile() knows the ID.
    std::string replyTo;
    // Comments of one page that are chosen, moved and deleted together have the ID of one of
    // them here, that one too. A fresh reading has its object reference, like replyTo.
    std::string group;
    // Where the PDF keeps it; both empty for Atlas's own. An annotation written
    // inside the page's /Annots array has no object reference, only its index.
    std::string pdfRef;       // "12 0 R"
    std::optional<std::uint32_t> pdfIndex;
    std::string pdfName;      // its /NM, which other programs keep; Atlas writes the ID there
    bool hiddenInPdf{false};  // the PDF itself says not to show it
    // The PDF has only its data, and the PDF engine makes no drawing from that: Atlas draws it.
    bool notDrawn{false};
    bool locked{false};       // not to be moved, changed or deleted until it is unlocked; replies may come
    bool editable{true};      // false for PDF types Atlas shows read-only
    friend bool operator==(const Annotation&, const Annotation&) = default;
};

// True when the PDF holds this annotation, changed in Atlas or not.
[[nodiscard]] bool isFromPdf(const Annotation& annotation) noexcept;
// True when an annotation is still as the PDF has it. Whether it is shown, its
// drawing order, its time stamp and its state are not part of that.
[[nodiscard]] bool matchesPdf(const Annotation& annotation, const Annotation& pdfVersion);
[[nodiscard]] Quad quadFromRect(const Rect& rect) noexcept;
// The area an annotation covers, in page fractions (without its line width).
[[nodiscard]] Rect bounds(const Annotation& annotation);
[[nodiscard]] Rect unite(const Rect& a, const Rect& b);
[[nodiscard]] bool isTextMarkup(Kind kind) noexcept;
// It stands on its words: it is not moved or sized by hand.
[[nodiscard]] bool followsWords(Kind kind) noexcept;
// One can become the other and stay the same comment: a highlight an underline,
// a line an arrow.
[[nodiscard]] bool sameFamily(Kind a, Kind b) noexcept;
[[nodiscard]] bool canFill(Kind kind) noexcept;
[[nodiscard]] bool canDash(Kind kind) noexcept;
[[nodiscard]] bool canCloud(Kind kind) noexcept;
[[nodiscard]] bool hasEnds(Kind kind) noexcept;
// Stable machine names ("none", "openArrow", …) for storage, settings and export.
[[nodiscard]] const char* lineEndName(LineEnd end) noexcept;
[[nodiscard]] std::optional<LineEnd> lineEndFromName(std::string_view name) noexcept;
// "bold italic align=center spacing=1.5 font=Amiri" for storage and settings; "" for the usual look.
[[nodiscard]] std::string textLookText(const TextLook& look);
[[nodiscard]] std::optional<TextLook> textLookFromText(std::string_view text);
[[nodiscard]] bool validSpacing(float spacing) noexcept;
[[nodiscard]] bool validIcon(std::string_view name) noexcept;
// A line is an arrow when it has an end, and an arrow without one is a line.
void nameLine(Annotation& annotation) noexcept;
// "8 3 2 3" for storage and settings; "" for an unbroken line. The other way it is
// nothing when the text is not a list of lengths a line can have.
[[nodiscard]] std::string dashText(const std::vector<float>& dash);
[[nodiscard]] std::optional<std::vector<float>> dashFromText(std::string_view text);
[[nodiscard]] bool validDash(const std::vector<float>& dash) noexcept;
// Typed words inside a drawn box, not the typewriter's bare words.
[[nodiscard]] bool isTextBox(const Annotation& annotation) noexcept;
// A text box that points at something.
[[nodiscard]] bool isCallout(const Annotation& annotation) noexcept;
// Where a callout's pointer leaves its box for a tip at `tip`: the middle of the nearest side.
[[nodiscard]] Point pointerStart(const Rect& box, Point tip) noexcept;
[[nodiscard]] bool canTurn(const Annotation& annotation) noexcept;
// `p` turned round `middle`, in degrees clockwise, on a page of that aspect.
[[nodiscard]] Point turned(Point p, Point middle, double degrees, double aspect) noexcept;
[[nodiscard]] Point middleOf(const Rect& rect) noexcept;
// Where `to` must stand, turned round its own middle, to look like a part of the turned `from`:
// the side or corner that was not dragged stays where it is.
[[nodiscard]] Rect turnedWithin(const Rect& from, const Rect& to, double degrees, double aspect) noexcept;
// What the handles go round: bounds(), but a callout's box without its pointer, and what is
// turned as it would stand upright.
[[nodiscard]] Rect frameOf(const Annotation& annotation);
// Stable machine names ("ink", "highlight", …) for storage and export.
[[nodiscard]] const char* kindName(Kind kind) noexcept;
// The mark for new words at `x` on a line of text, all in points; as large as other programs make it.
[[nodiscard]] Rect caretOnLine(double x, double lineTop, double lineBottom, double pageWidth, double pageHeight) noexcept;
// The kind as the reader knows it: kindName(), but "textbox", "callout", "cloud", "insertText" and
// "replaceText" by name.
// PDF has no arc: it is a drawn line that is called one, as the subject other programs show.
inline constexpr const char* arcSubject = "Arc";
[[nodiscard]] bool isArc(const Annotation& annotation) noexcept;
// A quarter of an oval that leaves `from` level and comes to `to` upright.
[[nodiscard]] Stroke arcBetween(Point from, Point to);
[[nodiscard]] const char* shownKindName(const Annotation& annotation) noexcept;
[[nodiscard]] bool kindFromName(const std::string& name, Kind& kind) noexcept;

} // namespace atlas::annotations
