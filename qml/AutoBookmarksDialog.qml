import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts

// Auto Create Bookmarks (Foxit: Bookmarks panel → Auto Create Bookmarks, N5.3).
// Foxit asks for a rule for each level. Atlas finds the headings itself, by their type size
// and wording, and shows them: the reader takes levels and titles away, or points out a
// heading on the page, which stays usable behind this window. One Undo takes everything back.
DialogWindow {
    id: dialog
    title: I18n.t("autoBookmarks.title")
    modality: Qt.NonModal

    required property var view          // ReaderViewport
    required property var bookmarks     // BookmarkModel
    property var pageLabel: (page) => String(page)
    signal created(int count)

    property var headings: []           // everything found, up to four levels
    property var checks: []             // parallel to headings
    property var existing: []           // and which are bookmarks already
    property var offLevels: ({})        // levels the reader took away, by number
    property var levelAs: ({})          // the level the reader put another one on, by number
    property var looks: ({})            // the look the reader gave to one, by number
    readonly property int level: levelList.currentItem ? levelList.currentItem.modelData.level : -1 // the one marked in the list
    function asLevel(level) { return levelAs[level] === undefined ? level : levelAs[level] }
    function lookOf(level) { return looks[level] || preferences.bookmarkLook }
    function setLook(change) {
        looks = Object.assign({}, looks, { [level]: Object.assign({}, lookOf(level), change) })
    }
    property var sizes: []              // type sizes the reader pointed out
    property string place: "after"
    property string scannedWith: ""
    property bool scanning: false
    property int pagesDone: 0
    property int pageCount: 0
    property bool truncated: false
    property bool qaCreate: false       // visual QA: create as soon as the scan ends
    function words(typed) { return typed.split(/[,\u060C;\u061B]/).map(word => word.trim()).filter(word => word.length > 0) }

    readonly property var levels: {     // one row for each level found: { level, size, count, sample }
        const out = []
        for (const heading of headings) {
            const row = out[heading.level]
            if (!row) out[heading.level] = { level: heading.level, size: heading.size, count: 1, sample: heading.title }
            else ++row.count
        }
        return out.filter(row => row !== undefined)
    }
    readonly property var range: rangePages.checked ? view.pagesIn(pagesField.text) : []
    readonly property bool rangeWrong: rangePages.checked && range.length === 0
    function inRange(page) { // from 1
        const parity = parityBox.value
        if (parity === "even" && page % 2 === 1 || parity === "odd" && page % 2 === 0) return false
        if (!rangePages.checked) return true
        for (let i = 0; i < range.length; i += 2) if (page >= range[i] && page <= range[i + 1]) return true
        return false
    }
    readonly property var rows: {       // the headings left after every choice: { index, title, level }
        const same = (text) => matchCase.checked ? text : I18n.fold(text)
        const unwanted = words(leaveOut.text).map(same)
        const used = levels.filter(row => !offLevels[row.level]).map(row => asLevel(row.level)) // the steps of the tree, without gaps
        const steps = used.filter((level, i) => used.indexOf(level) === i).sort()
        const out = []
        let last = ""
        for (let i = 0; i < headings.length; ++i) {
            const heading = headings[i]
            if (offLevels[heading.level] || !inRange(heading.page + 1)) continue
            const folded = I18n.fold(heading.title)
            if (unwanted.length > 0 && unwanted.some(word => same(heading.title).includes(word))) continue
            if (noRepeats.checked && folded === last) continue
            last = folded
            out.push({ index: i, title: plain.checked ? heading.plain : heading.title, level: steps.indexOf(asLevel(heading.level)), look: lookOf(heading.level) })
        }
        return out
    }
    readonly property int chosen: rows.filter(row => checks[row.index]).length

    function start() {
        if (visible) { raise(); requestActivate(); return }
        const last = preferences.autoBookmarks
        beginWith.text = last.beginWith
        leaveOut.text = last.leaveOut
        noRepeats.checked = last.noRepeats
        plain.checked = last.plain
        matchCase.checked = last.matchCase
        place = last.before ? "before" : "after"
        allPages.checked = true
        parityBox.value = "all"
        pagesField.text = "1-" + view.pageCount
        offLevels = { 3: true } // three levels, as most tables of contents have
        sizes = []
        levelAs = ({})
        looks = ({})
        open()
        scan()
    }
    function scan() {
        headings = []
        checks = []
        existing = []
        truncated = false
        pagesDone = 0
        pageCount = view.pageCount
        scanning = true
        scannedWith = beginWith.text
        view.scanHeadings(4, words(beginWith.text), sizes, matchCase.checked)
    }
    function addFromPage() {
        const size = view.selectedTypeSize()
        if (!(size > 0)) return
        sizes = sizes.concat([size])
        offLevels = ({}) // the numbers may mean other sizes now
        levelAs = ({})
        looks = ({})
        scan()
    }
    function toggleLevel(level) {
        const next = Object.assign({}, offLevels)
        next[level] = !next[level]
        offLevels = next
    }
    function setAll(value) {
        const next = checks.slice()
        for (const row of rows) next[row.index] = value
        checks = next
    }
    function toggle(index) {
        const next = checks.slice()
        next[index] = !next[index]
        checks = next
    }
    function showHeading(row) { // on the page behind this window
        const heading = headings[row.index]
        view.goToPlace({ page: heading.page, fx: heading.fx, fy: heading.fy })
    }
    function create() {
        const picked = rows.filter(row => checks[row.index]).map(row => AppState.withZoom(Object.assign({}, headings[row.index], { title: row.title, level: row.level, look: row.look }), preferences.bookmarkZoom))
        if (picked.length === 0 || bookmarks.addMany(picked, place) < 0) return
        preferences.autoBookmarks = { beginWith: beginWith.text, leaveOut: leaveOut.text, noRepeats: noRepeats.checked, plain: plain.checked, matchCase: matchCase.checked, before: place === "before" }
        created(picked.length)
        close()
    }

    Connections {
        target: dialog.view
        ignoreUnknownSignals: true
        function onHeadingsProgress(done, count) { dialog.pagesDone = done; dialog.pageCount = count }
        function onHeadingsReady(found, bodySize, truncated) {
            if (!dialog.scanning) return
            // Headings that are already bookmarks start unchecked, so running
            // Auto Create again does not add duplicates.
            dialog.existing = bookmarks ? bookmarks.alreadyBookmarked(found) : found.map(() => false)
            dialog.checks = found.map((heading, i) => dialog.existing[i] !== true)
            dialog.headings = found
            dialog.truncated = truncated
            dialog.scanning = false
            preview.currentIndex = -1
            levelList.currentIndex = dialog.levels.length > 0 ? 0 : -1
            preview.positionViewAtBeginning()
            if (dialog.qaCreate) { dialog.qaCreate = false; dialog.create() }
        }
    }
    onClosed: { scanning = false; if (view) view.cancelHeadingScan(); headings = []; checks = []; existing = [] }

    bodyWidth: 620

    component Name: Label {
        horizontalAlignment: Text.AlignLeft
        color: enabled ? Theme.ink : Theme.muted
    }
    // A framed list of rows with a check box, as in the CSV Summary window of Foxit.
    component Frame: Rectangle {
        Layout.fillWidth: true
        color: Theme.raised
        border.width: 1
        border.color: Theme.line
    }
    component CheckMark: Rectangle {
        property bool on: false
        implicitWidth: 16; implicitHeight: 16
        radius: Theme.radiusSmall
        color: on ? Theme.accent : Theme.raised
        border.width: 1
        border.color: on ? Theme.accent : Theme.controlBorder
        IconImage {
            anchors.centerIn: parent
            visible: parent.on
            source: Theme.icon("checkmark")
            sourceSize.width: 14; sourceSize.height: 14
            color: Theme.accentText
        }
    }
    component CheckRow: ItemDelegate {
        id: line
        property bool on: false
        property int depth: 0
        property string words: ""
        property var look: ({})       // of the bookmark: bold, italic, color
        property string first: ""     // before the words
        property var facts: []        // at the end of the row
        required property int index
        signal ticked()
        onClicked: {
            const view = ListView.view
            view.keyed = false
            view.forceActiveFocus()
            view.currentIndex = index
            if (Math.abs(pressX - mark.mapToItem(line, mark.width / 2, 0).x) < 14) ticked()
        }
        width: ListView.view.width
        height: Math.max(Theme.menuRowMinimum, content.implicitHeight + 4)
        leftPadding: mirrored ? Theme.lg : Theme.sm // clear of the scroll bar
        rightPadding: mirrored ? Theme.sm : Theme.lg
        topPadding: 0
        bottomPadding: 0
        highlighted: ListView.isCurrentItem
        readonly property bool ringed: highlighted && ListView.view.activeFocus && ListView.view.keyed
        Accessible.role: Accessible.CheckBox
        Accessible.checkable: true
        Accessible.checked: on
        Accessible.onToggleAction: ticked()
        background: Rectangle {
            color: line.highlighted ? Theme.selectedRow : line.hovered ? Theme.hover : "transparent"
            border.width: Theme.markWidth(line.ringed, line.highlighted, line.hovered)
            border.color: Theme.markColor(line.ringed)
        }
        contentItem: RowLayout {
            id: content
            spacing: Theme.sm
            Item { visible: line.depth > 0; Layout.preferredWidth: line.depth * 18 - Theme.sm }
            CheckMark { id: mark; on: line.on }
            Label { visible: text.length > 0; text: line.first; color: Theme.ink }
            Text {
                Layout.fillWidth: true
                text: line.words
                textFormat: Text.PlainText
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignLeft
                color: !line.on ? Theme.muted : line.look.color ? Theme.readable(Qt.color(line.look.color), Theme.raised) : Theme.ink
                font.family: I18n.contentFamily(text) || I18n.uiFamily
                font.weight: line.look.bold ? Font.DemiBold : Font.Normal
                font.italic: line.look.italic === true && font.family === I18n.systemFamily // the others have no italic face
                font.pixelSize: line.font.pixelSize
            }
            Repeater {
                model: line.facts
                delegate: Label { required property string modelData; text: modelData; color: Theme.muted }
            }
        }
    }
    component Rows: ListView {
        property bool keyed: false // the ring shows once the keyboard is used here
        anchors.fill: parent
        anchors.margins: 1
        clip: true
        keyNavigationEnabled: true
        activeFocusOnTab: true
        boundsBehavior: Flickable.StopAtBounds
        currentIndex: -1
        ScrollBar.vertical: AtlasScrollBar {}
        Accessible.role: Accessible.List
        onActiveFocusChanged: if (activeFocus && currentIndex < 0 && count > 0) currentIndex = 0
        Keys.onPressed: (event) => { keyed = true; event.accepted = false }
    }

    body: ColumnLayout {
        spacing: Theme.sm
        Accessible.role: Accessible.Dialog
        Accessible.name: dialog.title
        // Enter presses the default button unless another button has focus.
        focus: true
        Keys.onReturnPressed: if (defaultButton.enabled) defaultButton.clicked()
        Keys.onEnterPressed: if (defaultButton.enabled) defaultButton.clicked()

        FieldGroup {
            title: I18n.t("autoBookmarks.levels")
            contentSpacing: Theme.sm
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.sm
                Frame {
                    Layout.preferredHeight: 4 * Theme.menuRowMinimum + 2
                    Rows {
                        id: levelList
                        model: dialog.levels
                        Accessible.name: I18n.t("autoBookmarks.levels")
                        Keys.onSpacePressed: if (currentItem) currentItem.ticked()
                        delegate: CheckRow {
                            required property var modelData
                            on: !dialog.offLevels[modelData.level]
                            first: I18n.t("autoBookmarks.level", dialog.asLevel(modelData.level) + 1)
                            words: modelData.sample
                            look: dialog.lookOf(modelData.level)
                            facts: [I18n.t("autoBookmarks.points", Math.round(modelData.size)), String(modelData.count)]
                            Accessible.name: first + ", " + words
                            Accessible.description: I18n.t("autoBookmarks.found", modelData.count)
                            onTicked: dialog.toggleLevel(modelData.level)
                        }
                    }
                    Label { // while Atlas reads the book, or why the list is empty
                        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.sm }
                        visible: dialog.scanning || dialog.headings.length === 0
                        horizontalAlignment: Text.AlignLeft
                        wrapMode: Text.WordWrap
                        text: dialog.scanning ? I18n.t("autoBookmarks.checking", dialog.pagesDone, dialog.pageCount) : I18n.t("autoBookmarks.none")
                        color: Theme.muted
                    }
                    AtlasProgressBar {
                        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: Theme.sm }
                        visible: dialog.scanning
                        from: 0
                        to: Math.max(1, dialog.pageCount)
                        value: dialog.pagesDone
                        Accessible.name: I18n.t("autoBookmarks.checking", dialog.pagesDone, dialog.pageCount)
                    }
                }
                ColumnLayout {
                    Layout.alignment: Qt.AlignTop
                    Layout.fillWidth: false
                    Layout.preferredWidth: 170
                    spacing: Theme.sm
                    AtlasButton {
                        Layout.fillWidth: true
                        enabled: !dialog.scanning && dialog.view.hasSelection
                        text: I18n.t("autoBookmarks.addSelected")
                        Accessible.description: I18n.t("autoBookmarks.addSelectedHint")
                        onClicked: dialog.addFromPage()
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        horizontalAlignment: Text.AlignLeft
                        wrapMode: Text.WordWrap
                        text: I18n.t("autoBookmarks.addSelectedHint")
                        color: Theme.muted
                    }
                }
            }
            RowLayout { // for the level marked in the list
                Layout.fillWidth: true
                spacing: Theme.sm
                enabled: dialog.level >= 0
                Name { text: I18n.t("autoBookmarks.asLevel") }
                AtlasComboBox {
                    Layout.preferredWidth: 130
                    name: I18n.t("autoBookmarks.asLevel")
                    model: [0, 1, 2, 3].map(level => ({ value: level, label: I18n.t("autoBookmarks.level", level + 1) }))
                    value: dialog.asLevel(Math.max(0, dialog.level))
                    onChosen: (level) => dialog.levelAs = Object.assign({}, dialog.levelAs, { [dialog.level]: level })
                }
                Item { Layout.fillWidth: true }
                OptionButton { single: false; iconName: "text_bold"; text: I18n.t("comment.text.bold"); on: dialog.lookOf(dialog.level).bold; onClicked: dialog.setLook({ bold: !on }) }
                OptionButton { single: false; iconName: "text_italic"; text: I18n.t("comment.text.italic"); on: dialog.lookOf(dialog.level).italic; onClicked: dialog.setLook({ italic: !on }) }
                ColorSwatches {
                    name: I18n.t("comment.color")
                    allowNone: true
                    noneText: I18n.t("bookmarks.noColor")
                    current: dialog.lookOf(dialog.level).color || "transparent"
                    onPicked: (value) => dialog.setLook({ color: value.a > 0 ? String(value) : "" })
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.sm
                Name { text: I18n.t("autoBookmarks.beginWith") }
                AtlasTextField {
                    id: beginWith
                    Layout.fillWidth: true
                    placeholderText: I18n.t("autoBookmarks.wordsHint")
                    Accessible.name: I18n.t("autoBookmarks.beginWith")
                    onEditingFinished: if (dialog.visible && text !== dialog.scannedWith) dialog.scan()
                }
                AtlasCheckBox { id: matchCase; text: I18n.t("find.matchCase"); onToggled: if (beginWith.text.trim().length > 0) dialog.scan() }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.sm
            FieldGroup {
                Layout.fillHeight: true
                Layout.preferredWidth: 1
                title: I18n.t("autoBookmarks.pages")
                contentSpacing: Theme.xs
                ButtonGroup { id: pageChoice }
                AtlasRadioButton { id: allPages; checked: true; ButtonGroup.group: pageChoice; text: I18n.t("autoBookmarks.allPages") }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.sm
                    AtlasRadioButton { id: rangePages; ButtonGroup.group: pageChoice; text: I18n.t("autoBookmarks.pagesFromTo"); onClicked: { pagesField.forceActiveFocus(); pagesField.selectAll() } }
                    AtlasTextField {
                        id: pagesField
                        Layout.fillWidth: true
                        enabled: rangePages.checked
                        wrong: dialog.rangeWrong
                        Accessible.name: I18n.t("autoBookmarks.pages")
                        Accessible.description: I18n.t(dialog.rangeWrong ? "autoBookmarks.pagesWrong" : "autoBookmarks.pagesHint")
                    }
                }
                Label {
                    Layout.fillWidth: true
                    Layout.leftMargin: 24 // the right side in Arabic and Urdu
                    horizontalAlignment: Text.AlignLeft
                    wrapMode: Text.WordWrap
                    text: I18n.t(dialog.rangeWrong ? "autoBookmarks.pagesWrong" : "autoBookmarks.pagesHint")
                    color: dialog.rangeWrong ? Theme.danger : Theme.muted
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.sm
                    Name { text: I18n.t("autoBookmarks.applyTo") }
                    AtlasComboBox {
                        id: parityBox
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        name: I18n.t("autoBookmarks.applyTo")
                        model: ["all", "even", "odd"].map(kind => ({ value: kind, label: I18n.t("autoBookmarks.applyTo." + kind) }))
                        value: "all"
                        onChosen: (kind) => value = kind
                    }
                }
                Item { Layout.fillHeight: true }
            }
            FieldGroup {
                Layout.fillHeight: true
                Layout.preferredWidth: 1
                title: I18n.t("autoBookmarks.options")
                contentSpacing: Theme.xs
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.sm
                    Name { text: I18n.t("autoBookmarks.place") }
                    AtlasComboBox {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        name: I18n.t("autoBookmarks.place")
                        model: ["after", "before", "replace"].map(kind => ({ value: kind, label: I18n.t("autoBookmarks.place." + kind) }))
                        value: dialog.place
                        onChosen: (kind) => dialog.place = kind
                    }
                }
                AtlasCheckBox { id: noRepeats; Layout.fillWidth: true; text: I18n.t("autoBookmarks.noRepeats") }
                AtlasCheckBox { id: plain; Layout.fillWidth: true; text: I18n.t("autoBookmarks.plain") }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.sm
                    Name { text: I18n.t("autoBookmarks.leaveOut") }
                    AtlasTextField {
                        id: leaveOut
                        Layout.fillWidth: true
                        placeholderText: I18n.t("autoBookmarks.wordsHint")
                        Accessible.name: I18n.t("autoBookmarks.leaveOut")
                    }
                }
                Item { Layout.fillHeight: true }
            }
        }
        FieldGroup {
            title: I18n.t("autoBookmarks.preview")
            contentSpacing: Theme.xs
            RowLayout {
                Layout.fillWidth: true
                AtlasCheckBox {
                    enabled: dialog.rows.length > 0
                    text: I18n.t("autoBookmarks.selectAll")
                    checked: dialog.rows.length > 0 && dialog.chosen === dialog.rows.length
                    onClicked: { dialog.setAll(dialog.chosen !== dialog.rows.length); checked = Qt.binding(() => dialog.rows.length > 0 && dialog.chosen === dialog.rows.length) }
                }
                Item { Layout.fillWidth: true }
                Name { text: I18n.t("autoBookmarks.chosen", dialog.chosen, dialog.rows.length); color: Theme.muted }
            }
            Frame {
                Layout.preferredHeight: Math.max(130, Math.min(210, dialog.maximumContentHeight - 470))
                Rows {
                    id: preview
                    model: dialog.rows
                    Accessible.name: I18n.t("autoBookmarks.preview")
                    Keys.onSpacePressed: if (currentIndex >= 0) dialog.toggle(dialog.rows[currentIndex].index)
                    onCurrentIndexChanged: if (activeFocus && currentIndex >= 0 && currentIndex < count) dialog.showHeading(dialog.rows[currentIndex])
                    delegate: CheckRow {
                        required property var modelData
                        readonly property bool known: dialog.existing[modelData.index] === true
                        readonly property string page: dialog.pageLabel(dialog.headings[modelData.index]?.page + 1)
                        on: dialog.checks[modelData.index] === true
                        depth: modelData.level
                        words: modelData.title
                        facts: known ? [I18n.t("autoBookmarks.already"), page] : [page]
                        Accessible.name: words
                        Accessible.description: I18n.t("autoBookmarks.rowA11y", depth + 1, page) + (known ? ", " + I18n.t("autoBookmarks.already") : "")
                        onTicked: dialog.toggle(modelData.index)
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                visible: text.length > 0
                horizontalAlignment: Text.AlignLeft
                wrapMode: Text.WordWrap
                text: dialog.place === "replace" ? I18n.t("autoBookmarks.replaceNote") : dialog.truncated ? I18n.t("autoBookmarks.truncated") : ""
                color: Theme.muted
            }
        }
    }
    actions: RowLayout {
        spacing: Theme.sm
        Item { Layout.fillWidth: true }
        AtlasButton {
            id: defaultButton
            kind: "primary"
            enabled: !dialog.scanning && !dialog.rangeWrong && dialog.chosen > 0
            text: I18n.t("prefs.ok")
            onClicked: dialog.create()
        }
        AtlasButton { text: I18n.t("prefs.cancel"); onClicked: dialog.close() }
    }
}
