pragma Singleton
import QtQuick
import Atlas.Reader

// The comment tools and kinds of comment, named once for the ribbon, the menus,
// the panels and the shortcuts.
QtObject {
    id: tools

    // tool, style (its name in preferences.toolStyles), label, icon and Foxit's shortcut
    readonly property var all: [
        { tool: ReaderViewport.HighlightTool, style: "highlight", key: "comment.highlight", icon: "highlight", keys: "Shift+H" },
        { tool: ReaderViewport.UnderlineTool, style: "underline", key: "comment.underline", icon: "text_underline", keys: "Ctrl+U" },
        { tool: ReaderViewport.StrikeoutTool, style: "strikeout", key: "comment.strikeout", icon: "text_strikethrough", keys: "Shift+S" },
        { tool: ReaderViewport.AreaHighlightTool, style: "areaHighlight", key: "comment.areaHighlight", icon: "color_fill", keys: "" },
        { tool: ReaderViewport.NoteTool, style: "note", key: "comment.note", icon: "note", keys: "Ctrl+Shift+N" },
        { tool: ReaderViewport.TypewriterTool, style: "typewriter", key: "comment.typewriter", icon: "text_t", keys: "Shift+T" },
        { tool: ReaderViewport.TextboxTool, style: "textbox", key: "comment.textbox", icon: "textbox", keys: "Shift+E" },
        { tool: ReaderViewport.PencilTool, style: "pencil", key: "comment.pencil", icon: "pen", keys: "Shift+P" },
        { tool: ReaderViewport.MarkerTool, style: "marker", key: "comment.marker", icon: "inking_tool", keys: "" },
        { tool: ReaderViewport.EraserTool, style: "", key: "comment.eraser", icon: "eraser", keys: "" },
        { tool: ReaderViewport.RectangleTool, style: "rectangle", key: "comment.rectangle", icon: "rectangle_landscape", keys: "" },
        { tool: ReaderViewport.EllipseTool, style: "ellipse", key: "comment.oval", icon: "oval", keys: "" },
        { tool: ReaderViewport.ArrowTool, style: "arrow", key: "comment.arrow", icon: "arrow_up_right", keys: "" },
        { tool: ReaderViewport.LineTool, style: "line", key: "comment.line", icon: "line", keys: "" },
        { tool: ReaderViewport.SelectAnnotationTool, style: "", key: "comment.select", icon: "select_object", keys: "" },
        { tool: ReaderViewport.LassoTool, style: "", key: "comment.lasso", icon: "lasso", keys: "" }
    ]
    readonly property var shapes: [ReaderViewport.RectangleTool, ReaderViewport.EllipseTool, ReaderViewport.ArrowTool, ReaderViewport.LineTool]
    readonly property var stays: [ReaderViewport.PencilTool, ReaderViewport.MarkerTool, ReaderViewport.EraserTool] // until another tool is chosen
    function entry(tool) { return all.find(t => t.tool === tool) || null }
    function styleOf(tool) { const found = entry(tool); return found ? found.style : "" }
    // Marks what is already selected when there is a selection.
    function marksText(tool) {
        return tool === ReaderViewport.HighlightTool || tool === ReaderViewport.UnderlineTool || tool === ReaderViewport.StrikeoutTool
    }

    readonly property var kinds: ({
        ink: { key: "comment.kind.ink", icon: "pen", style: "pencil" },
        highlight: { key: "comment.kind.highlight", icon: "highlight", style: "highlight" },
        underline: { key: "comment.kind.underline", icon: "text_underline", style: "underline" },
        strikeout: { key: "comment.kind.strikeout", icon: "text_strikethrough", style: "strikeout" },
        squiggly: { key: "comment.kind.squiggly", icon: "text_underline", style: "squiggly" },
        note: { key: "comment.kind.note", icon: "note", style: "note" },
        freeText: { key: "comment.kind.freeText", icon: "text_t", style: "typewriter" },
        textbox: { key: "comment.textbox", icon: "textbox", style: "textbox" },
        line: { key: "comment.kind.line", icon: "line", style: "line" },
        arrow: { key: "comment.kind.arrow", icon: "arrow_up_right", style: "arrow" },
        rectangle: { key: "comment.kind.rectangle", icon: "rectangle_landscape", style: "rectangle" },
        ellipse: { key: "comment.kind.ellipse", icon: "oval", style: "ellipse" },
        other: { key: "comment.kind.other", icon: "comment", style: "" }
    })
    function kind(name) { return kinds[name] || kinds.other }
    // Its words are on the page itself, not in a pop-up note.
    function isTyped(name) { return name === "freeText" || name === "textbox" }

    readonly property var colors: [
        { value: "#ff0000", key: "comment.color.red" }, { value: "#ff8000", key: "comment.color.orange" },
        { value: "#ffed00", key: "comment.color.yellow" }, { value: "#33cc00", key: "comment.color.green" },
        { value: "#00b8a9", key: "comment.color.teal" }, { value: "#1e90ff", key: "comment.color.sky" },
        { value: "#0000ff", key: "comment.color.blue" }, { value: "#8a2be2", key: "comment.color.purple" },
        { value: "#ff4fb4", key: "comment.color.pink" }, { value: "#000000", key: "comment.color.black" }
    ]
    // The name of a colour in the list, else its number.
    function colorName(color) {
        const found = colors.find(c => Qt.colorEqual(c.value, color))
        return found ? I18n.t(found.key) : I18n.ltr(String(color).toUpperCase())
    }

    // A date as the reader's language writes it; "" for a date that cannot be read.
    function dateText(iso) {
        const date = new Date(iso)
        return iso.length === 0 || isNaN(date.getTime()) ? "" : date.toLocaleString(Qt.locale(I18n.language), Locale.ShortFormat)
    }

    // Why something was refused, for the reader; "" when there is nothing to say.
    function refusal(reason) {
        const known = ["readOnly", "resolveFirst", "tooLong", "tooLarge", "notStored", "noText", "loading", "saving", "storageError"]
        const quiet = ["busy", "noChange", "nothingToUndo", "nothingToRedo", "nothingSelected", "empty", "notErasing", "none"]
        if (quiet.indexOf(reason) >= 0) return ""
        return I18n.t("comment.refused." + (known.indexOf(reason) >= 0 ? reason : "other"))
    }
}
