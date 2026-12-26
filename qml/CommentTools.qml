pragma Singleton
import QtQuick
import Atlas.Reader

// The comment tools and kinds of comment, named once for the ribbon, the menus,
// the panels and the shortcuts.
QtObject {
    id: tools

    // tool, style (its name in preferences.toolStyles), label, icon, Foxit's shortcut (Atlas's own where Foxit has none)
    // and the single letter other PDF programs use, when the reader has turned those on
    readonly property var all: [
        { tool: ReaderViewport.HighlightTool, style: "highlight", key: "comment.highlight", icon: "highlight", keys: "Shift+H" },
        { tool: ReaderViewport.UnderlineTool, style: "underline", key: "comment.underline", icon: "text_underline", keys: "Ctrl+U" },
        { tool: ReaderViewport.StrikeoutTool, style: "strikeout", key: "comment.strikeout", icon: "text_strikethrough", keys: "Shift+S" },
        { tool: ReaderViewport.SquigglyTool, style: "squiggly", key: "comment.squiggly", icon: "text_underline_squiggly", keys: "" },
        { tool: ReaderViewport.ReplaceTextTool, style: "replaceText", key: "comment.replaceText", icon: "text_replace", keys: "Ctrl+Shift+R", letter: "E" },
        { tool: ReaderViewport.InsertTextTool, style: "insertText", key: "comment.insertText", icon: "text_insert", keys: "Shift+I" },
        { tool: ReaderViewport.AreaHighlightTool, style: "areaHighlight", key: "comment.areaHighlight", icon: "color_fill", keys: "" },
        { tool: ReaderViewport.NoteTool, style: "note", key: "comment.note", icon: "note", keys: "Ctrl+Shift+N", letter: "S" },
        { tool: ReaderViewport.TypewriterTool, style: "typewriter", key: "comment.typewriter", icon: "text_t", keys: "Shift+T" },
        { tool: ReaderViewport.TextboxTool, style: "textbox", key: "comment.textbox", icon: "textbox", keys: "Shift+E", letter: "X" },
        { tool: ReaderViewport.CalloutTool, style: "callout", key: "comment.callout", icon: "tooltip_quote", keys: "Shift+C" },
        { tool: ReaderViewport.PencilTool, style: "pencil", key: "comment.pencil", icon: "pen", keys: "Shift+P" },
        { tool: ReaderViewport.MarkerTool, style: "marker", key: "comment.marker", icon: "inking_tool", keys: "Shift+M" },
        { tool: ReaderViewport.EraserTool, style: "", key: "comment.eraser", icon: "eraser", keys: "Shift+X" },
        { tool: ReaderViewport.RectangleTool, style: "rectangle", key: "comment.rectangle", icon: "rectangle_landscape", keys: "Shift+R" },
        { tool: ReaderViewport.EllipseTool, style: "ellipse", key: "comment.oval", icon: "oval", keys: "" },
        { tool: ReaderViewport.PolygonTool, style: "polygon", key: "comment.polygon", icon: "pentagon", keys: "" },
        { tool: ReaderViewport.CloudTool, style: "cloud", key: "comment.cloud", icon: "cloud", keys: "", letter: "Q" },
        { tool: ReaderViewport.ArrowTool, style: "arrow", key: "comment.arrow", icon: "arrow_up_right", keys: "Shift+W" },
        { tool: ReaderViewport.LineTool, style: "line", key: "comment.line", icon: "line", keys: "" },
        { tool: ReaderViewport.PolylineTool, style: "polyline", key: "comment.polyline", icon: "data_line", keys: "" },
        { tool: ReaderViewport.ArcTool, style: "arc", key: "comment.arc", icon: "arc", keys: "" },
        { tool: ReaderViewport.SelectAnnotationTool, style: "", key: "comment.select", icon: "select_object", keys: "Shift+A", letter: "R" },
        { tool: ReaderViewport.LassoTool, style: "", key: "comment.lasso", icon: "lasso", keys: "" }
    ]
    readonly property var shapes: [ReaderViewport.RectangleTool, ReaderViewport.EllipseTool, ReaderViewport.PolygonTool, ReaderViewport.CloudTool,
                                  ReaderViewport.ArrowTool, ReaderViewport.LineTool, ReaderViewport.PolylineTool, ReaderViewport.ArcTool]
    readonly property var marks: [ReaderViewport.HighlightTool, ReaderViewport.UnderlineTool, ReaderViewport.StrikeoutTool, ReaderViewport.SquigglyTool,
                                 ReaderViewport.ReplaceTextTool]
    readonly property var markColors: ["#ffed00", "#33cc00", "#1e90ff", "#ff4fb4", "#ff8000"]   // of `colors`
    readonly property var stays: [ReaderViewport.PencilTool, ReaderViewport.MarkerTool, ReaderViewport.EraserTool] // until another tool is chosen
    // Shift+U and Shift+D go through these, as in Foxit; U and D take the last one used.
    readonly property var markTurn: [ReaderViewport.HighlightTool, ReaderViewport.UnderlineTool, ReaderViewport.StrikeoutTool, ReaderViewport.SquigglyTool]
    readonly property var drawingTurn: [ReaderViewport.CloudTool, ReaderViewport.ArrowTool, ReaderViewport.LineTool, ReaderViewport.RectangleTool, ReaderViewport.EllipseTool,
                                        ReaderViewport.PolylineTool, ReaderViewport.PolygonTool, ReaderViewport.ArcTool, ReaderViewport.PencilTool, ReaderViewport.EraserTool]
    property int lastMark: ReaderViewport.HighlightTool
    property int lastDrawing: ReaderViewport.PencilTool
    function used(tool) {
        if (markTurn.includes(tool)) lastMark = tool
        else if (drawingTurn.includes(tool)) lastDrawing = tool
    }
    // The next one when one of them is in use, else the last one used.
    function nextOf(turn, now, last) {
        const at = turn.indexOf(now)
        return at < 0 ? last : turn[(at + 1) % turn.length]
    }
    function entry(tool) { return all.find(t => t.tool === tool) || null }
    function styleOf(tool) { const found = entry(tool); return found ? found.style : "" }
    // Marks what is already selected when there is a selection.
    function marksText(tool) {
        return marks.indexOf(tool) >= 0
    }

    readonly property var kinds: ({
        ink: { key: "comment.kind.ink", icon: "pen", style: "pencil" },
        highlight: { key: "comment.kind.highlight", icon: "highlight", style: "highlight" },
        underline: { key: "comment.kind.underline", icon: "text_underline", style: "underline" },
        strikeout: { key: "comment.kind.strikeout", icon: "text_strikethrough", style: "strikeout" },
        squiggly: { key: "comment.kind.squiggly", icon: "text_underline_squiggly", style: "squiggly" },
        replaceText: { key: "comment.replaceText", icon: "text_replace", style: "replaceText" },
        insertText: { key: "comment.insertText", icon: "text_insert", style: "insertText" },
        note: { key: "comment.kind.note", icon: "note", style: "note" },
        freeText: { key: "comment.kind.freeText", icon: "text_t", style: "typewriter" },
        textbox: { key: "comment.textbox", icon: "textbox", style: "textbox" },
        callout: { key: "comment.callout", icon: "tooltip_quote", style: "callout" },
        line: { key: "comment.kind.line", icon: "line", style: "line" },
        arrow: { key: "comment.kind.arrow", icon: "arrow_up_right", style: "arrow" },
        rectangle: { key: "comment.kind.rectangle", icon: "rectangle_landscape", style: "rectangle" },
        ellipse: { key: "comment.kind.ellipse", icon: "oval", style: "ellipse" },
        polygon: { key: "comment.polygon", icon: "pentagon", style: "polygon" },
        cloud: { key: "comment.cloud", icon: "cloud", style: "cloud" },
        arc: { key: "comment.arc", icon: "arc", style: "arc" },
        polyline: { key: "comment.polyline", icon: "data_line", style: "polyline" },
        other: { key: "comment.kind.other", icon: "comment", style: "" }
    })
    function kind(name) { return kinds[name] || kinds.other }
    // Its words are on the page itself, not in a pop-up note.
    function isTyped(name) { return name === "freeText" || name === "textbox" || name === "callout" }

    readonly property var fontSizes: [6, 8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 28, 32, 36, 48, 72]
    function nextFontSize(size, by) {
        const next = by > 0 ? fontSizes.find(s => s > size + 0.01) : fontSizes.filter(s => s < size - 0.01).pop()
        return next || size
    }
    // The pictures a note can have (its name in the PDF), and how far apart typed lines stand.
    readonly property var noteIcons: ["Note", "Comment", "Help", "Key", "Insert", "Paragraph"]
    readonly property var lineSpacings: [1, 1.15, 1.5, 2, 2.5, 3]
    readonly property var statuses: ["none", "accepted", "rejected", "cancelled", "completed", "deferred", "future"]
    // What the Format panel offers for lines (the names of AnnotationStyle.h).
    readonly property var dashes: [{ dash: "", key: "comment.dash.none" }, { dash: "2 2", key: "comment.dash.short" },
                                   { dash: "4 4", key: "comment.dash.medium" }, { dash: "8 4", key: "comment.dash.long" },
                                   { dash: "8 3 2 3", key: "comment.dash.dot" }]
    readonly property var clouds: [{ cloud: 1, key: "comment.cloud.small" }, { cloud: 2, key: "comment.cloud.large" }]
    readonly property var closedEnds: ["closedArrow", "reverseClosedArrow", "circle", "square", "diamond"] // these can be filled
    function lineEnds(key, ink) {
        return ["none", "openArrow", "closedArrow", "reverseOpenArrow", "reverseClosedArrow", "butt", "circle", "square", "diamond", "slash"]
            .map(end => ({ value: end, label: I18n.t("comment.end." + end), tool: "line", look: { [key]: end, color: ink, width: 1 } }))
    }

    // Fonts for typed words. Good ones for Urdu and Arabic come first when this computer has them.
    readonly property var fonts: {
        const installed = Qt.fontFamilies().filter(family => !family.startsWith("@") && !family.startsWith("."))
        const first = ["Jameel Noori Nastaleeq", "Noto Nastaliq Urdu", "Mehr Nastaliq Web", "Alvi Nastaleeq", "Urdu Typesetting",
                       "Amiri", "Scheherazade New", "Noto Naskh Arabic", "Traditional Arabic", "Arabic Typesetting", "Sakkal Majalla", "Simplified Arabic"]
            .filter(family => installed.indexOf(family) >= 0)
        return [{ value: "", label: I18n.t("comment.font.default") }]
            .concat(first.concat(installed.filter(family => first.indexOf(family) < 0)).map(family => ({ value: family, label: family })))
    }

    readonly property var colors: [
        { value: "#ff0000", key: "comment.color.red" }, { value: "#ff8000", key: "comment.color.orange" },
        { value: "#ffed00", key: "comment.color.yellow" }, { value: "#33cc00", key: "comment.color.green" },
        { value: "#00b8a9", key: "comment.color.teal" }, { value: "#1e90ff", key: "comment.color.sky" },
        { value: "#0000ff", key: "comment.color.blue" }, { value: "#8a2be2", key: "comment.color.purple" },
        { value: "#ff4fb4", key: "comment.color.pink" }, { value: "#000000", key: "comment.color.black" }
    ]
    // The reader's own name for a colour, else the usual one.
    function colorName(color) {
        const own = preferences.colorNames[String(color).toLowerCase()]
        return own ? I18n.content(own) : usualColorName(color)
    }
    // Its name in the list, else its number.
    function usualColorName(color) {
        const found = colors.find(c => Qt.colorEqual(c.value, color))
        return found ? I18n.t(found.key) : I18n.ltr(String(color).toUpperCase())
    }

    // A date as the reader's language writes it; "" for a date that cannot be read.
    function dateText(iso) {
        const date = new Date(iso)
        return iso.length === 0 || isNaN(date.getTime()) ? "" : date.toLocaleString(I18n.locale, Locale.ShortFormat)
    }

    readonly property var aligns: [
        { how: "left", icon: "align_left" }, { how: "center", icon: "align_center_horizontal" }, { how: "right", icon: "align_right" },
        { how: "top", icon: "align_top" }, { how: "middle", icon: "align_center_vertical" }, { how: "bottom", icon: "align_bottom" }]
    readonly property var pageCenters: [
        { how: "center", key: "comment.centerAcross", icon: "align_center_horizontal" },
        { how: "middle", key: "comment.centerDown", icon: "align_center_vertical" }, { how: "both", key: "comment.centerBoth", icon: "my_location" }]

    // Why something was refused, for the reader; "" when there is nothing to say.
    function refusal(reason) {
        const known = ["notDrawings", "severalReplies", "readOnly", "resolveFirst", "tooLong", "tooLarge", "notStored", "noText", "locked", "eraserInkOnly", "loading", "saving", "storageError"]
        const quiet = ["busy", "noChange", "nothingToUndo", "nothingToRedo", "nothingSelected", "empty", "notErasing", "none"]
        if (quiet.indexOf(reason) >= 0) return ""
        return I18n.t("comment.refused." + (known.indexOf(reason) >= 0 ? reason : "other"))
    }
}
