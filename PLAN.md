# Atlas Reader: Plan to 2.0

<!-- atlas-status: N6|in-progress -->

This is the single source of direction: what Atlas is, what Windows 2.0 must contain, what comes later, and how we judge quality. Order and status live in [CHECKPOINTS.md](CHECKPOINTS.md). The detailed contracts live in the [docs folder](docs/README.md).

**Owner:** Abu Bakar (`AbubakarYasir`) · **Released version:** `2.0.0-beta.2` · **Active stage:** N5 repair and verification · **Target:** Windows 11, then other platforms after 2.0 · **Interface languages:** English (default), Arabic, Urdu · **Content:** any language

2026-11-04: owner authorized the [N1–N5 closure pass](docs/baselines/N1_N5_CLOSURE.md), including corrected signed N5 history. No feature expansion or N6 work; deferred features retain their named stages. N5 is not yet ready for acceptance.

## 1. North star

> **Find the book → read it smoothly → navigate and research it deeply → keep that research safe.**

Atlas is a local-first reading and research environment for serious readers: students of knowledge, researchers and anyone who works across many long books, often in Arabic, Urdu and English together. It looks and works like the desktop PDF tool its users already know (Foxit's workspace, [ADR-0007](docs/decisions/ADR-0007-foxit-workspace-parity.md)) and competes by being **exceptionally good at a few workflows**: Foxit's other features arrive in stages, before or after 2.0.

What makes Atlas different is the combination:

1. **Library and reader as one product.** It is not a "File → Open" viewer.
2. **Deep bookmarks as the main research object.** They are not a narrow sidebar feature.
3. **Portable when possible, local when necessary.** Protected, read-only, signed or offline PDFs stay fully usable for research.
4. **A complete English, Arabic and Urdu interface** in the first version (English is the default), with right-to-left layouts that are designed rather than translated, and **any language accepted** in everything you write or read: bookmarks, notes, tags, annotations and search. Foxit and Acrobat offer no Arabic or Urdu interface; Atlas does.
5. **Accessibility** built into custom reader and tree controls.
6. **Speed you can measure**, even with large books and large libraries.
7. **Honest states:** no silent overwrite and no false "saved".
8. **A mature desktop workspace** (Foxit's layout with Atlas's colours) that feels made by an experienced product team.

## 2. Principles

| Principle | Meaning |
|---|---|
| **Index → Reader → Bookmarks** | Core work happens in this order; later features never weaken it |
| **Never lost silently** | No false save success, blind overwrite, guessed relinking or purge of offline roots |
| **Portable when possible, local when necessary** | Research goes into the PDF only when safe and permitted; otherwise it is kept locally, clearly labeled and exportable |
| **The interface never waits** | Parsing, rendering, scanning, hashing, saving and large queries never run on the UI thread |
| **Measure, don't guess** | Speed claims need numbers on named hardware; profilers find bottlenecks, not intuition |
| **Three languages and accessibility from day one** | Every user-facing stage ships complete English, Arabic and Urdu strings, RTL layouts, keyboard, Narrator, 200% scale and high contrast. No screen ships with a missing translation |
| **Any language in your content** | Titles, bookmarks, notes, tags, annotations and search accept and preserve every Unicode script exactly (Arabic, Urdu, Persian, English, Hebrew, Devanagari, CJK and more), including mixed-direction text |
| **Familiar, not invented** | Foxit's proven workspace, sizes and shortcuts ([FOXIT_PARITY.md](docs/FOXIT_PARITY.md)); no generic "AI app" look, no gradients or glow, no clutter |
| **Replaceable engines** | PDF libraries sit behind Atlas-owned interfaces; vendor types never reach the core |
| **Portable core** | Shared rules contain no Windows-only types, so Android/macOS/iOS stay possible |
| **Evidence before claims** | Planned → Implemented → Verified → Accepted → Released are distinct states |
| **Offline by default, private always** | No accounts, telemetry or uploads in 2.0; updates come in the background and can be turned off ([ADR-0011](docs/decisions/ADR-0011-installer-updates-default-app.md)). After 2.0, connected features (cloud places, e-signature services, assistants, updates) are opt-in, explain what leaves the computer, and never need an Atlas account |
| **Focus beats feature count** | A feature that threatens the four core steps carries a higher burden of proof |

## 3. When goals conflict

Use this order:

1. Research data safety and integrity
2. Correctness and interoperability
3. Responsiveness of core workflows
4. Accessibility, Arabic/RTL and clarity
5. Visual quality and beauty
6. Resource efficiency
7. Feature breadth

Beauty ranks high and is a release requirement (see [DESIGN.md](docs/DESIGN.md)), but it can never hide a failure above it.

## 4. Windows 2.0 scope

Priority labels: **P0** cannot ship without it · **P1** required for 2.0, after the core is dependable · **P2** nice to have, may move after 2.0 with an owner decision. The checkpoint that delivers each item is shown in brackets.

### 4.1 Library and index: P0 (accepted in N3, extended in N5/N7)

- Multiple library folders, including removable and offline drives; offline folders are kept, never purged.
- Open single files outside library folders without silently adding their parent folder.
- Background, progressive, cancellable scanning; safe overlapping folders; protection against junction/symlink loops.
- Guarded document identity: moves and renames keep research; copies stay separate; ambiguous matches are never guessed.
- Clear per-book states: available, locked, read-only/restricted, signed, offline, missing, cloud placeholder, unreadable, changed, unsupported.
- Current N3–N5 build: filename-first names, with extension kept separate and embedded title/author secondary. Latest owner direction for N7: selectable name source, defaulting to a usable internal book title with filename fallback; see §4.5.
- Search across metadata, with a documented Arabic/Unicode normalization policy; Favorites, Recents and folders.
- Global **Command Center** in the title-bar search box (`Alt+Q`, Foxit's key) for commands, books and bookmarks [N5].
- The Library is the pinned first document tab (Foxit's *Start* tab) [N4.3].
- Sorting, filters, safe rename, collections and tags [N7].

### 4.2 Reader: P0 [N4]

- Atlas-owned virtualized viewport: only visible and nearby pages are rendered; memory stays bounded on 2,000+ page books.
- Continuous and single-page modes, facing and cover-page spreads, reading direction independent of UI language.
- Free zoom, actual size, fit page/width; exact page jump; page labels separate from page numbers; optional academic page offset.
- Correct rotation, crop/media boxes and mixed page sizes.
- Tabs with bounded resources; session restore (on by default since 2026-12-10; never stores passwords).
- Navigation panel: Outline · Pages (thumbnails) · Bookmarks · Annotations (from N6).
- Text selection and copy, cancellable document search, internal and external links, Back/Forward history.
- Focus/full-screen reading with a discoverable exit; per-book position and zoom remembered.
- Foxit's ribbon tools for reading: Hand, Select text, SnapShot, Zoom (marquee, zoom to), Fit Visible, AutoScroll, Reverse View (right-to-left page order), page display buttons, Word Count [N4.4–N4.5, implemented 2026-11-02].
- Image-only PDFs read normally, with an honest "no text layer" state. There is no OCR.
- Offline safety: no document JavaScript, launches or remote fetches; external links need explicit confirmation.

### 4.3 Bookmarks and outlines: P0, the signature feature [N5]

- Unlimited practical depth, duplicate names under different parents, Arabic/Urdu/mixed-direction titles, full breadcrumbs, exact destinations, reveal current section.
- Complete editing: create, rename, delete, edit destination, move, reorder, nest/unnest, undo; full keyboard and screen-reader operation.
- Storage states shown honestly: **Embedded · Local only · Pending embed · Local override · Locally hidden · Conflict**.
- Restricted, read-only, signed, locked and offline PDFs remain bookmarkable locally; work can be embedded later, or saved as a copy.
- External changes are detected and reconciled, never overwritten.
- Safe save: temporary write → validate → backup → replace → reopen → only then "Embedded".
- Lossless versioned `.atlas-bookmarks.json`, plus Markdown and CSV export (all, subtree or local-only); import with preview and append/merge/replace/local-only modes.
- 10,000-bookmark search and navigation under 100 ms p95.

### 4.4 Ink and annotations: P1 [N6]

- Low-latency pen with pressure where the hardware supports it reliably; freehand highlighter; text highlight, underline and strikeout on real text.
- Color, opacity and width presets; stroke and partial erasing; lasso/rectangle selection; move, resize, copy, duplicate and delete; undo/redo.
- Typed notes, sticky notes, and line/arrow/rectangle/ellipse markup.
- Annotation list with search, filter, jump and edit; show/hide without deleting.
- Standard PDF structures that reopen correctly in an independent reader; local fallback for protected files.
- Annotation export as versioned JSON (lossless, re-importable) and Markdown (readable report).
- Physical pen tests: stylus-button eraser, palm/touch separation, and a recovery budget after a crash.

### 4.5 Everyday tools: P1 [N7]

- Printing: printer choice, preview, page and label ranges, copies, orientation, paper size, scaling, grayscale. The source file stays byte-identical.
- Covers: generated from page one, with correct cache invalidation and a fallback for locked or offline books.
- Book details panel that separates PDF values from Atlas-local values; selected metadata editing with preview through the N5 safe-save path.
- Library name source preference: **Book title** (default) or **File name**. Book-title mode uses an explicit user-edited Atlas title, otherwise usable embedded title, otherwise filename stem. File-name mode always uses the filename stem. Show the other distinct name and author in details; keep extension in the format badge/details. Display preference changes never rename files or write PDF metadata.
- Keep three separate actions: edit Atlas-local book details; preview/save permitted metadata into the PDF; rename the physical file with its extension protected. Explain the scope before applying and preserve research identity. Missing, corrupt, source-program and generic metadata must have tested fallbacks. Existing profiles receive an explicit migration rule and can choose either display mode.
- Sort (filename, title, author, last opened), filters with one-step clear, safe filename rename separate from metadata editing.
- Local collections and tags that never move or delete files.
- **Reading aids for scanned books** (learned from Librera, [study](docs/research/LIBRERA_READER_STUDY.md)): view-only crop margins; split two-page scans at the detected gutter (right page first for right-to-left books); a page offset for books without printed page labels; a scan readability filter (contrast, brightness, thicker text); reading direction and page display remembered per book. All view-only: the PDF never changes and research stays on the source page.
- Windows integration: Open With, drag and drop, clipboard, long and Unicode paths, and no lost work when Windows shuts down or the session ends.
- Preferences window like Foxit's (searchable category list; Ctrl+K): General · Languages · Skins · Page Display · Reading · Accessibility · History · Documents · Commenting · Print · Security · Library (Atlas) · Backup (Atlas). Quick Access Toolbar customization; Set as default PDF reader; offline User Guide (F1) and Command Line Help.
- Privacy-safe rotating logs; a diagnostic bundle the user generates and previews.

### 4.6 Backup and migration: P0 before stable [N8]

- Versioned Atlas backup of local research (overlays, tombstones, notes, tags, collections, favorites, progress, folders, identity links, settings). Books are excluded by default.
- Restore with preview, validation and explicit unresolved books; never relink by filename alone.
- Read-only, repeatable import from the old Flutter app's profile; the old data is never modified.

### 4.7 Cross-cutting: P0 [every stage, qualified in N9–N10]

- **Interface:** English (default), Arabic and Urdu, switchable live and remembered; every string translated in all three; mirrored right-to-left layout for Arabic and Urdu; Urdu shown in Nastaliq (Noto Nastaliq Urdu), Arabic content in Naskh; bidi isolation for paths, file names and mixed text; localized digits and dates where the language expects them, without ever changing stored data.
- **Content in any language:** every text field, bookmark, note, tag, annotation and search box accepts any Unicode script through the Windows keyboard/IME, stores it byte-exact, renders it with system font fallback, and searches it with a documented per-script normalization (Arabic/Urdu letter variants, diacritics, tatweel; case folding for Latin).
- Keyboard-only operation for every core task; Narrator/UI Automation names, roles and states; visible focus; 100% and 200% scale; high contrast; reduced motion; never color alone.
- Performance budgets from [QUALITY.md](docs/QUALITY.md) met on named hardware.
- Installer, upgrade and uninstall that never delete books or research; optional, user-confirmed default PDF reader [installer from N5/beta.3, ADR-0011; signing and upgrade qualification N11].

## 5. After 2.0 and never

**Owner direction (2026-11-01): Atlas will cover every feature of Foxit PDF Editor at some point.** What a reader and research tool needs is in 2.0 (sections 4.1–4.7); everything else is planned in eleven after-2.0 tracks, each a `2.x` release line with its own review ([AFTER_2_0.md](docs/AFTER_2_0.md)); the command-by-command map is [FOXIT_PARITY.md §3](docs/FOXIT_PARITY.md#3-complete-foxit-feature-catalogue-and-atlas-plan):

- **A Reading Plus:** tab groups and split view, reflow and Text Viewer, read aloud (Arabic/Urdu sentence-aware), rulers/guides, loupe/magnifier, compare, page transitions, multiple windows, bookmarks ribbon, offline dictionary lookup
- **B More formats:** EPUB · CBZ/CBR · DRM-free AZW3/MOBI/PRC · KFX feasibility · DjVu feasibility
- **C Pages, Create, Convert:** all Organize commands, watermark/header/footer/Bates, create and combine, export to images, text, Office and HTML
- **D Edit and rich annotations:** text/object/image editing, links, cross references, articles, stamps, measure, attachments, layers, 3D and multimedia
- **E Forms:** filling, authoring, form data, sandboxed JavaScript
- **F Protect and Sign:** redaction, sanitize, encryption, Fill & Sign, digital signatures and validation
- **G OCR, accessibility authoring, standards:** offline OCR (English/Arabic/Urdu), autotag and checker, PDF/A, preflight, optimizer
- **H Automate and customize:** Action Wizard, batch, ribbon/shortcut customization, portfolio, binder, Windows/Office integration, signed plug-ins
- **I Review and share:** e-mail, shared-folder and e-mail reviews, Tracker, comment status
- **J Connected (opt-in):** cloud places, document-management systems, e-signature services, rights management, on-device-first assistants, updates, sync through a synced folder, OPDS catalogues
- **K Platforms:** Android → Linux → macOS → iOS/iPadOS

Until those ship, 2.0 shows honest "not supported yet" states, for example for forms, XFA, attachments and signatures (detected but not validated).

**Never:** password cracking, removing restrictions without the owner password, DRM bypass, hidden telemetry or uploads without consent, unsigned or unsandboxed executable plug-ins.

## 6. What "excellent" means for 2.0

"Perfect" is not a measurable goal, so Atlas uses these. 2.0 ships only when **all** are true:

1. Every P0/P1 item above is Accepted by the owner.
2. No known path loses research or silently changes a user's PDF.
3. Protected, signed, read-only, offline and conflicted PDFs have tested behavior.
4. Speed budgets pass on named hardware: first page, scrolling, search, 10k bookmarks, ink latency, memory on 2,000-page books.
5. Embedded bookmarks and annotations round-trip in an independent PDF reader.
6. The English/Arabic/Urdu × keyboard × Narrator × 200% × high-contrast matrix has no untested core workflow, and the any-script content corpus round-trips exactly.
7. The design review in [DESIGN.md](docs/DESIGN.md) passes on every screen, in every state, in both languages and themes.
8. Backup/restore and legacy migration are proven on clean profiles.
9. Install, upgrade and uninstall preserve user data; licenses, notices and SBOM are complete.
10. Side-by-side comparisons on the same files show Atlas at least matching Foxit/Acrobat/SumatraPDF on its core tasks, and leading on bookmarks, safety and Arabic.

## 7. Competitive references

**Owner decision (2026-11-01, second): Atlas reproduces Foxit PDF Editor's workspace** ([ADR-0007](docs/decisions/ADR-0007-foxit-workspace-parity.md)): title bar with Quick Access Toolbar, ribbon tabs and grouped commands, fixed-width document tabs with the Library as the first tab, left navigation rail (F4), status bar, File page, Preferences window, skins and Touch mode, at Foxit's measured sizes and with Foxit's shortcuts. Atlas keeps its own icons (Fluent, MIT), colours and name, and never extracts anything from Foxit's program files.

Every Foxit command is mapped to an Atlas stage in **[docs/FOXIT_PARITY.md](docs/FOXIT_PARITY.md)**: what lands now, what lands before 2.0 (reader, bookmarks, annotations, everyday tools, accessibility), and **everything else in after-2.0 tracks A–K** (organize, create/convert, editing, forms, OCR and accessibility authoring, protect and sign, automation, review and share, opt-in connected features). Only bypasses, cracking and hidden data collection are never built.

Where Atlas goes further: **Arabic and Urdu interface languages** (Foxit ships neither), the Library as a research home, deep local-fallback bookmarks, and honest storage states.

Other products we learn from:

| Product | What it teaches | Atlas response |
|---|---|---|
| Acrobat | Security, signatures, annotation interoperability | Match safety expectations; never bypass |
| Foxit | Responsive desktop reading, complete bookmark editing | Equal editing depth plus local fallback |
| SumatraPDF | Instant startup, minimal friction | Startup and simple reading are measured from N1 |
| Xournal++ | Pen-first feel, separate local layer | Live ink never waits on PDF saving |
| Librera | Reading aids for scans (crop, split, page offset), read aloud, sync without a server, engine self-test ([study, 2026-11-30](docs/research/LIBRERA_READER_STUDY.md)) | Adopt the ideas, never the code (GPL/AGPL); Arabic/Urdu done properly |
| Okular | Library flow, open multi-platform reading | A research library, not a file picker |

At the end of each stage we run the same tasks on the same files in a relevant mature product and record version, task, result and what Atlas must improve. Comparisons never become marketing claims without measurements.

## 8. Main risks

| Risk | Level | Guard |
|---|---|---|
| Silent PDF or research corruption | Critical | Safe-save pipeline, preservation tests, failure injection, local fallback |
| Overwriting a file changed by another app | Critical | Revision check before every write; reconcile instead |
| Research attached to the wrong copy | Critical | Guarded identity ([ADR-0005](docs/decisions/ADR-0005-document-identity-and-reconciliation.md)); no filename-only matching |
| Licensing mistake (Qt LGPL, fonts, codecs) | Critical | Admission checklist, notices/SBOM every release |
| Scope creep delaying 2.0 | High | **Focused 2.0** (section 5); new ideas go to [AFTER_2_0.md](docs/AFTER_2_0.md) |
| UI stalls or memory blow-up on long books | High | Thread rules, virtualized viewport, budgets, 2,000-page memory series |
| Arabic/RTL or accessibility retrofitted late | High | Required at every stage, not only N9 |
| Windows assumptions leaking into the core | High | Ports/adapters; storage references, not paths |
| Owner review becoming a bottleneck | Medium | One batched review per stage with a short plain-language guide |
| Docs drifting from code | Medium | One status marker, automated link/status check in CI |

## 9. Decision log

| Date | Decision |
|---|---|
| 2026-09-22 | Native C++23 + Qt Quick replaces Flutter ([ADR-0001](docs/decisions/ADR-0001-native-stack.md)); N0 and N1 accepted |
| 2026-09-27 | Qt PDF 6.10.3 for reading/rendering and qpdf 12.4.1 CLI for structure/security/writes ([ADR-0004](docs/decisions/ADR-0004-pdf-engine-responsibilities.md)); N2 and N3 accepted |
| 2026-09-27 | Scope was expanded to multi-format and offline editing before 2.0 (now superseded) |
| 2026-09-28 | `2.0.0-beta.1` released; N4 started |
| **2026-12-22** | **Updates without a word, and questions that can be turned off.** Owner: updates "should happen silently … in the bg", and windows that come back need "don't ask again". Atlas downloads and installs a new version by itself, at closing ([ADR-0011](docs/decisions/ADR-0011-installer-updates-default-app.md), section of this date). The Welcome window, the first save and web links have the choice, and Preferences brings each question back. |
| **2026-11-01** | **All Foxit features, Atlas logo colours.** Owner: cover every Foxit PDF Editor feature at some point, using the owner's Foxit UI reference package (menus, dialogs, modules, plug-ins, skins, runtime screenshots). FOXIT_PARITY §3 now catalogues all of them; AFTER_2_0 is reorganized into tracks A–K; items previously "never planned" (Office conversion, OCR, measuring, 3D/multimedia, JavaScript, review/share, cloud, assistants) are planned, connected ones opt-in. **Atlas's main colour is built from its logo** (Atlas Blue, navy, cyan) instead of green; Foxit's neutral greys stay |
| **2026-11-01** | **Foxit workspace parity** ([ADR-0007](docs/decisions/ADR-0007-foxit-workspace-parity.md)). Owner: copy Foxit's UI/UX as exactly as possible so Atlas never looks like a generic AI app. Layout, measurements, command placement and shortcuts follow Foxit; icons, colours and brand stay Atlas's. Foxit's features are staged in [FOXIT_PARITY.md](docs/FOXIT_PARITY.md): necessary ones before 2.0, others after. Offline OCR, image/text export and stamps move from "never" to after-2.0 candidates. Supersedes the "concepts only, slim command bar" decision of the same morning |
| **2026-11-01** | **Trilingual interface and any-language content.** English (default), Arabic and Urdu UI ship complete in the first version; all user content accepts any language. **Foxit concepts adopted** (section 7) for familiarity and accessibility, with Atlas's own visual design. **UI revamp moved forward** to N4.3 so every later reader feature is built into the new workspace |
| **2026-11-01** | **Focused 2.0.** EPUB/comics/Kindle, PDF editing tools (E1–E5), form filling, side-by-side, reflow view and read-aloud move after 2.0. **Batched owner reviews:** one review per stage instead of per sub-stage. **Docs consolidated:** 35 reference files in `docs/` became 9 plus an index, and `INFO.md` was merged into README/CHECKPOINTS; the previous set is kept unchanged in [docs/history](docs/history/README.md) |
| **2026-11-02** | **N4 build complete; small items moved.** N4.4 and N4.5 are implemented. Items that write files or need later features moved with named owners: Open a Copy, image menu, Destinations panel, single-key accelerators, Preferences → Full Screen/Reading → N7; search in comments → N6; >8,192 px tiling, tagged reading order, one shared PDF copy → N10. Reason: keep N4 read-only and reviewable now ([CHECKPOINTS.md](CHECKPOINTS.md)). |
| **2026-11-02** | **DerekSol is the publisher; N4 merged before review.** Owner: the software is built by DerekSol and should say so (executable details, About, repository); the repository becomes private; merge N4 into `main` now that its build is complete and delete the stage branch. The review gate stays: `2.0.0-beta.2` is tagged only after `N4 PASS`. Code signing (to remove "Unknown publisher") needs a DerekSol certificate, planned with N11. |
| **2026-11-02** | **N4 Accepted; `2.0.0-beta.2` released.** Owner `N4 PASS`, accepting the open items listed in [N4 acceptance](docs/baselines/N4_ACCEPTANCE.md) as carried forward. N5 starts. |
| **2026-11-03** | **Bookmark overlay format** ([ADR-0008](docs/decisions/ADR-0008-bookmark-overlay-and-location-envelope.md), Proposed until `N5 PASS`). The overlay lives in the profile database (schema 5) with explicit storage states, a base snapshot of the PDF outline, tombstones and a versioned text location envelope. Reason: one consistent snapshot for backup, foreign keys to document identity, and SQL-enforced "no false Embedded". |
| **2026-11-03** | **Review builds only on request.** Owner: build and upload the review package only when asked (Windows CI → Run workflow), not on every push; N2 workflows upload evidence only on failure or by hand. Reason: the account's artifact storage filled up (about 300 MB per push). |
| **2026-11-03** | **What Save writes into the PDF** ([ADR-0009](docs/decisions/ADR-0009-outline-safe-save.md), Proposed until `N5 PASS`). Save makes the PDF outline the tree the reader sees (Atlas-only, pending and changed bookmarks are written; untouched PDF bookmarks stay byte-identical in meaning); a PDF bookmark deleted in Atlas stays in the PDF unless the save preview's removal is ticked; notes and tags stay in Atlas. Reason: Foxit users expect Ctrl+S to keep what they see, and Atlas never deletes the PDF's own work by accident. Owner may switch the default to "embed only on request". |
| **2026-11-03** | **Atlas bookmarks file, schema 1.0.0** ([docs/formats/atlas-bookmarks.md](docs/formats/atlas-bookmarks.md), JSON Schema and fixtures; final with `N5 PASS`). The one lossless bookmark export: nested bookmarks with exact titles, notes, tags and location envelopes; storage state as provenance; document hints that never bind a file. Readers accept 1.x and ignore unknown members; a newer major is refused; a damaged file is refused whole. Markdown and CSV are export-only conveniences. Imports are always Atlas's own bookmarks until saved. |
| **2026-11-03** | **Quick Access Save moves to N5.4; Auto Create Bookmarks is N5.3 slice 4.** Save has nothing to do until safe save exists (no PDF writes before N5.4), so a Save button would be dead; Undo/Redo ship now for bookmark edits. Auto Create needs heading detection with a preview, so it gets its own slice. |
| **2026-11-30** | **Ideas adopted from Librera Reader** ([study](docs/research/LIBRERA_READER_STUDY.md)). Owner: study Librera and adopt what fits; learn its approach, never its code (GPL-3.0 / MuPDF AGPL-3.0). Before 2.0 (N7, view-only): crop margins, split two-page scans, page offset when a PDF has no printed labels (this brings back the N4 "academic offset" for scans only; printed labels still come first), scan readability filter, per-book reading direction. N10: local compatibility check of the owner's library. After 2.0: read-aloud details (Track A, C11), bookmarks ribbon and offline dictionary (A5, A6), EPUB text-anchor locations and engine candidate (F1), DjVu feasibility (F5), folder of images as a book (C2), sync through a synced folder and OPDS (J6, J7). N5 scope unchanged. |
| **2026-12-06** | **Update to beta 3 (`2.0.0-beta.3.1`) and update-check default.** Owner: defects found in the installed beta 3 are repaired as an update to beta 3, not a new stage; installed copies must be offered it. Update checks default to every 3 days with Every day / Every week / Never ([ADR-0011](docs/decisions/ADR-0011-installer-updates-default-app.md) amended). Any PDF opened in the reader is a book without adding its folder; missing and offline books are shown as such and never purged. |
| **2026-11-30** | **Installer, in-place updates and default PDF reader from beta.3** ([ADR-0011](docs/decisions/ADR-0011-installer-updates-default-app.md), Proposed until `N5 PASS`). Owner: every stage release (beta.3 onwards) ships a Windows installer as well as the zip; a newer installer updates the installed Atlas instead of a reinstall; setup offers to make Atlas the PDF reader and lists it in Settings → Apps with DerekSol's details; Atlas asks on first start with a one-click button. Windows requires the user to confirm the default, so the button opens Atlas's Default-apps page. Update checks happen only when asked or turned on (offline by default). Installers and releases are built **only at stage end** or for a requested review build, never per step. Moved forward from N11; N11 keeps signing and upgrade qualification. |
| **2026-12-05** | **N5 Accepted; `2.0.0-beta.3` released** with the first installer. The owner reviewed build `cf3f49d` on his PC and accepted the stage in his own words, with the open items in [N5 acceptance](docs/baselines/N5_ACCEPTANCE.md) carried forward. ADR-0009, ADR-0010 and ADR-0011 are Accepted. N6 is next and has not started. |
| **2026-11-07** | **Screen readers on Qt 6.10** ([ADR-0010](docs/decisions/ADR-0010-screen-reader-interfaces.md), Proposed until `N5 PASS`). Keep Qt 6.10.3 and fix Narrator's tree state, list focus and dialog names through Qt Quick's private accessibility API instead of upgrading to 6.12 now. Reason: 6.12 fixes only the tree state and would re-open the pinned PDF engine qualification. |
| **2026-12-10** | **Annotation model and route into the PDF** ([ADR-0012](docs/decisions/ADR-0012-annotation-model-and-pdf-route.md), Proposed until `N6 PASS`). One model for every N6 type in page fractions, the bookmark storage states (deleting a PDF annotation removes it on the next save, as Foxit does), an editing engine with undo, storage in the profile database, and the N5 safe-save route through qpdf JSON. N6 runs in five sub-stages: core, store and reading, live ink, markup/notes/shapes with the Comment tab, saving. |
| **2026-12-10** | **Design correction before more features (owner directive).** The owner found Atlas built as separate pieces instead of one Windows application that follows Foxit: Preferences as an overlay, boxed and oddly named settings, misaligned Urdu bookmarks, and reopen-last-session and reading position not working. N6 pauses after its UI-free core for N6.R: Preferences becomes a separate owned window with staged OK/Cancel/Apply, the bookmark tree and terminology are fixed ([TERMINOLOGY.md](docs/TERMINOLOGY.md)), window types are chosen by rule ([DESIGN.md §5.1](docs/DESIGN.md#51-window-types-owner-directive-2026-12-10)), session restore and reading position work and are on by default, and every other screen is audited ([ledger](docs/baselines/DESIGN_AUDIT.md)). Screens are now rendered and reviewed from a Linux build of the same source on every change, not only in CI. |
| **2026-12-10** | **One font for Arabic and Urdu; DerekSol colours.** The owner compared the Urdu screens with Foxit and rejected three fonts on one screen, Nastaliq's cut-off labels and the Naskh font's broken final ہ. Arabic and Urdu now use one bundled sans font, Atlas Sans Arabic (Noto Sans Arabic with a Segoe UI-like line height), everywhere; Naskh and Nastaliq are removed ([ADR-0013](docs/decisions/ADR-0013-one-arabic-script-font.md)). The bookmark tree places titles and sizes text as Foxit does, with A+/A-, Ctrl+wheel and pinch. At the owner's request the default skin uses DerekSol's colours. |
| **2026-12-10** | **No AI slop, as a standing rule.** The owner ruled that nothing in Atlas may read or look machine-made: app text, design, code, docs or commits. AGENTS.md section 8 states the rule; `tools/docs/check-human-writing.py` runs in CI and as a commit hook; the existing text was cleaned. |
| **2026-12-22** | **Real products decide, earlier claims are checked again.** Owner: "check foxit reader for anything you want to make sure or see what and how real products work rather than making ai slops"; the plans "may have missed many thigns and made up some ai lsop as well"; "upgrading on them isn't bad the thing is where thigns look ai slop rather than better". He also asked for a study of Xournal++. Foxit was used and recorded in [parity 3.8.1](docs/FOXIT_PARITY.md); the Xournal++ study is 3.8.2. Work already marked done was reviewed again, and the faults found are listed in the changelog. |
| **2026-12-22** | **New application icon ("Doorway").** The owner chose it and supplied the files; it replaces the icon of 2026-09-27. See `assets/branding/README.md`. |
| **2026-12-22** | **N6 covers more: at the level of Foxit or better, N1 to N6.** Owner: "foxit has amazing features and i think 500 just in comments so don't settle on just one or two , we are here not to just compete but surpass those editors/readers", and "all categories before and until n6, but on the same or better levels, no less else rejections". Squiggly, callout, polygon, polyline, cloud, fills, dashes, line ends, fonts and arranging move from Track D to N6. Reading, search, bookmarks and the Library are compared feature by feature, and what is missing is built before N6 is offered. |

Every change to scope, priority or release gates is added here with its reason.

## 10. Where things live

| Need | Document |
|---|---|
| Status, stage tasks, tests, review gates | [CHECKPOINTS.md](CHECKPOINTS.md) |
| Look, feel, accessibility, Arabic/RTL | [docs/DESIGN.md](docs/DESIGN.md) |
| Foxit layout measurements and feature map | [docs/FOXIT_PARITY.md](docs/FOXIT_PARITY.md) |
| Layers, threads, engines, stack | [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) |
| Document safety, data formats, security | [docs/DATA_AND_SAFETY.md](docs/DATA_AND_SAFETY.md) |
| Tests, evidence, speed budgets | [docs/QUALITY.md](docs/QUALITY.md) |
| Branches, commits, releases | [docs/WORKFLOW.md](docs/WORKFLOW.md) |
| Building | [docs/BUILDING.md](docs/BUILDING.md) |
| Libraries, tools, licenses | [docs/DEPENDENCIES.md](docs/DEPENDENCIES.md) |
| After 2.0 | [docs/AFTER_2_0.md](docs/AFTER_2_0.md) |
| Rules for coding agents | [AGENTS.md](AGENTS.md) |

## N1–N5 repair implementation, 2026-11-04

Explicit recovery can retain the current PDF after preserving both versions; independent
signed-fixture verification and a real Windows navigation memory series qualify that
repair without adding a signing feature or changing engines.
Recovery uses a versioned journal beside profile backups, not a destructive database
migration. Bookmark exchange uses the existing worker and an isolated editor snapshot;
the published exchange format stays 1.0.0. Ambiguous external matches are held without
guessing. The owner requested a runnable inspection build while engineering closure
continues. Its version is `2.0.0-beta.2-n5-review.3`; this does not accept N5, authorize
N6, or authorize merging PR #8. See the [closure ledger](docs/baselines/N1_N5_CLOSURE.md).

The integrated audit also repairs cyclic outline loading and rotated destinations.
The owner requested local verification after GitHub refused to start Actions for
account billing reasons. Local evidence does not turn unavailable cloud checks or
unverified Narrator, real display settings and physical media faults into passes.

Owner clarification 2026-11-04: Arabic/Urdu readability, common software wording, and measured Foxit context-menu/dialog/control sizing are mandatory repairs of existing N1–N5 UI before N5 completion. See DESIGN.md and closure items UI-LANG-01/UI-SIZE-01; no later-stage features are authorized.

2026-11-04 owner clarification: library name display must be selectable, defaulting to the internal book title rather than forcing filenames. N7 owns the preference and details/rename actions alongside library covers. N3 acceptance explicitly deferred covers; N4 page thumbnails are separate. Current N5 behavior remains filename-first until that planned implementation.
