# Atlas Reader: Design System, Accessibility and Arabic/RTL

This is the design contract. A user-facing change is done only when it meets this document in its **rendered** form, in **English, Arabic and Urdu**.

**Foxit workspace, Atlas colours (owner decision 2026-11-01, [ADR-0007](decisions/ADR-0007-foxit-workspace-parity.md)).** The workspace reproduces Foxit PDF Editor's layout, measurements, command placement and shortcuts, measured in [FOXIT_PARITY.md](FOXIT_PARITY.md). Icons are Fluent UI System Icons (MIT) at Foxit's sizes; colours, wording and name are Atlas's. Nothing is extracted from Foxit's program files.

## 1. Character

**A mature desktop PDF workspace with a quiet study-room palette.** Atlas should feel like the tool its users already trust (Foxit's ribbon workspace: same places, sizes and keys) while its colours, type and states stay calm, warm and precise. It is not a decorative consumer reader or a generic "AI app".

Atlas looks **designed** when it has:

- Foxit's neutral surface family and one accent (DerekSol red by default, Atlas Blue in Skins), used sparingly;
- hierarchy built from type size, weight and space, not from boxes and color;
- everything aligned to a 4 px grid, with generous space in the Library and calm density in reader panels;
- borders before shadows; a single soft shadow only for the page and floating surfaces;
- real empty, loading and error states written in plain reader language;
- the book page as the visual hero, with interface chrome receding while you read.

Atlas never has: invented layouts where Foxit already has a familiar one, dashboards of equal cards, decorative gradients, glow, inflated headings, novelty icons, filler copy, large square grey defaults, or engineering jargon in labels.

The application mark in `assets/branding` is used for app and package identity only. Its illustrative style is not a license to decorate the working interface.

## 2. Principles

1. **Content first.** The page dominates; chrome collapses when not needed.
2. **One obvious primary action per state.** Advanced tools are discoverable, never crowding.
3. **Fast first interaction.** Show cached state instantly; the layout stays stable while loading.
4. **Keyboard parity.** Everything the pointer can do, the keyboard can do.
5. **Honest states.** Say what happened and what is safe to do next.
6. **Arabic is native.** RTL is a real layout mode, not a translated LTR screen.
7. **Undo over confirm.** Confirm only destructive or irreversible actions.
8. **Polish never hides problems.** A beautiful screen with a broken state fails review.

## 3. Structure

The full measured layout is in [FOXIT_PARITY.md §1](FOXIT_PARITY.md#1-window-anatomy-measured). Mirrored completely in Arabic and Urdu.

```text
┌ title bar 48: mark │ QAT: Open · Touch ▾ │ file name ………………… (search, N5) │ ─ □ ✕ ┐
├ ribbon tabs 28: File  Home  View  Accessibility  Help   (+ Comment N6 …)       ┤
├ ribbon 72: [Hand] │ [Zoom▾][Page Fit▾][Rotate View▾] │ …                    ⌃ ┤
├ 7 px                                                                          ┤
├ tabs 28: [Library][book A.pdf ✕][book B.pdf]   (124 px each)                ▾ ┤
│rail│ panel (F4)│                                                          │sb│
│ 40 │           │                  page canvas                             │  │
├────┴───────────┴ status 32: « ‹ [ 12 / 340 ] › »  ……  layouts − ━●━ + 125% ⛶ ┤
```

- **Title bar (custom; `WindowFrame` keeps the shadow, round corners, movement, snap layouts and window menu of Windows):** app mark; Quick Access Toolbar (Open, Save, Undo, Redo, Mouse/Touch mode; Print from N7; customize from N7); file name; Command Center magnifier (Alt+Q) that opens into a search field with commands, books and bookmarks; the language button (English, العربية, اردو); minimize, maximize, close. Colourful skin tints it with the theme colour; Classic keeps it neutral.
- **Ribbon:** *File* opens the File page (backstage). Task tabs follow Foxit's order and appear only with working commands: **Home · View · Accessibility · Help** in N4.3, **Comment** in N6, others after 2.0. Commands are grouped with 1 px separators; large buttons (24 px icon over a 12 px label, ▾ for menus) and small buttons (16 px icon, 2–3 per column). Ctrl+F11 or the ⌃ button collapses the ribbon to its tab row; clicking a tab then shows it as a temporary overlay.
- **Document tabs:** the **Library** is the first, pinned tab (Foxit's *Start* tab). Book tabs are 124 px wide, up to 360 px while there is room for the name, filename-first with ellipsis, close ✕ on the active or hovered tab, Ctrl+Tab cycling, middle-click closes, overflow ▾ lists all tabs.
- **Navigation rail:** 40 px, icon buttons for panels (Bookmarks = document outline and Pages, done in N4; editable Atlas bookmarks N5, Comments N6; Search opens on the right); a panel opens beside the rail, resizable (200–480 px), F4 toggles; icons appear only when their panel works.
- **Status bar:** « ‹ page box "n / total" › » on the leading side; page-display buttons, zoom −, slider, +, a zoom box (a percentage can be typed, its arrow opens the list) and Full screen on the trailing side. View → View Setting can show, auto-hide or hide it.
- **File page:** left list (Open, Close, Close All, Skins, Preferences, About, Exit; Save/Print/Properties as their stages land); Open shows *Recent Documents* (from the Library's history) and *Computer* (file dialog).
- **Preferences (Ctrl+K):** window with a search box over a category list (General, Languages, Skins, Page Display, Accessibility in N4.3; more per stage) and OK / Cancel.
- **Read mode (Ctrl+H):** the title bar, the row of ribbon tabs and the document tabs stay, as in Foxit; the ribbon's commands, rail, panels and status bar go. A ribbon tab opens its commands over the page until one is used or the page is clicked. A floating mini bar appears on mouse movement or focus. **Full screen (F11):** the page fills the screen; Esc exits.

## 4. Tokens

All values live in one QML singleton, `Theme`. Screens never contain literal colors, font sizes, radii or durations. The starting palette is the one already shipped in N3/N4.1, now formalized. Contrast ratios below are measured against WCAG 2.2.

### 4.1 Color

**Neutral colours are Foxit's measured skin roles** (from the owner's Foxit UI reference package, `skins/Color/Light` and `skins/Ribbon/Black`, values only; see [FOXIT_PARITY §2](FOXIT_PARITY.md#2-skins)). **The accent comes from the Atlas logo** ([FOXIT_PARITY §2.1](FOXIT_PARITY.md#21-atlas-colours-from-the-logo)): `accent` Atlas Blue `#0b4fae` (dark mode: Sky `#6cc4ff`), `accentSoft` `#e3f1fb` (dark `#123a66`), decorative `highlight` cyan `#00a0f8`. **DerekSol skin (default since 2026-12-10, owner request):** the publisher's scheme from dereksol.com: title bar near-black `#0b1014` with white text, accent red `#de1d2e` (4.8:1 on white; dark mode `#ff6470`, 5:1 or more on the dark surfaces), `accentSoft` `#fde8ea` (dark `#3d1a20`); in dark mode the neutrals turn to DerekSol's blue-blacks and greys (`#0b1014`, `#141b21`, `#212a31`, muted `#a7afb4`, borders `#6f787e`). Errors keep their own red with an icon and text, never colour alone. Saved as `skinColor` (0 = DerekSol); a beta.3 `themeColor` is moved up by one so it keeps its colour. Other colourful title bars: Atlas Blue `#0b3d91`, Midnight `#0a2f6e`, Sky `#0b4fae`, Teal `#155e75`, Plum `#6b3a6b`, Graphite `#3c4148`, each with white text at ≥ 7:1.

| Token | Light | Dark | Foxit role |
|---|---|---|---|
| `canvas` / `readerBackdrop` | `#f0f1f5` | `#242424` | Content background |
| `panel` / `chrome` | `#fbfbfd` | `#333333` | Top bar, ribbon, panels, status bar |
| `raised` | `#ffffff` | `#333333` | Buttons, inputs, cards, active document tab |
| `rail` | `#f5f6fa` | `#424242` | Navigation rail, File page list |
| `docTab` | `#f0f1f5` | `#424242` | Inactive document tab |
| `hover` / `pressed` | `#d8dbe5` / `#e6e9f0` | `#515151` / `#424242` | Hover / active (selected tool) |
| `spacing` | `#e6e9f0` | `#242424` | Ribbon and menu separators |
| `line` / `chromeLine` | `#d8dbe5` / `#c7ccd9` | `#242424` / `#131313` | Tab borders / frame borders |
| `ink` / `inkStrong` / `muted` | `#131313` / `#333333` / `#515151` | `#e3e3e3` / `#f7f7f7` / `#bdbdbd` | Primary, title, introductory text |
| `controlBorder` / `buttonBorder` | `#9197a8` / `#bcc1d1` | `#7a7a7a` / `#999999` | Inputs, check, radio / buttons |

The table below is the earlier warm palette, kept for history; the values above supersede it.

| Token | Light | Dark | Use | Contrast |
|---|---|---|---|---|
| `canvas` | `#f5f3ed` | `#17191d` | App background | none |
| `panel` | `#fffdf8` | `#20242a` | Sidebars, sheets | none |
| `raised` | `#ffffff` | `#292e36` | Cards, menus, fields | none |
| `ink` | `#20231f` | `#f4f2eb` | Primary text | 14.3 / 15.7 on canvas |
| `muted` | `#667064` | `#aeb5bf` | Secondary text | 4.65 / 8.5 on canvas (AA) |
| `line` | `#d9ddd4` | `#3a414b` | Decorative dividers only | 1.2 / 1.7 (not for controls) |
| `controlBorder` | `#7d867a` | `#757e8a` | Field and control outlines | ≥ 3.4 / 3.8 (WCAG 1.4.11) |
| `accent` | `#28633a` | `#9fc8a7` | Primary action, selection | 6.45 / 9.5 on canvas |
| `accentText` | `#ffffff` | `#17191d` | Text on accent | 7.2 / 9.5 |
| `selectedRow` | `accentSoft`; the gray of `pressed` in the red skin | same | A selected row. The focus ring comes only with the keyboard |
| `accentSoft` | `#e3f0e5` | `#243d2c` | Selected rows, info banners | accent text 6.1 / 6.4 |
| `danger` / `dangerSoft` | `#7a201c` / `#fff0ee` | `#ffd7d3` / `#4a2525` | Errors | 9.2 / 10.1 |
| `warning` | `#87550b` | `#efc27e` | Caution text and icons | 6.3 / 8.3 |
| `readerBackdrop` | `#e9e6de` | `#0f1113` | Around pages | none |
| `focusRing` | = `ink` | = `ink` | 2 px ring, only while the keyboard is moving the focus. Black or white as in Windows; never the accent, which read as an error in the red skin. A field with a caret keeps a 1 px line | ≥ 3:1 |

The storage states (Embedded, Local only, Pending, Conflict, Signed, Read-only, Offline, Locked) each get **an icon plus text**. Color only supports them.

**High contrast:** when Windows contrast themes are active, use system colors (`palette`) for every token and drop shadows and soft fills. A line then says what a fill said: 1 px under the mouse, 2 px for what is chosen (`Theme.markWidth`). System theme beats the brand palette.

**Reading themes (N4.5):** Paper (default), Sepia, Dark and an optional *Invert page colors* that changes rendering only and never the PDF. UI theme and page theme are set separately.

### 4.2 Typography

| Role | Size / line height | Weight | Notes |
|---|---|---|---|
| `display` | 28 / 36 | Semibold | Library title only |
| `title` | 20 / 28 | Semibold | Sheet and dialog titles |
| `heading` | 16 / 24 | Semibold | Section headings |
| `body` | 14 / 21 | Regular | Default UI text |
| `bodyStrong` | 14 / 21 | Semibold | Names in lists |
| `caption` | 12 / 18 | Regular | Metadata, hints (never smaller) |
| `label` | 12 / 16 | Semibold | Small caps-free section labels |

- **Latin UI:** the Windows application system font, explicitly selected rather than an empty font family. Verify the actual family in the running build; do not assume Segoe UI Variable is installed or selected.
- **Arabic and Urdu, interface and content:** one font, as Foxit draws them: the Windows interface font (Segoe UI) when it has every Arabic-script character the interface uses, otherwise the bundled **Atlas Sans Arabic** (Noto Sans Arabic with Latin from Noto Sans, OFL, line height 1.45 em) ([ADR-0013](decisions/ADR-0013-one-arabic-script-font.md)). Same size as English, with either font. No Nastaliq in the interface: it needs twice the line height and broke ribbon labels, rows and buttons. Check joining, marks, final heh (ہ) and small menu labels in the running build.
- **User content:** script detection is a heuristic, not a language detector. Arabic and Urdu share letters; text without Urdu-specific letters can use the Arabic family. Include these ambiguous names in review and do not claim automatic language detection is perfect.
- **PDF pages:** retain the document's own fonts and layout through the PDF renderer. Interface font choices must not replace fonts inside a PDF.
- **Other scripts:** use system fallback; verify the intended test corpus. Font fallback is not a guarantee that every possible character exists on every PC.
- **No lookups outside the font at startup (Windows):** Qt reads every installed font family the first time a text needs a character its font lacks or a weight its family lacks; with thousands of fonts installed that takes seconds. So: interface text uses only Regular (400) and Semibold (600), never bold or italic on the bundled fonts; every character of an interface string must be in the font that draws it (`tools/fonts/check-ui-coverage.py`); symbols the system font lacks are drawn (`MenuCaret.qml`), not typed; direction marks are U+202A–U+202C, which every interface font has. User content (book titles, file names, bookmarks) can contain any character, so it is shown through `I18n.content()` / `I18n.contentIn()`: after the first frame the remaining families are read in idle slices of about 2 ms, and until that is done user content is drawn without the characters its font lacks (another script, emoji); they appear as soon as the read has finished, usually well under a second later (`src/app/fonts/InterfaceFonts.h`). `tools/perf/measure-startup.ps1` checks this on a library with Chinese, emoji and direction marks in its names.
- **Arabic rules:** line height +15–20% (body 14/24); no letter-spacing ever (it breaks joining); no faux italics; avoid semibold below 13 px; keep diacritics clear of underlines and focus rings.
- Numbers in page labels and counts use tabular figures where available.

### 4.3 Space, shape, depth, motion

- **Spacing (4 px grid):** `xs 4 · sm 8 · md 12 · lg 16 · xl 24 · xxl 32 · xxxl 48`.
- **Radii**, measured in Foxit on 22 December 2026: `small 2` (ribbon tools, fields, rows, chips, badges) · `control 4` (buttons, menus, cards on the page) · `surface 8` (dialogs, as Windows 11). All four corners, also when a menu hangs under a button. The page itself has a 0–2 px radius.
- **Depth:** level 0 is flat with `line`; level 1 (menus, popovers) uses a border and a 0 2 8 shadow at 16% black (40% in the dark theme, none in high contrast); the page uses a 0 1 3 shadow at 15% black. No other shadows.
- **Sizes (Foxit-measured):** title bar 48, ribbon tab row 28, ribbon command area 72, document tab bar 28 (tabs 124 wide), rail 40, status bar 32; large ribbon button min 42 wide with a 24 px icon, small ribbon button 24 × 24 with a 16 px icon, Quick Access buttons 32 wide with 16 px icons. Minimum pointer target 24 px (WCAG 2.2); Touch mode adds 8 px to every target and bar. Library controls 32 px high.
- **Motion:** `fast 120 ms` (hover, press), `normal 180 ms` (panels, menus), `slow 240 ms` (sheets). Ease-out to enter, ease-in to exit; always interruptible. With reduced motion, durations are 0 and nothing scales or slides. Large page surfaces never animate in a way that costs frame time.

## 5. Components

Each component ships with default, hover, pressed, focused, disabled and (where relevant) selected, error and loading states, in both directions and themes.

| Component | Variants and rules |
|---|---|
| `AtlasButton` | Primary (accent fill), Secondary (border), Quiet (text), Danger. One primary per view. |
| `AtlasIconButton` | Always has a tooltip and an accessible name; 32 px target. |
| A button or menu row that shows a state | `choice: true` and `on:` bound to the state. Never Qt's `checked`: a click changes that by itself and the mark goes out. |
| Buttons of the title bar, ribbon, panels and status bar | A click leaves the keyboard on the page (`Qt.TabFocus`). Tab still reaches them; Enter and Space press them. |
| `RibbonButton`, `RibbonSmallButton` | Every one has a `help` sentence, shown in the `HelpCard` and read by screen readers. `split` gives the picture its own command. |
| `HelpCard` | One for a whole bar. Name, shortcut and one sentence saying what the command does, never the name again. Opens after 600 ms, at once when the mouse goes along the bar, closes on a press. |
| `AtlasTextField` | Label above, never placeholder-as-label; `controlBorder`; inline error with icon and text. |
| `DocumentTabBar` | Filename-first titles with ellipsis in the middle; close button inside the tab; `Ctrl+Tab` order; selected tab kept visible. |
| `PanelSplitter` | The edge of a side panel: drag, arrow keys, double-click to hide the panel. The width is remembered. The small arrow in its middle hides the panel, and brings it back while it is hidden. |
| Side panels in a narrow window (under 900 px) | One at a time. Search or Format takes the place of the open panel, which comes back when they close. |
| `ReadingRuler` | A clear strip about three lines high under the pointer, with `readingShade` above and below. Off until it is turned on under Accessibility. |
| `AtlasToolButton` | The small icon button of panels, bars and tabs: 26 px, 40 px in touch mode. |
| `BookmarksPanel` | The tree: arrow-key semantics, type-ahead, RTL indentation, accessible expanded/selected states. |
| `PanelNotice`, `PageBanner` | A notice in a side panel, and one across the top of the page: icon, one sentence, at most two buttons. |
| `PanelTitle` | The name of a side panel, the same in every panel. |
| An empty list | One explanation + one primary action (for example, *No books yet → Add Folder*). |
| `DialogWindow` | A form in a window of its own. The main button comes first, then other choices, Cancel last, as in Windows and Foxit. See §5.1 for its measures. |
| `MessageWindow` | A question or warning: sign at the start, one plain sentence, the detail in gray, and a filled main button. |
| `FieldGroup` | Settings that belong together: a thin frame with its name in the line. |
| `Badge` in `LibraryView` | Why a book cannot be opened: icon + text. |
| `AtlasSpinner` | Inline and calm; appears only after 400 ms of work. |
| Message (`ReaderDialogs`) | One at a time, wraps, at most 520 px wide, announced to Narrator without moving the focus. A result closes itself after about the time it takes to read. A problem has a warning icon and stays until it is closed (button or Esc). A command that had nothing to do ("Already at the top.") is not a problem: it goes by itself. |
| `AtlasScrollBar`, `AtlasScrollView` | Always seen when there is more to see: 5 px thumb, 8 px under the mouse, 16 px in touch mode, never shorter than 28 px. Thumb `controlBorder`, at least 3:1. |
| `AtlasMenu` | Never taller than the window. When it has to scroll, the bar has its own place beside the shortcut keys. |
| Anything that cannot be used now | Drawn at `Theme.greyed`: 38%, and 66% in the contrast themes, where it must still be readable. |
| `TipSurface` | The paper of everything that floats. `edge` border and a shadow, so a dialog has an edge in the dark theme. |

### 5.1 Window types (owner directive, 2026-12-10)

Choose the container before building a feature; they are not interchangeable. Follow what Foxit does for the same feature.

| Use | When | Examples |
|---|---|---|
| **Main window** | The document and the tools that act on it | Reader, ribbon, panels, status bar |
| **Owned modal window** (separate OS window, system title bar, moves; [`DialogWindow`](../qml/DialogWindow.qml) sizes itself to its content) | A task with settings, a choice to confirm, or information the reader reads and closes | Preferences, About, welcome, Check for Updates, Save to PDF, Export, Import, Zoom To, Word Count, link confirmation |
| **Owned window that does not block** | A task for which the reader needs the page at the same time | Auto Create Bookmarks: a heading is selected on the page while the window stays open |
| **Popup inside the window** | A short decision tied to the spot on screen; closes with Esc, outside click only when nothing is lost | Rename, notices |
| **Panel** (docked, resizable, remembers width) | Navigation or a list the reader keeps open | Bookmarks, Pages, Search |
| **Menu / context menu** | Commands, no state of their own. **Right-click:** only what can be done to the thing clicked; the rest is left out, not greyed. **Drop-down from a button:** always the same rows; what cannot run now is grey. Rows carry the icon the command has on the ribbon and its keys at the far edge; a check mark takes the icon's place on a tinted square; separators start at the words and appear only between groups that have rows. Rarely used families go in a submenu | [`AtlasMenu`](../qml/AtlasMenu.qml), [`AtlasTextMenu`](../qml/AtlasTextMenu.qml) for every field that can be typed in |
| **Inline banner or toast** | Results and states | Saved, read-only, protected |

While such a window is open, the shortcuts of the main window rest: every `Shortcut` asks `atlasAccessibility.keyboardWindow` whether its own window has the keyboard. `check-qml-rules.py` checks this.

**Measures of every window**, taken from Foxit on 22 December 2026. The title bar carries the name and the content does not repeat it. Text is 12 px, 13 px in Arabic and Urdu, with no larger headings. Buttons, fields and lists are 26 px high (40 px in touch mode), buttons at least 86 px wide and without icons. The main button is outlined in a form and filled in a message. No tinted cards. Lists have a frame and rows of the same height as menu rows.

Settings windows stage their changes: nothing takes effect until **OK** or **Apply**; **Cancel**, Esc and the close button drop unapplied changes; **Apply** is enabled only when something changed. Buttons inside a settings page that act at once (Clear History, Check for Updates, Set as Default) are actions and look like buttons. Settings that belong together stand in a thin frame with its name in the line ([`FieldGroup`](../qml/FieldGroup.qml)), as in Foxit. Wording comes from [TERMINOLOGY.md](TERMINOLOGY.md).

**Trees with content in any script:** the tree's structure (indent, arrows, icons) follows the interface direction; each title reads in its own direction and sits at the structure's start edge, next to its arrow. Arrows are chosen per direction, never mirrored from the text. As in Foxit, every title starts beside its own icon whatever its script. The chosen bookmark keeps its fill while the page is read; the place of the reader is a strip at the edge and an icon in the accent colour. Titles use the same font and size for every script, as Foxit (`I18n.listFamily`); every row has the same height whatever its script (26 px at the default 14 px text). The bookmark tree's text size follows the user (A+ / A- buttons, Ctrl+wheel, touchpad pinch; 10 to 32 px, saved), and rows grow with it.

## 6. Words and states

Write the way a helpful librarian speaks: short, specific and calm. Never "Error 32" or a bare "Save failed" when Atlas knows the cause.

> **This PDF is read-only. Your bookmark is saved in Atlas.** You can add it to the PDF later, or save a copy now.

- **Loading:** show results as they arrive; never block on 100%.
- **Empty:** one sentence and one action.
- **Restricted or error:** keep everything that still works usable. A read-only PDF is not a broken book.
- **Recovery choices**, only those that are safe: *Retry · Keep in Atlas · Save a copy · Locate file · Export changes · Discard changes*.
- Preview is required before: destructive import or replace, reconciliation conflicts, ambiguous restore or migration matches, writing metadata into a PDF, and working-copy decisions on signed files.
- Password prompts distinguish *open the document* from *allow changes*.

## 7. Keyboard

Foxit's default keys for every command Atlas has ([FOXIT_PARITY §4](FOXIT_PARITY.md#4-keyboard)), so muscle memory carries over.

| Action | Keys |
|---|---|
| Open PDF | `Ctrl+O` (in the Library, *Add Folder* is on its button and `Ctrl+Shift+O`) |
| Close tab / all tabs / exit | `Ctrl+W` or `Ctrl+F4` / `Ctrl+Shift+W` / `Ctrl+Q` |
| Preferences | `Ctrl+K` |
| Collapse or pin the ribbon | `Ctrl+F11` |
| Keyboard to the ribbon / to the page | `F10` / `F5` (in the Library `F5` scans the folders again) |
| Next / previous tab | `Ctrl+Tab` / `Ctrl+Shift+Tab` in the order of last use, `Ctrl+Shift+Page Down` / `Page Up` in the order shown (the Library is one of them) |
| Next / previous part of the window | `F6` / `Shift+F6`: title bar, ribbon, tabs, side panel, page |
| Along the ribbon | `←` / `→` between tabs and between buttons, once the keyboard is in it. For `Tab` the tabs are one stop and the buttons another |
| Side panel width | `←` / `→` on its edge |
| Title-bar search / Command Center | `Alt+Q` (N5.3: ↑/↓ choose, Enter runs, Esc closes) |
| Find in the Library | `Ctrl+F` |
| Find in document / next / previous | `Ctrl+F` / `F3` / `Shift+F3`; Search panel `Ctrl+Shift+F` |
| Go to page | `Ctrl+G` (focuses the page box) |
| Next / previous page | `Ctrl+Page Down` / `Ctrl+Page Up`, also `→` `←` when the page fits |
| First / last page | `Ctrl+Home` / `Ctrl+End` |
| Scroll a screen | `Page Down`/`Space`, `Page Up`/`Shift+Space` |
| Zoom in / out | `Ctrl++` (`Ctrl+=`) / `Ctrl+-`, `Ctrl+wheel` at the pointer |
| Actual size / Fit width / Fit page | `Ctrl+1` / `Ctrl+2` / `Ctrl+0` |
| Rotate view clockwise / counter-clockwise | `Ctrl+Shift++` / `Ctrl+Shift+-` |
| Show/hide navigation panel / Search or Format | `F4` / `Shift+F4` |
| Next / previous comment | `F8` / `Shift+F8` |
| Text cursor on the page | `F7` |
| Open the last closed tab again | `Ctrl+Shift+T` |
| All shortcuts | `F1` |
| Read mode / Full screen | `Ctrl+H` / `F11` (`Esc` exits either) |
| Back / Forward (history) | `Alt+←` / `Alt+→` (temporal, not mirrored in RTL) |
| Links on the page | `Tab` / `Shift+Tab` through the links in view, `Enter` follows, Menu key for more |
| Add bookmark | `Ctrl+B` (N5.3: opens the Bookmarks panel and names the new bookmark at once) |
| Move bookmark / nest under the one above / move out | `Alt+Shift+↑` `Alt+Shift+↓` / `Alt+Shift+→` / `Alt+Shift+←` (Bookmarks panel, the keys of Word's outline; nest/move-out mirrored in RTL). `Alt+←` alone is always Back |
| Save bookmarks into the PDF | `Ctrl+S` (N5.4; first save of a book shows what will change) |
| Save As | `Ctrl+Shift+S` (a new PDF takes the place of the open book; also for read-only, in-use, signed or certified books) |
| Print | `Ctrl+P` (N7) |
| Undo / redo | `Ctrl+Z` / `Ctrl+Y` or `Ctrl+Shift+Z` (N5.3: bookmark edits in the open book; text fields keep their own) |
| Rename / delete / activate | `F2` / `Delete` / `Enter` |
| Context menu | `Shift+F10` or the Menu key, on the page, tabs, books, recent files, bookmarks and comments |
| Pointer of the Hand | An open hand. Over words it becomes an I after a rest of 250 ms, and only then does a drag choose them; a quick pull always moves the page |
| Pointer of Select Text | An arrow; an I only over words. A click beside the words or on a comment lets go of the selection, and a drag from there draws a box |
| Pointer over a comment | An arrow. The four-way arrow only over a chosen comment that can move |
| Pointer of a tool that marks words | An I with the tool's icon beside it. Pencil, highlighter pen and eraser show their size; shapes and notes a cross |
| Stop, let go, put the tool away | `Esc` ends what is going on; otherwise it clears the selection and returns to the Hand in one press; the next press leaves Read mode or Full screen |

Shortcuts appear in tooltips and menus, and their labels are localized; the keys themselves are the same in every language. Trees use standard arrow semantics (mirrored in RTL).

## 8. Accessibility contract

Every interactive element has an accessible **role, name and state**; a logical focus order; a visible focus ring; keyboard activation; and no pointer-only action. In addition:

- The reader canvas exposes page, position, zoom and actions, and the current page's text (N4.5); image-only books say they have no text. Tagged reading order and the untagged-document prompt arrive in N10.
- Announce, without stealing focus: save results, local-only fallback, search result counts, page jumps, import/export completion, and offline/reconnected states.
- UI text scaling and PDF zoom are independent.
- Text wraps instead of clipping at 200%; check 125% and 150% as well.
- Never use color alone; honor reduced motion; support Windows contrast themes.
- **Reading colours** (Foxit's "replace document colours" concept, rendering only, never written to the PDF): Paper (default), Sepia, Green, Night, High Contrast (white on black, or black on white), Invert Colors, and a page and text colour of the reader's own. Pages can take the colours of a Windows contrast theme. The list is `Theme.pageColors`.
- **Touch mode:** one switch enlarges every target to 40 px and spacing to match.
- **Caret browsing and system selection colour** options for keyboard and magnifier users (N7).
- Tools: Accessibility Insights for diagnostics. **Narrator by hand is still required**, because automated checks don't prove a usable flow.

## 9. Languages: English, Arabic, Urdu and any-script content

- **Interface languages in 2.0: English (default), Arabic, Urdu.** Switched live from the title bar, remembered between runs, overridable with `--language en|ar|ur`. Every string exists in all three; no screen ships with an English leftover in Arabic or Urdu.
- Translations are written for meaning and tone, not word-for-word: short, polite, plain reader language. Arabic uses Modern Standard Arabic; Urdu uses everyday standard Urdu with common technical loanwords where Urdu readers expect them (for example پی ڈی ایف).
- Arabic and Urdu mirror the structure with `LayoutMirroring.enabled` and `childrenInherit` at the window root.
- **User content is any language.** Every input accepts any script via Windows keyboards/IMEs; text direction of each field follows its content (first strong character), not the UI language.
- User content is never force-reversed. Filenames, paths and mixed segments get bidi isolation.
- Directional icons (back, forward, next page in an LTR book) mirror with UI direction. Universal icons (search, close, play) do not. The ones that turn round are listed once, in `Theme.turningIcons`. Page progression follows the **book's** reading direction, not the UI language.
- Tree indentation, breadcrumbs and chevrons read naturally in RTL.
- Arabic, English, Urdu, punctuation, brackets, Arabic-Indic and Western digits, and diacritics are always tested together.
- Search normalization (alef forms, taa marbuta, diacritics, tatweel) is a documented policy. Stored text is never altered to make search easier.

## 10. Design review

Before a UI change is called done, the author captures and inspects screenshots for:

| Axis | Values |
|---|---|
| Language | English, Arabic, Urdu |
| Theme | Light, Dark (+ Windows high contrast at N4.5, N9) |
| Scale | 100%, 200% |
| Width | Wide (≥ 1280), narrow (≈ 760) |
| State | Populated, empty, loading, error/restricted, long names |

Then answer every question:

1. Is the primary task obvious within two seconds?
2. Is the page still the dominant surface?
3. Are alignment, spacing and type on the token scale, with no stray values?
4. Can it be completed by keyboard alone, with focus always visible?
5. Does Narrator announce useful names, roles and states?
6. Is it correct and comfortable in Arabic?
7. Does it fit at 200% without clipping?
8. Are local, portable and error states understandable, and is every error recoverable?
9. Is advanced functionality hidden until needed, not removed?
10. Does it add any synchronous work or frame instability?
11. Would an experienced product designer call it finished: calm, consistent, nothing generic?

Screenshots and answers go into the stage evidence ledger. Raw screenshots stay in ignored `artifacts/`.

## 11. Implementation in Qt Quick

- `qml/Theme.qml` (`pragma Singleton`) holds every token in §4 and switches on dark mode, Windows contrast and touch mode.
- `qml/I18n.qml` (`pragma Singleton`) exposes `language`, `rtl`, `t(key, args…)` and font families per language; strings live in `qml/i18n/Strings.js` as one table per language. Bindings that call `I18n.t()` re-evaluate when the language changes, so switching is instant with no restart ([ADR-0006](decisions/ADR-0006-interface-languages.md)). `tools/i18n/check-strings.py` (CI) fails if any key is missing, empty or has mismatched `%1` placeholders in any language.
- Fonts: Atlas Sans Arabic ships in `assets/fonts/` (OFL; built from pinned Noto sources by `tools/fonts/build-ui-fonts.py`) and are registered at startup.
- Icons: one outline family (Fluent UI System Icons, MIT, pinned) in `assets/icons/`, tinted through the control's `icon.color`; directional icons mirror in RTL.
- Windows, menus and side panels are made when they are first needed (`Later.qml`, `AtlasMenu.draw()`), so that starting does not wait for them.
- Components and views live in `qml/`; `Main.qml` only composes views. No literal colours, sizes or strings in views.
- Respect `Qt.styleHints` for reduced motion and Windows accessibility settings.

## 12. Touch and pen

Windows is mouse and keyboard first, but:

- Touch mode enlarges targets to 40 px.
- Panning never creates ink. Writing mode has a clear exit that never loses unsaved work.
- Stylus input goes to a low-latency live layer (see [ARCHITECTURE.md](ARCHITECTURE.md)). Barrel and eraser buttons and palm rejection are mapped only after hardware tests.

### N5 repair refinements

The Arabic and Urdu interfaces select the bundled Atlas Sans Arabic (Naskh and
Nastaliq until 2026-12-10, see §4.2 and ADR-0013). Export, Import and Save dialogs constrain their height to the
available window and keep their action row outside scrollable options. Toasts use
Qt accessibility announcements. Qt 6.10 does not expose QML expanded/expandable
properties; descriptions currently convey that state and a real Narrator review
is still required (see [Qt Accessible properties](https://doc.qt.io/qt-6.10/qml-qtquick-accessible.html)).


### Windows contrast preference repair (N5)

Atlas's custom theme now observes `Qt.styleHints.accessibility.contrastPreference`
and uses `SystemPalette` colours under high contrast, even if a custom skin was
selected. The [Qt 6.10 accessibility contract](https://doc.qt.io/qt-6.10/qstylehints.html#accessibility-prop)
is used without changing the PDF colours. `--show highcontrast` exercises the
branch for visual QA without changing or persisting Windows settings; it is not
proof of a real Windows contrast-theme switch. Text buttons keep an outline.

## N5 language and size closure (owner clarification, 2026-11-04)

These are N5 repair gates for existing N1–N5 screens, not work deferred to N9.
Use familiar software terms and short action labels. Urdu uses بُک مارک، فائل، فولڈر، سیٹنگز، امپورٹ، ایکسپورٹ، بیک اپ where appropriate; avoid literary substitutes merely to translate every word. Arabic keeps familiar إشارة مرجعية، ملف، مجلد، إعدادات، استيراد، تصدير، نسخة احتياطية. Explain recovery consequences in plain sentences. Preserve distinct meanings for save, copy, restore and overwrite.

Compare right-click menus, submenus, dialogs, toolbars, panels and buttons to runtime Foxit evidence at matched scale. Record the reference image, measured size, Atlas size and reason for any difference. Match English density where practical; enlarge only as needed for readable Arabic/Urdu, accessibility or viewport fit. Never clip marks, silently truncate commands or shrink text to claim parity. Keep Atlas assets and existing layout.

Before closure, render existing workflows in English/Arabic/Urdu, light/dark, wide/narrow and required display scales. Check joined letters, vowel marks, Urdu line height, mixed Latin paths/numbers, punctuation, focus, menu opening near screen edges and long labels. Review the wording in context; translation-key coverage alone proves nothing. Save before/after evidence and list unverified cases explicitly. Owner language review complements automated checks; neither a font filename nor a successful build proves perfect rendering.
