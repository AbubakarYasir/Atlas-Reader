# Atlas Reader: Foxit Workspace Parity

<!-- Living reference. Decision: ADR-0007. -->

**Owner decision (2026-11-01):** Atlas copies the *layout, measurements, command placement, interaction model and keyboard shortcuts* of Foxit PDF Editor (Windows, ribbon mode, version installed on the owner's PC) as closely as possible, so the product feels like a mature desktop PDF tool instead of a generic "AI-looking" app. **Every Foxit feature will be covered**: what a reader and research tool needs before 2.0, the rest in the after-2.0 tracks (§3) ([ADR-0007](decisions/ADR-0007-foxit-workspace-parity.md)).

**What is copied:** structure, sizes, spacing, order of tabs, groups and commands, labels (translated), menus, panels, status bar, File page, Preferences window, skins model, Touch mode, shortcuts and single-key accelerators.

**What is not copied:** Foxit's icon artwork, logos, skin images, colours used as brand (purple), text of their manual, or any file from `C:\Program Files\Foxit Software`. Those are Foxit's copyrighted assets and the licence forbids extracting them. Atlas uses Fluent UI System Icons (MIT, thin-line, same 16/20/24 px grid), its own colours and its own name.

**Sources:** the owner's Foxit UI reference package (`foxit-ui-ux-reference-2026.1.1.36485`: 26 runtime screenshots, light/dark skin colour definitions, 114 English menus, 159 core dialog titles, 107 modules and 62 plug-ins; used for measurements, colour values and the feature inventory only); 14 owner screenshots of Foxit PDF Editor at 100% scale (1919 × 1044 window), measured with pixel analysis on 2026-11-01; Foxit PDF Editor User Manual (workspace, skins, Touch mode, navigation pane, status bar, keyboard shortcuts appendix). Measurements are in device-independent pixels at 100%.

---

## 1. Window anatomy (measured)

```
y   0 ┌──────────────────────────────────────────────────────────────────────┐
      │ Title bar 48 px: app mark · Quick Access Toolbar · file name ·        │
      │                  … · search · notifications · ─ □ ✕                  │
y  49 ├ line ───────────────────────────────────────────────────────────────┤
y  50 │ Ribbon tab row 28 px: File  Home  Convert  Edit  …  Help              │
y  78 │ Ribbon command area 72 px: [Hand][Select]│[Zoom][Fit]…│…              │
y 150 │ 4 px                                                              ⌃  │
y 154 ├ line ───────────────────────────────────────────────────────────────┤
y 155 │ 7 px gap                                                             │
y 162 ├ Tab bar 28 px: [Start][book.pdf][book 2.pdf ✕] … fixed 124 px tabs ▾ ┤
y 190 ├──┬──┬─────────────────────────────────────────────────────────────┬──┤
      │R │▸ │ Document pane                                              │sb│
      │a │  │                                                            │  │
      │i │  │                                                            │  │
      │l │  │                                                            │  │
      ├──┴──┴─────────────────────────────────────────────────────────────┴──┤
      │ Status bar: « ‹ [ 76 / 459 ] › » · view   …   layouts − ━━●━ + 100% ⛶│
      └──────────────────────────────────────────────────────────────────────┘
```

| Part | Measurement (100% scale) | Atlas token |
|---|---|---|
| Title bar | 48 px high, 1 px bottom line | `Theme.titleBarHeight` 48 |
| App mark | 16 px at x 12, vertically centred | |
| Quick Access Toolbar | 16 px of drawing (Atlas: 20 px Fluent icon), 32 px pitch, starts at x 53 after a 1 px separator at x 40 | `Theme.qatButton` 32 |
| File name | 12 px text at x ≈ 358, after a 16 px document icon | |
| Window buttons | 16 px glyphs on a 42 px pitch (min, max, close), right-aligned | `Theme.captionButton` 42 |
| Ribbon tab row | 28 px; labels 14 px; 16 px padding each side; selected = accent text + 3 px underline the width of the text, 2 px below the text | `Theme.ribbonTabHeight` 28 |
| Ribbon command area | 72 px; large button: 24 to 27 px of drawing with 6 px above it (Atlas: 30 px Fluent icon, which has 3 px free on each side), label 12 px one or two lines, ▾ for menus; min width 42; 8 px side padding; pressed/hover fill, radius 2 | `Theme.ribbonHeight` 72 |
| Small ribbon button | About 18 px of drawing, two to a column (Comment markup, View page layouts) | 30 × 30 with a 20 px Fluent icon |
| Split ribbon button | Zoom, Page Fit Option, Rotate View and Drawing: the picture runs the command, the words open the menu. A thin border shows round the button and only the half under the mouse is tinted. Clipboard, Export, Visual Mode and View Setting are whole buttons | The same. Down opens the menu from the keyboard. While its menu is open the whole button stays tinted |
| Help card | After a short wait a card hangs under a ribbon or title bar button: name and shortcut in semibold, then one sentence. Buttons that are off have one too; the words half of a split button has none | The same, in our own words. Atlas also shows it for the button the keyboard is on |
| Group separator | 1 px line, full command-area height, 4 px margin each side | |
| Ribbon bottom | 4 px padding, 1 px line; collapse ⌃ at right (Ctrl+F11) | |
| Gap above tab bar | 7 px | |
| Document tab bar | 28 px; tabs fixed 124 px + 1 px divider; 12 px label with 8 px left padding; active tab uses the page colour and shows ✕; overflow ▾ at right | `Theme.docTabWidth` 124 |
| Navigation rail | 40 px; 20 px icons; first icon 28 px below the tab bar; 45 px pitch; collapse handle 14 px when panels hidden; panel opens to the right (default 240 px, resizable) | `Theme.railWidth` 40 |
| Scroll bar | 15 px system style | |
| Status bar | 32 px; page navigation left, view and zoom right | `Theme.statusBarHeight` 32 |
| File page (backstage) | left list 210 px, items 31 px, selected item filled with accent (10 px inset, radius 2); second column 300 px; recent-file rows 54 px (16 px file icon, 14 px name, 12 px path) | |
| Preferences window | ~770 × 500, category list 160 px with a search box on top, OK / Cancel bottom right | |

Neutral colours measured (Atlas uses these values for its neutral roles, [DESIGN.md §4.1](DESIGN.md); the accent stays Atlas's):

| Role | Foxit light | Atlas light (dark) |
|---|---|---|
| Ribbon surface | `#FBFBFD` | `#fbfbfd` (`#333333`) |
| Rails, File page list | `#F5F6FA` | `#f5f6fa` (`#424242`) |
| Gaps, inactive tabs | `#F0F1F5` | `#f0f1f5` (`#242424` / `#424242`) |
| Lines | `#C7CCD9` | `#c7ccd9` (`#131313`) |
| Hover / pressed / separators | `#E6E9F0` | `#e6e9f0` (`#424242`) |
| Title bar (Colourful skin) | brand purple | Atlas green `#28633A` or the chosen theme colour |

## 2. Skins

Foxit: **File → Skins**, mode Light / Dark / Use system setting; in Light mode a *Colourful* option tints the title bar with a theme colour. Atlas copies this model:

- **Mode:** Light, Dark, System.
- **Light theme:** *Classic* (neutral title bar) or *Colourful* (title bar in the theme colour). Theme colours come from the **Atlas logo** (§2.1): Atlas Blue, Midnight, Sky, Teal, Plum, Graphite. The default since 2026-12-10 is the publisher's DerekSol skin ([DESIGN.md](DESIGN.md)). Never Foxit purple.
- **Touch mode** button on the Quick Access Toolbar: larger targets in ribbon and toolbar (+8 px).
- Reading colours (Paper, Sepia, Night, High contrast) stay in **Accessibility → Reading Option** and View, like Foxit's "Replace document colours".

### 2.1 Atlas colours from the logo

The logo (`assets/branding/atlas-reader-icon.png`, chosen by the owner on 22 December 2026) is an open book on a blue rounded square, with a white page, an ice-blue page and a pointed doorway at the spine, half navy and half sky blue. Atlas's own colour was built from the earlier logo and stays as it is by the owner's decision, so "From the logo" in the table names parts of that earlier drawing (navy globe, royal-blue pages, cyan bookmark and star, ice-white paper). Foxit's neutral greys stay; Foxit's purple is never used.

| Role | Light | Dark | From the logo | Contrast |
|---|---|---|---|---|
| `accent` (selected ribbon tab, primary buttons, focus, links) | `#0b4fae` Atlas Blue | `#6cc4ff` Sky | Royal-blue pages / cyan star | 7.7:1 on white · 6.6:1 on `#333333` |
| `accentText` (text on accent) | `#ffffff` | `#131313` | | 7.7:1 · 9.7:1 |
| `accentSoft` (selected rows, info banners) | `#e3f1fb` | `#123a66` | Ice paper / navy | accent text ≥ 6.3:1 |
| `brandDeep` (title bar in Colourful skin) | `#0b3d91` | none | Navy globe | white 10:1 |
| `highlight` (decorative only: bookmark marks, progress) | `#00a0f8` | `#00a0f8` | Cyan bookmark | not for text |

Colourful title-bar choices: **DerekSol** `#0b1014` (default), **Atlas Blue** `#0b3d91`, **Midnight** `#0a2f6e`, **Sky** `#0b4fae`, **Teal** `#155e75`, **Plum** `#6b3a6b`, **Graphite** `#3c4148`; all keep white text ≥ 7:1.

## 3. Complete Foxit feature catalogue and Atlas plan

**Owner direction (2026-11-01):** Atlas will cover **every feature** of Foxit PDF Editor 2026.1 at some point. This section lists all of them, from the owner's reference package (11 ribbon tabs, the classic menu bar, 114 menus, 159 core dialogs, 107 modules and 62 plug-ins) plus the manual, and gives each one a home:

- **Done**: shipped in N4.1–N4.3.
- **N4.4 … N10**: a stage before Windows 2.0 ([CHECKPOINTS.md](../CHECKPOINTS.md)).
- **Track A–K**: after 2.0, in the tracks of [AFTER_2_0.md](AFTER_2_0.md). Track order is decided at N11 from user value.

A command appears in Atlas only when it works; until then its group is absent, never greyed out as a promise. Every feature keeps Atlas's rules: offline by default, nothing changes a PDF without the safe-save path, protected files are never bypassed, all three languages, keyboard and Narrator.

### 3.1 Window, title bar, tabs, panels, status bar

| Foxit feature | Where in Foxit | Atlas |
|---|---|---|
| Custom title bar, file name, window buttons | Title bar | Done (N4.3) · Windows 11 snap layouts, round corners, window menu Implemented (N6) |
| Quick Access Toolbar: Open, Save, Print, Create, Undo, Redo, Hand/Select, Mouse/Touch | Title bar | Done: Open, Save (N5.4, bookmarks into the PDF), Undo, Redo (N5.3), Mouse/Touch · N7: Print · Hand/Select on the Home tab Done (N4.5) |
| Customize Quick Access Toolbar (add, remove, order, above/below ribbon) | ▾ on QAT, right-click ribbon | N7 |
| Customize ribbon (new tabs/groups, rename, reorder, import/export, reset) and keyboard shortcuts | Right-click ribbon → Customize | Track H |
| Title-bar search (commands, text, help; Alt+Q), collapsed search option | Title bar | Done N5.3 (Command Center: commands, library books, bookmarks; collapsed magnifier) · settings, recent commands and why a command is grey Implemented (N6) · help search with N12 |
| Notifications bell | Title bar | Track J (local notices only before that) |
| Ribbon collapse / pin (Ctrl+F11), double-click a tab | Ribbon | Done (N4.3) |
| Classic menu bar (File, Edit, View, Tools, Help) as an option | View → Menu Bar | N7 (keyboard Alt menus) |
| Document tabs: Ctrl+Tab, middle-click close, overflow list | Tab bar | Done (N4.3); N6.R: order of last use, mouse wheel, double-click to close (off), full names while there is room |
| Tab context menu: Close, Close Others, Close Left, Close Right, Close All, Copy Path, Open Containing Folder, Print Current/All Tabs | Right-click tab | Done (N4.4) · Print items N7 |
| Tab groups: New Horizontal/Vertical Tab Group, move tabs between groups | Right-click tab | Track A (C17 side-by-side) |
| Start page with recent files and tool wizard | Start tab | Done as the Library tab; tool wizard Track H |
| Navigation rail and panels; F4; Reset All Panels; dock/float panels; resize | Left pane | Rail, Bookmarks and Pages panels, Reset All Panels Done (N4.4/N4.5) · small arrow on the edge Implemented (N6) · float/dock Track A |
| Right panel (Search, Format) and Right Panel Switch | Right side | Search Done (N4.5) · Format Implemented (N6) |
| Status bar: page navigation, previous/next view, page layouts, zoom slider, zoom menu (1%–6400%), full screen; show / auto-hide / hide | Bottom | Done: navigation, zoom, full screen, show/auto-hide/hide · previous/next view, layouts, full zoom list Done (N4.4) · a zoom typed in the bar Implemented (N6) |
| Mouse/Touch mode | QAT | Done (N4.3) |
| Skins: Light / Dark / System; Colourful theme colour | File → Skins | Done (N4.3) |
| Minimize to tray; tray menu | System tray | N7 |
| Multiple windows / single-document reading | Preferences → Documents | Track A |

### 3.2 File page and file handling

| Foxit feature | Atlas |
|---|---|
| Open → Recent Documents (pin, open a copy, copy path, remove), Computer, cloud places | Done: recent, Computer, remove · pin, copy path, open containing folder Done (N4.4) · open a copy N7 · cloud places Track J |
| Create (blank, from file, scanner, clipboard, web page, template, portfolio, binder) | Track C (portfolio/binder Track H) |
| Properties (Ctrl+D): description, security, fonts, initial view, custom, advanced, XMP | N7 (view and permitted edits) |
| Save (Ctrl+S), Save As (Ctrl+Shift+S), Revert | Done (N5.4, N6.R): a safe save with a backup · Save As opens the new PDF in place of the book · Save a Copy leaves the book open · Revert asks first and is one step to undo |
| Print (Ctrl+P), Print preview, Batch Print, print current/all tabs | N7 (batch print Track H) |
| Share: e-mail current/all tabs (Ctrl+Shift+L / K) | Track I |
| Export (to images, Office, HTML, text) | Track C |
| Close, Close All, Exit | Done |
| PDF Optimizer: reduce file size, advanced optimization, optimize scanned PDF, multiple files | Track G |
| Index: create, manage embedded index, search across indexed PDFs | Library search already covers this need · embedded indexes Track H |
| Action Wizard: create, manage, run actions (batch steps) | Track H |
| Preferences (Ctrl+K) | Done: General, Languages, Skins, Accessibility · each stage adds its categories (below) |

### 3.3 Preferences categories (all 34)

3D · Accessibility · Action Wizard · Commenting · Create PDF · Documents · ECM Integration · Editing · File Associations · Forms · Full Screen · General · History · Identity · Index · JavaScript · Languages · Layout Grid · Measuring · Multimedia · Page Display · PDF Sign · Print · Reading · Reviewing · Search · Security · Signature · Speech · Spelling · Tablet · Text Recognition · Trust Manager · Updater.

| Atlas stage | Categories it adds |
|---|---|
| Done (N4.3) | General, Languages, Skins, Accessibility |
| N4.4 | Done: Page Display (default layout, default zoom), History (clear; pinned files kept), Documents (restore tabs, restore last view per book) · N7: Full Screen options, rendering options |
| N4.5 | Done: Search (whole words, case-sensitive, Arabic/Urdu note) · N7: Reading (reading order, caret browsing) |
| N5 | Security (re-check on return, protection label), Identity (name, organization, email), Done N5.3; categories sorted alphabetically as in Foxit |
| N6 | Commenting, Tablet (pen and touch) |
| N7 | Print, File Associations, Library (Atlas), Backup (N8) |
| N9 | Accessibility completed, Speech (when read-aloud lands, Track A) |
| Tracks | Editing, Spelling, Layout Grid (D) · Forms, JavaScript (E) · PDF Sign, Signature, Trust Manager (F) · Text Recognition, Create PDF (C/G) · Action Wizard, Index (H) · Reviewing (I) · ECM Integration, Updater (J) · Measuring, 3D, Multimedia (D) |

### 3.4 Home

| Group | Foxit commands | Atlas |
|---|---|---|
| Tools | Hand (Alt+3), Select Text and Image (Alt+6), Select Annotation, SnapShot (Alt+7), Clipboard ▾ (copy, paste, paste in place), Bookmark | Hand Done · the Hand picks words after resting on them, Select Text is an arrow that turns into a text cursor only over words, as in Foxit (N6) · Select Text, SnapShot, Clipboard (copy, select all, deselect) Done (N4.5) · paste and Select Comments Implemented (N6) · Bookmark Done (N5.3) |
| View | Zoom ▾ (in, out, marquee, loupe, magnifier, Zoom To Ctrl+M), Page Fit Option ▾ (Actual Size Ctrl+1, Fit Page Ctrl+0, Fit Width Ctrl+2, Fit Visible Ctrl+3), Reflow (Ctrl+4), Rotate View ▾ | Zoom, Page Fit, Rotate View Done · Fit Visible, Zoom To, marquee zoom, full zoom list Done (N4.4) · loupe, magnifier, Reflow Track A |
| Edit | Edit Text, Edit Object ▾ | Track D |
| Comment | Typewriter, Highlight | Implemented (N6) |
| Pages | Rotate Pages ▾, Insert ▾ | Track C |
| Scan | From Scanner ▾, Quick Recognition | Track G |
| Sign | Fill & Sign | Track F |

### 3.5 Convert

| Group | Foxit commands | Atlas |
|---|---|---|
| Create | From Files, From Scanner, From Clipboard, From Web Page, Form, PDF Portfolio, Make Binder, Combine Files, Blank, From Template | Files, Clipboard, Combine, Blank, Template Track C · Scanner Track G · Web Page Track C (offline snapshot of a local or saved page) · Portfolio, Binder Track H |
| Export | Export All Images, To MS Office (Word, Excel, PowerPoint), To Image, To HTML, To Other (text, RTF, XPS, PDF/A…) | Track C (text, Markdown, images first; Office and HTML through an open-source converter, ADR needed) |
| Recognize | Recognize Text, Quick Recognition, Suspect Results | Track G (English, Arabic, Urdu Nastaliq) |
| Preflight | Preflight | Track G |

### 3.6 Edit

| Group | Foxit commands | Atlas |
|---|---|---|
| Content | Edit Text, Edit Object (text, image, shape, shading), Link & Join Text, Check Spelling, Search & Replace (Ctrl+T) | Track D |
| Add | Add Text, Add Images, Add Shapes, Reflow Editing, Add Article Box, Articles panel | Track D |
| Links | Web Links ▾ (create from URLs, remove all), Link, Bookmark (Ctrl+B), Auto Create Bookmarks, Cross Reference (Ctrl+Shift+C) | Following links Done (N4.5) · Bookmark (Ctrl+B) Done (N5.3) · Auto Create Bookmarks Done (N5.3: headings by type size and wording, preview, levels, placement; N6: a level per type size with an example, sizes added from selected text, page ranges, odd or even pages, words to leave out, no consecutive duplicates. Font names are not used, because the engine does not give them) · creating links, web-link detection, cross reference Track D |
| Insert | File Attachment, Image Annotation, Audio & Video, Add 3D | Attachments panel (read, save copy) Track D · image annotation Track D · audio/video and 3D playback Track D (sandboxed, off by default) |
| Image editing | Page Editor tools: magic wand, lasso, polygonal lasso, filters (dodge, greyen, sharpen, binarize, soften…), add image | Track D |

### 3.7 Organize (all page operations write to a new file by default)

Insert (file, folder, open files, scanner, clipboard, blank, web page) · Delete · Extract · Reverse · Rearrange · Move · Duplicate · Replace · Split (document, pages) · Swap · Interleaving · Rotate Pages · Crop Pages · Resize Pages · Flatten · Watermark · Background · Header & Footer · Bates Numbering · Format Page Numbers (page labels) · Page Transitions · Pages panel context menu (enlarge/reduce thumbnails, embed/remove thumbnails, properties).

| Atlas |
|---|
| Reading page labels and Pages panel Done (N4.4) · thumbnail size N7 · every other Organize command Track C (Page Transitions Track A for full-screen presentations) |

### 3.8 Comment

| Group | Foxit commands | Atlas |
|---|---|---|
| Text markup | Highlight (Shift+H), Underline (Ctrl+U), Squiggly, Strikeout (Shift+S), Replace Text (Ctrl+Shift+R), Insert Text (Shift+I) | Done (N6), all six |
| Pin | Note (Ctrl+Shift+N), File | Note Implemented (N6) · File Track D |
| Typewriter | Typewriter (Shift+T), Textbox (Shift+E), Callout (Shift+C) | Done (N6), with font, bold, italic, underline, strikeout, alignment, border and fill |
| Drawing | Line, Arrow, Rectangle, Oval, Polygon, Polyline, Cloud, Arc (kept in the PDF as a drawn line), Pencil (Shift+P), Eraser | Done (N6). Atlas adds keys where Foxit has none: Highlighter Shift+M, Eraser Shift+X, Rectangle Shift+R, Arrow Shift+W, Select Comments Shift+A |
| Area | Area Highlight, Search & Highlight | Area Highlight and Search & Highlight Implemented (N6) |
| Measure | Distance, Perimeter, Area, calibration; Accounting Calculator | Track D |
| Stamp | Stamps, Custom Stamp, Dynamic Stamp, Sequential Stamp, Manage/Favourite Stamps | Track D |
| Symbols | Symbols, Numbers, Letters, TickMark (previous/next) | Track D |
| Manage | Summarize Comments (PDF Summary), Import, Export (Ctrl+L, FDF/XFDF/CSV), Export Highlighted Text (Ctrl+I), FDF via Email, Manage Comments: show/hide all (Ctrl+8 / Ctrl+Shift+8), open/close all pop-ups, Keep Tool Selected | Import (FDF, XFDF, JSON, another copy of the PDF), Export (FDF, XFDF, JSON, Markdown, CSV), Summarize Comments (PDF or CSV; which comments, type, pages, paper and font size; one layout: chapter, page, marked words, note), Flatten, show/hide, pop-ups, Keep Tool Selected, Export Highlighted Text Done (N6.4) · other summary layouts Track D · FDF via e-mail Track I |
| Selected words | A small bar beside them: copy, highlight, underline, strikeout, squiggly | Implemented (N6), with five highlight colours in one click and Highlight and Add Note |
| Paste (Ctrl+V) | A copied comment | Implemented (N6): the newest of a copied comment and copied words; words become typewriter text |
| Comment context menu | Set Status (None, Accepted, Rejected, Cancelled, Completed, Deferred, Future), checkmark, labels, reply, group/ungroup, properties, set as default | Group and ungroup, reply, properties (author, subject, dates, locked; also for several), set as default, Set Status and Mark with Checkmark (several at once, saved as other programs read them) N6 · labels Track I |
| Comments panel | Sort by page, type, author, date, status, checkmark, colour; filter; search | Implemented (N6), also a filter by date and a tick box on every card |

#### 3.8.1 How the Comment tools behave

Watched in Foxit PDF Editor 2026.1.1 on 22 December 2026, on a copied test PDF. The still pictures this
document was first written from do not show any of this. "Atlas" says what N6 does with it.

| Action | Foxit | Atlas |
|---|---|---|
| Drag with Highlight | The mark appears on release and is selected at once. Round handles sit at both ends of the text. The Hand comes back after one mark. Keep Tool Selected is off at first and keeps the tool when on. | Same, both ends can be dragged, also of replaced words |
| Selected mark | A small floating bar opens beside it: copy text (text marks only), open note, colour, Format pane. | Same |
| Colour button on the bar | The bar becomes ten colours in two rows and a colour wheel. The current colour has a grey square behind it. | Same |
| Right-click a highlight | Reply, Delete, Copy Text, Set Status, Mark with Checkmark, Open Popup Note, Reset Popup Note Location, Open All Popups, Close All Popups, Properties, Set Current Properties as Default | Same order |
| Double-click a highlight | A pop-up note opens at the page edge, joined to the mark by a band of its colour, ready for typing. | Same, placed beside the mark when the page edge is out of view |
| Pencil | The ribbon icon shows the current ink colour. Strokes drawn within 2 seconds of each other become one drawing. The time can be changed. Keep Tool Selected is grey because the pencil always stays. | Same |
| Selected drawing | Eight round handles and a rotate handle above. Hovering shows the author. | Same. A rectangle, oval or text box turns too, and near a right angle it settles there |
| Eraser | Removes only the part it touches and splits the stroke. The part to go fades during the drag. One drag is one undo step. A very fast drag can miss the stroke. | Same, and a fast drag must not miss |
| Note | One click places the icon, and the typing box opens in the Comments panel card. The tool then returns to Hand. | One click and back to Hand. The typing box opens beside the note on the page |
| Shape | Selected after drawing, with its card open for typing. The tool stays chosen while Keep Tool Selected is on. | Selected after drawing. The card does not open by itself. The tool stays only with Keep Tool Selected |
| Text marks | Of the height of a line: strikeout and underline are an eighth thick, squiggly hangs a quarter below the line. Replace Text is a strikeout and a small mark after it, listed as one comment. | Same weights. A highlight has the height of its line in every script |
| Typewriter | Click and type. Escape finishes the text and returns to Hand. Default text is blue, 9 pt. | Same |
| Escape | Leaves the tool and clears the selection. | Same in one press. In Read mode and Full screen the next press leaves that mode |
| Comments panel | Groups by page with a count. A card has the type icon, author, text or type name, date and a menu: Edit, Reply, Delete, Set Status, Mark with Checkmark, Properties. Choosing a card selects the mark on the page, and the other way round. | Same. Ctrl+click and Shift+click choose several cards, on any pages. Comments on one line are listed the way the words of the page run |
| Sort | Page, Type, Author, Date, Status, Checkmark Status, Color. The current choice has a tick. | Same |
| Filter | A window with Status, Author, Type and Checked, with Clear All, OK and Cancel. Escape does not close it. | Type, author, color, status and checkmark. A choice acts at once, and Escape closes it. |
| Format pane | Preview, style (colours, four widths and a number, opacity), then Arrange. | Preview, painted as it will be on the page, and style. My Styles keeps up to nine looks for each tool (Atlas only). Arrange is in the right-click menu |
| Drawing menu | Rectangle, Oval, Polygon, Cloud, Arrow, Line, PolyLine, Arc | The same |
| Export menu | All Comments, Selected Comments, Highlighted Text, Export to Word | The first three |

Preferences seen there: Commenting has a Pencil Settings group (select drawings while drawing, highlight text
with the pencil, click to create, joining time of 2 seconds). Tablet has pressure and "hide the cursor when a
pen is used", both on. Reading has Page vs Document ("For large documents, only read the currently visible
pages"), the page count that makes a document large (50) and the reading order choice.

#### 3.8.2 What Atlas takes from Xournal++

The owner asked for this study on 2026-12-22. It covers the behaviour, not the code: Xournal++ is GPL and Atlas is
MIT, so no code, icons or files are copied. The source and manual were read first (`master`, commit `46f3688e`).
Then the installed program (1.3.5+dev) was used with a mouse on a copied test PDF. The rows marked "used" were seen
there. The others come from the source only. Nothing was tried with a pen or by touch.

| Subject | Xournal++ | Atlas in N6 |
|---|---|---|
| Selected text (used) | A small bar opens at the pointer with copy, highlight, underline and strikethrough. It covers the next lines. Its highlight takes the text tool's own colour, black at first, so it blacked out the line | The same bar, placed clear of the selected lines. Highlight always uses the highlighter's colour. The result is real PDF markup, one undo for all lines |
| Highlighter (used) | Multiplied over the page, no pressure | The same, so the text under it stays black |
| Touch while writing | Palm rejection is off until found in Preferences. It then blocks touch for one second after the pen | On from the start. Pen writes, one finger moves the page and two zoom it |
| Pen eraser end and buttons | The eraser end erases; a held button holds another tool | The same. The earlier tool returns when released. Preferences → Tablet: the button is a right-click, the eraser or Lasso Select |
| Eraser (used) | Cuts strokes while moving. One drag is one undo. A quick drag across two lines cut one and missed the other | The same, but the whole path between two pointer positions erases, so no stroke is missed |
| Pointer | The eraser shows its size. Users report it too large or missing at some zoom levels | True size at every zoom |
| Shapes | Shift keeps sides equal, Ctrl draws from the centre, turning snaps every 15 degrees | The same, shown while drawing |
| Points | Moves under 0.3 pt are dropped, and so are the zero-pressure moves as the pen lifts | The same |
| Pressure | One straight-line response | Soft, medium or hard |
| Shake correction | Several methods, off by default | One light setting, off by default |
| Object selection (used) | Only objects fully inside the frame are taken. Eight handles, with separate marks for delete and turn. A move is one undo | The same frame and handles. Delete stays on the keyboard and menu, not as a mark beside the drawing |
| Choosing a shape (used) | The shape menu is greyed out until the pen is chosen, with no reason given | Shapes can always be chosen |
| Clicking outside a selection (used) | Deselects | The same. The click does not also draw |

Left out on purpose: a separate notes file beside the PDF, snapping to a grid the page does not show, autosave that
stops the pen, white paint offered as erasing, and shortcuts that cannot be changed. Users ask Xournal++ for the
last one more than for most things. In Atlas that is planned as Track H, not in N6.

### 3.9 View

| Group | Foxit commands | Atlas |
|---|---|---|
| Modes | Read Mode (Ctrl+H), Full Screen (F11), Reflow, Reverse View, Night Mode, Visual Mode ▾, Text Viewer (Ctrl+6, colours, font, find) | Read Mode (keeps the ribbon tabs and document tabs, as in Foxit), Full Screen, Visual Mode (reading colours incl. Night) Done · Reverse View Done (N4.4) · Reflow, Text Viewer Track A |
| Rotate | Rotate View ▾ | Done |
| Ruler | Rulers (units: points, picas, mm, cm, inches), Guides, Line Weights (Ctrl+5), Layout Grid | Track A |
| Page display | Single Page, Continuous, Facing, Continuous Facing, Show Cover Page, Split (vertical, horizontal, spreadsheet) | Layouts Done (N4.4) · Split Track A |
| AutoScroll | AutoScroll (Ctrl+Shift+H), speed with the arrows or 0 to 9, minus turns round, Left and Right change the page, Space pauses, Esc stops | Done (N4.4), the keys and the middle mouse button Implemented (N6) |
| Page Transitions | Full-screen transitions | Track A |
| Assistant | AI Assistant, Translate Assistant | Track J (local model first, opt-in) |
| Read | Read aloud (current page, from page, pause, stop; Ctrl+Shift+V/B/P/E/Y) | Track A (C11) |
| Compare | Compare documents (text and visual), results tab | Track A |
| Word Count | Word Count | Done (N4.5), of the chosen words, with and without spaces Implemented (N6) |
| View Setting | Navigation Panels, Status Bar, Start Page, Full Screen | Done (Status Bar, Full Screen, Library) · Navigation Panels Done (N4.4) |

### 3.10 Form

| Foxit commands | Atlas |
|---|---|
| Fill fields, reset form (Reset a Form), import/export form data (FDF, XFDF, XML, CSV, combine forms to a sheet), submit (honest offline state) | Track E |
| Run Form Field Recognition, Designer Assistant | Track E |
| Field tools: push button, check box, radio button, combo box, list box, text field, signature field, image field, date field, barcode field; properties, tab order, duplicate, multiple copies, align/distribute/size, place on multiple pages | Track E |
| Page Templates, Edit Static XFA Form, Calculation Order, Add Tooltip | Track E |
| JavaScript (document JavaScript, console, editor) | Track E, sandboxed and off by default; never runs in 2.0 |

### 3.11 Protect

| Foxit commands | Atlas |
|---|---|
| Show security, permissions, signature status of a file | Implemented N5: protection label, capability reasons and signature fields/status. Certificate trust validation remains Track F. Final Windows review is recorded in the closure ledger. |
| Mark for Redaction (text, area, page, search & redact, smart redact patterns), Apply, Whiteout, Mosaic | Track F (to a new copy, verified unrecoverable) |
| Hidden Data: remove hidden information, sanitize document | Track F |
| Secure Document: password protection, certificate protection, permissions, remove security (with the password only), security policies | Track F (never bypasses; removing security needs the owner password) |
| Fill & Sign (typed, drawn, image signature; initials; check marks) | Track F |
| Sign & Certify (digital IDs, certify, timestamp, validate, export certificates, trusted certificates, Trust Manager) | Track F (offline validation with honest trust states) |
| Microsoft Information Protection / RMS / AIP labels, Batch Encrypt, Security Watermark | Track J (enterprise, opt-in) |

### 3.12 Share

| Foxit commands | Atlas |
|---|---|
| E-mail current tab / all tabs through the local mail app | Track I |
| Send for Shared Review (shared network folder or service), Send for Email Review, join, merge comments, Tracker (sent/joined reviews, deadlines, reviewers) | Track I (shared folder and e-mail first; no Atlas server) |
| Evernote, OneNote, cloud collaboration, PDF Collaboration links | Track J (opt-in connectors) |

### 3.13 Accessibility

| Foxit commands | Atlas |
|---|---|
| Reading Option (Ctrl+Shift+5): replace document colours, reading order, page vs document reading | Done: reading colours · reading ruler Implemented (N6, Atlas only) · N9: reading order and page/document options |
| Setup Assistant | N9 (first-run accessibility settings) |
| Reading Order (Ctrl+Shift+U), Set Alternate Text, Set Area Reading Order, Change/Apply Area Order | View of reading order N9 · editing Track G |
| Autotag Document, Autotag Form Field, Full Check, Accessibility Report, PDF/UA | Track G |
| Untagged document read with assistive technology prompt | Page text exposed to screen readers Done (N4.5, C04) · untagged-document prompt N10 |

### 3.14 Help

| Foxit commands | Atlas |
|---|---|
| About | Done |
| User Manual (F1, offline), Command Line Help, Set to Default PDF Reader, Report Error (local diagnostic bundle) | N7 |
| Help Center, Online Tutorial, Foxit homepage, Registration, Buy, Deactivate, licence manager | Not applicable (Atlas is free and has no licence server); online help links Track J |
| Plug-in Management | Track H (signed, sandboxed plug-in model; ADR needed) |
| Check for updates (Updater) | Implemented (N6): checked, fetched and installed in the background for one user; a copy for all users asks once for each version ([ADR-0011](decisions/ADR-0011-installer-updates-default-app.md)) |

### 3.15 Navigation panels (all)

| Panel | Atlas |
|---|---|
| Pages (thumbnails, page operations menu) | Done (view, N4.4) · the box that shows and moves the part in view Implemented (N6) · Track C (operations) |
| Bookmarks (Atlas's signature editor) | Editable panel Done (N5.3 slice 2: add, rename, delete/hide, move, nest, undo, find, states); Command Center Done (slice 3); Auto Create Done (slice 4); Save into the PDF, reconcile, Save a Copy Done (N5.4); Export/Import (Atlas JSON, Markdown, CSV) Done (N5.5) · export as the XML of Foxit Implemented (N6); reading it in Foxit itself not tried yet |
| Outline / document bookmarks (read) | Done (N4.5) |
| Comments | Implemented (N6): sorted, filtered and searched, with answers, statuses and ticks |
| Search (right panel; whole words, case, include bookmarks/comments, highlight all, save results to PDF/CSV) | Done: whole words, case, highlight all (always on), results with context (N4.5), include bookmarks and comments (N6.4; they come first in the list) · Implemented (N6): page text can be left out, bookmarks and comments of several books, sorting, ticking results and highlighting them, the names of files left out, copying a result, phrases that run over two pages, searching inside the books from the Library, and Arabic and Urdu words in PDFs that name wrong letters or draw the vowel signs apart (in such a book Foxit found البقرة twice, Atlas five times) · save results Track H |
| Attachments | Track D (read and save copy first) |
| Layers (show/hide, list for all/visible pages, reset, print/export overrides, import, merge, flatten) | Track D (view first) |
| Signatures | Status panel Done (N5.3 slice 3: fields, signed/empty, page, certified) · Track F (validation) |
| Destinations (named positions; new, sort by name/page) | Following named destinations Done (N4.5) · Destinations panel N7 · Track D (create) |
| Content, Tags, Order, Fields, Links, Articles, Model Tree (3D) | Track G (Tags, Order, Content) · Track E (Fields) · Track D (Links, Articles, 3D) |

### 3.16 Context menus

| Foxit menu | Atlas |
|---|---|
| Page background (paste, add bookmark, read mode, full screen, zoom, fit, rotate, reverse view, print, rulers, navigation panels) | Implemented, rebuilt in N6 against live Foxit · print N7 · rulers Track A |
| Document tab (close, others, left, right, copy path, open folder, print, tab groups) | Done (N4.4) · print N7 · tab groups Track A |
| Text selection (copy, highlight, underline, strikeout, add bookmark, search) | Implemented: across pages, by word, line and page (two, three, four clicks), Shift+click, Shift with the arrow keys, a text cursor (F7), a box (Alt and drag), the whole book, copy, find, the four markups, bookmark (Ctrl+B uses selected text up to 200 characters) |
| Link (open in browser after confirmation, copy link location; open in tab/new document for PDFs) | Done (N4.5) · targets that give only a height or a fit, their zoom (can be switched off), links over several lines, commands, other PDFs at their page, a tip with the destination: Done (N6) |
| Image (copy, save image as, bookmark, extract text, edit image) | N7 (copy, save as; SnapShot copies any area now) · Track D/G |
| Recent file (open, open a copy, pin, copy path, remove) | Done (N4.4) · open a copy N7 |
| Page picture in the Pages panel (copy, larger, smaller, page commands) | Larger and smaller N7 · page commands Track C |
| Bookmark (go to, add, rename, destination, move, delete, expand) and the panel's options (auto create, import, export, wrap) | Implemented, two separate menus; Foxit has none on the empty space. Several can be chosen with Ctrl, Shift and Ctrl+A, then deleted, restyled, or cut and pasted after or under another bookmark. Properties holds the name, bold, italic and color, where it goes (a page with its zoom, a web or email address, nothing), notes and tags. Level Up and Level Down buttons, a double click renames, a zoom and a look for new bookmarks, export of the chosen ones |
| Book in the Library (open, favorites, copy path, open folder, find the file of a missing book, remove from the Library) | Implemented N6 (Atlas only) |
| Any field that can be typed in (undo, redo, cut, copy, paste, delete, select all) | Implemented N6 |
| Zoom list (1%–6400%, fit options, Zoom To) | Done (N4.4) |
| Letters as sharp as the screen allows, at every zoom | Done (N6): measured beside Foxit on one page at 229%, the edges are equally sharp (77.7 and 77.2; before, 66.6) |
| Ribbon (customize QAT, customize ribbon, minimize the ribbon) | N7 / Track H |
| Navigation pane (show panels, reset all panels) | Done (N4.4/N4.5) |

### 3.17 Modules with no single ribbon home

| Module | Atlas |
|---|---|
| Cloud drives (OneDrive, Google Drive, Dropbox, Box, Egnyte, ShareFile, Foxit Drive) and ECM/DMS (SharePoint, iManage, NetDocuments, Documentum, OpenText, Alfresco, Worldox) | Track J: opt-in connectors; local sync folders already work as normal library folders in 2.0 |
| E-signature services (DocuSign, Foxit eSign) | Track J |
| Accounts, subscription, licence manager, crash upload, analytics | Not applicable: Atlas has no accounts or licences; crash reports stay a local, user-previewed bundle (N7) |
| Office add-ins (Word, Excel, PowerPoint, Outlook, Visio, Project), browser add-ins, shell extensions (preview, thumbnails, right-click convert) | Track H (Explorer thumbnails/preview first) |
| Speech (read aloud) | Track A |
| 3D (U3D/PRC) viewer | Track D |
| Portfolio, Binder | Track H |
| Calculator | Track D (with Measure) |
| Translate Assistant, AI Assistant, IDoxAI | Track J (on-device first, opt-in, never uploads without explicit consent) |
| PDF/A, preflight, optimizer | Track G |

### 3.18 Dialog reference

The 159 core Foxit dialogs (Go to Page, Zoom To, Document Information, Batch Print, Create Link, Custom/Dynamic/Sequential Stamp, Calibration, Word Count, Text Viewer Settings, Security Settings, Password, Permission Settings, Optimization Options, Scan presets, JavaScript Console, Preflight, …) are the layout reference for Atlas's equivalent dialogs when their feature lands: same title, field order and OK/Cancel placement, Atlas styling, three languages. The owner's package keeps their reconstructed layouts for side-by-side review.

## 4. Keyboard

Atlas adopts Foxit's default shortcuts for every command it has. Changes to Atlas's earlier map:

| Key | Before | Now (Foxit) |
|---|---|---|
| Ctrl+K | Library search | **Preferences** |
| Ctrl+F | none | Find in the current view: Library search box, or document Find bar (done) |
| Alt+Q | none | Title-bar search (Command Center, Done N5.3) |
| Ctrl+Shift+F | none | Search panel (done) |
| Ctrl+Shift+A | Add library folder | Deselect all in the reader (done); Add Folder moves to **Ctrl+Shift+O** |
| Ctrl+Q | none | Exit |
| Ctrl+F11 | none | Collapse / pin the ribbon |
| F4 | none | Show / hide navigation panels, the last one used |
| Shift+F4 | none | Show / hide Search or Format, the last one used |
| Alt+3 / Alt+6 / Alt+7 | none | Hand / Select Text / SnapShot (done) |
| Ctrl+3 | none | Fit Visible (done) |
| Ctrl+M | none | Zoom To (done) |
| Alt+5 | none | Marquee Zoom (done) |
| F3 / Shift+F3 | none | Next / previous result (done) |
| Ctrl+C or Ctrl+Insert / Ctrl+A | none | Copy selection / select all, the whole book (done) |
| Ctrl+Shift+H | none | AutoScroll; Up/Down or 0 to 9 change speed, minus turns round, Space pauses, Esc or a click stops (done) |
| Alt+Left / Alt+Right | none | Previous / Next View (done) |
| F6 / Shift+F6 | none | Next / previous part of the window (done) |
| Alt+Shift+arrows | Alt+arrows | Move and nest a bookmark. Alt+Left alone is always Back (done) |

Comments use Foxit's keys (owner decision, 2026-12-26): Shift+L next color, Shift+1 to Shift+0 color 1 to 10, Shift+O open the note, Shift+U and Shift+D the next text markup tool and the next drawing tool. In Foxit the last two need the single keys; in Atlas they always work, because Line, Oval and Squiggly have no key of their own.

Single keys (H Hand, V Select Text, R Select Comments, S Note, E Replace Text, X Textbox, Q Cloud, Z Marquee Zoom, U last text markup tool, D last drawing tool) are off by default and turned on in Preferences → General, as in Foxit (Implemented, N6).

## 5. Translation of the layout to Arabic and Urdu

Foxit has no Arabic or Urdu interface. Atlas mirrors the whole workspace in Arabic and Urdu: title bar, ribbon tab order, command order within groups, rail on the right, status bar navigation on the right, ‹ › meaning previous/next in reading direction. Ribbon labels use the translated text; buttons grow to the label (Urdu Nastaliq adds 10 px to fixed heights). Shortcuts are the same physical keys in every language.

N5 sizing follow-up (2026-11-04): context menus, submenus and existing dialogs require matched-scale runtime measurements, with reference/Atlas dimensions and reasons for differences. Arabic/Urdu shaped text must fit without clipping or shrinking; see DESIGN.md, closure UI-SIZE-01. Existing anatomy measurements do not establish context-menu parity.
