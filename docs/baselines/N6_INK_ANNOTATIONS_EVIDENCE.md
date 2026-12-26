# N6 Ink and Annotations: Evidence Ledger

<!-- atlas-status: N6|accepted -->

Evidence for N6 ([ROADMAP.md](../ROADMAP.md#n6--ink--annotations-200-beta4)); contract in [DATA_AND_SAFETY.md](../DATA_AND_SAFETY.md). Entries are added as work lands; statuses use Planned · Implemented · Verified · Accepted · Released.

## Start (2026-12-05)

- The owner accepted N5 on 2026-12-05; see [N5 acceptance](https://github.com/AbubakarYasir/Atlas-Reader/blob/v2.0.0-beta.4/docs/baselines/N5_ACCEPTANCE.md). `2.0.0-beta.3` is released from `main`.
- No N6 work has started. The stage branch is opened from `main` when it does; its first sub-stage is set in CHECKPOINTS before any code.

## N6.1 Annotation core (2026-12-10)

- Stage branch `native-v2-n6-ink-annotations` opened from `main` at `212edfb`. Sub-stages set in CHECKPOINTS; decisions in [ADR-0012](../decisions/ADR-0012-annotation-model-and-pdf-route.md).
- **Implemented** (`src/core/annotations`, pure C++): the annotation model for every N6 type; `PageGeometry` (page fractions to PDF user space and back for `/Rotate` 0/90/180/270, offset crop boxes, any multiple of 90 normalized); `InkGeometry` (simplify with pressure kept per point, hit tests in points for ink, markup, notes, lines, rectangles and ellipses, partial eraser that cuts strokes where it passes, whole-stroke eraser, lasso and rectangle selection, move limited to the page, resize); `AnnotationEditor` (add, delete, move, resize, style, note text, show/hide, duplicate, erase, undo/redo with 500 steps, storage-state rules).
- **Tests:** `atlas_annotation_core` (rotation corners and round trips, eraser leaves nothing inside its radius and keeps untouched ends exactly, deleted PDF annotations come back with undo in drawing order, read-only and conflicted annotations refuse edits, NaN, off-page points and invalid UTF-8 refused, Arabic note text kept byte for byte, history cap). Passed locally with GCC 13 (`-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror`) and with AddressSanitizer and UndefinedBehaviorSanitizer. Windows Debug/Release CI: pending at the branch head.
- Not yet: storage, reading the PDF's annotations, any screen. N6.1 has no UI, so no rendered review applies.

## N6.R Product design correction (2026-12-10)

- Owner directive: stop adding features until Atlas behaves and reads like one Windows application that follows Foxit. Findings, causes, fixes and checks are in the [design audit](https://github.com/AbubakarYasir/Atlas-Reader/blob/v2.0.0-beta.4/docs/baselines/DESIGN_AUDIT.md) (D-01 to D-12 and D-15 to D-18 implemented; D-13 and D-14 open).
- Rendering: Atlas now builds on Linux with Qt 6.10.3 from the same source, and each changed screen is rendered offscreen to PNG in English, Arabic and Urdu, light and dark, before it is committed. A run with `--screenshot-file` now also saves each secondary window (Preferences) as `<name>-<objectName>.png`.
- Tests: `atlas_app_preferences` (positions reload as numbers), `atlas_reader_controller` (restore last session on by default; the front tab comes back in front). Windows Debug/Release CI pending.
- Fonts (D-08, ADR-0013): Atlas Sans Arabic replaces Atlas Naskh and Atlas Nastaliq. Rebuilt twice from the pinned sources with byte-identical output (SHA-256 in `assets/fonts/README.md`). `atlas_interface_fonts` checks both weights and a line of 1.40–1.50 em; `check-ui-coverage.py` passes for every Arabic and Urdu string. Rendered: the ribbon in EN/AR/UR fits two-line labels; the bookmark tree shows "فہرست", "اللہ" and "کربلاء کا دن" correctly shaped in one font.
- Bookmark text size and DerekSol skin (D-15, D-16): `atlas_app_preferences` covers the default size, the cap, persistence, DerekSol as default and the move of a beta.3 colour. Rendered at 14 and 19 px, light and dark. Touchpad pinch and Ctrl+wheel are not testable offscreen: Windows check pending.

## N6.2 to N6.5 and the wider scope (2026-12-22 and 2026-12-23)

Statuses: every sub-stage is **Implemented**. Nothing here is Accepted; that needs the owner's `N6 PASS`. Machine: Windows 11 Home, Core i7-14650HX, 16 GB of memory, 144 Hz screen at 100%, Release build unless a line says otherwise.

**What was compared**

- Foxit PDF Editor 2026.1.1 was used by hand on copied test files, beside its manual and its command lists. 332 dated pictures of it are kept, with 21 of Xournal++ and 202 of Atlas from the same sessions. The study lists 1,333 commands, settings and behaviours for comments, reading and the shell, each marked better, equal, behind or later stage. Rows that stay open have a reason or a named stage.
- Xournal++ was used by hand for pen, eraser, selection and shapes. Behaviour only: its code is GPL and none of it is used.

**Tests**

- 129 test programs and runs of the real app pass in Release, and the same in Debug. The real app is opened on 21 screens and any interface error fails the run.
- The whole program is used as a person uses it (`atlas_whole_app_*`): 31 sittings that find things by the names a screen reader speaks, from marking and saving to closing in the middle of a note, odd file names, two books at once and 19 difficult PDFs. In the damaged, locked, restricted and signed ones not one byte changed. All sittings also ran at 150% and 200%.
- A hurried user who clicks and types at random, in three languages, in light and dark, with touch and small windows. Each fault it found is fixed.
- All 47 menus were opened and looked at in three languages.
- The accessibility sweep reads 21 screens in English, Arabic and Urdu from the accessibility tree and passes. A wider sweep of 176 states in each language found one window without a name, now fixed.

**Saving, tried hard**

| Check | Result |
|---|---|
| Copies of real books, each given every kind of comment and saved | 212 saved with every other object unchanged, 0 failed, 30 refused because the PDF forbids changes, 13 too large for the check |
| The same kind of save read by programs that share no code with Atlas | 119 of 119 open in MuPDF and PDF4QT with the same pages and look; all 80 comments on page 1 are read; nothing had to be repaired |
| Foxit | Opens Atlas's comments, replies, statuses, groups, FDF, XFDF and bookmark XML as its own; Atlas imports Foxit's whole |
| Random editing with undo, save and reopen | 400 sessions with 71,338 edits; 400 saves of real books. Every fault found has a test |
| Atlas ended without warning while it worked | 300 times, 1,500 stored things, none lost |
| Damaged PDFs | 1,000 different ones: 422 opened, 578 refused with a message. No crash, no hang |
| Damaged library files | 1,000 opened: no crash, no hang |
| Address checker over all test programs | No memory fault |

**What was promised and what proves it** (the Automated QA list in CHECKPOINTS)

| Promised | Proof |
|---|---|
| Places on rotated, cropped and zoomed pages | `atlas_annotation_core` checkPageGeometry (every `/Rotate`, a crop box away from the corner); `atlas_annotation_tools` checkTurnedAndZoomed; `atlas_annotation_paint` checkTurnedPages; `atlas_annotation_save` with turned and cropped pages |
| Each page keeps to itself | `atlas_annotation_tools` checkAcrossPages, checkOverTwoPages |
| Moving the page never draws | `atlas_annotation_tools` checkStylus (a finger and a resting hand), checkSpace |
| Undo chains | `atlas_annotation_core` checkUndoKeepsDrawingOrder, checkJoinedSteps, checkRevert; 400 random sessions |
| Nothing lost in a crash beyond the stroke under the pen or words still being typed ([rule](../DATA_AND_SAFETY.md)) | `atlas_killed_app`: ended 300 times; `atlas_annotation_store` checkCrash; `atlas_annotation_save` checkKilledSaves |
| Written and read back, everything else kept | `atlas_annotation_save` checkEveryKind, checkOnlyWhatChanged, checkRandomSaves; 212 real books |
| Independent readers | MuPDF, PDF4QT and Foxit, in the table above |
| JSON round trip | `atlas_comments_model` checkImport |
| The book unchanged when a flattened copy is made | `atlas_annotation_save` checkCopies compares the book's SHA-256 before and after |

**Speed and size**

| What | Measured |
|---|---|
| Book of 5,000 pages with 10,000 comments and a drawing of 100,000 points | First page 2.3 s, one more line under 1 ms, stored in 1.9 s, saved to the PDF in 28 s while the window never waits longer than 26 ms, at most 863 MB |
| Start, against 2.0.0-beta.3.1 on the same PC (Release, 1920 x 1080 at 144 Hz, Core i7-14650HX, 16 GB, own profile, medians of 6 warm starts) | First frame 540 ms with no book (beta 3.1: 562) and 754 ms with a 137-page book open (beta 3.1: 684). The target is under 800 ms |
| A common word in that book | Found everywhere in 13.5 s |
| A common word in a book of 457 pages | 1.1 s |
| Arabic and Urdu books made with Word: 236 of the owner's, up to 60 pages of each, letters of 21 common words read rightly | 91,254 by the engine alone, 161,868 with the letters put right, 169,245 with the vowel signs beside their letters. Signs torn from their letter: 503,436 before, 81,653 after. Making the copy takes 1.1 s (median) after the bookmarks are shown, up to 4.2 s for nine books of ten, 34.6 s at most, with three books at once. Run of 2026-12-26 |
| Start with the window maximised, on a PC with 2,173 font families | First picture after 0.60 s, before 2.5 s; with eight books open again 0.95 s, before 2.6 s (2026-12-26, `startms.py`, two to three starts each) |
| A busy computer: 24 cores, each kept busy by another program | A book of 20 pages opens in 0.7 to 0.9 s; at low priority, as before, 10.5 s. A book of 400 pages: 1.9 s, before more than 20 s; the window never stood still for longer than 12 ms. On two cores nothing got slower that a reader notices (longest stop 7 ms). With only four or two cores, all of them busy, the book opens in 1.0 to 1.5 s. Not measured on Windows Server, which shares its time in another way |
| Sharpness of a page: the same words at the same size (page 1,820 pixels wide), strength of the edges | Foxit 77.2, Atlas before 66.6, Atlas now 77.7. A test compares the page on the screen with the engine's own drawing, pixel by pixel, at five zooms and at 125% Windows scaling |
| 1,000 books opened and closed in one run | Handles 265 to 267, threads 16 to 17, memory 17 to 54 MB |

**Faults these checks found, now fixed and tested**

- A note, a reply or a bookmark's name opened from a menu lost the keyboard a moment later, and the rest of the words were taken as tool letters.
- The arrow keys in the File page could freeze Atlas; *Add Note Here* and *Check for Updates* did nothing.
- The Comments panel could freeze the window for good while its width was changing.
- A deleted answer could come back after a save, and a status set by two people could block one.
- A half-written file could stay beside the book after a crash.
- A locked Arabic or Urdu book whose objects are packed together, as most programs write them, was read with torn words. A made-up PDF of 184 KB could fill the memory.
- Close was grey in the menu of the title bar, and Alt+Space offered neither Minimize nor Maximize. The flags that made a maximised start fast had taken them away.
- Preferences forgot its page when OK was given with Enter from the list of pages.
- Some damaged PDFs kept the spinner turning and Atlas could not be closed.
- A library file damaged in one part went unnoticed.

**Not checked yet**

- A real pen, a touch screen and Narrator: these need the owner.
- Windows contrast themes on the real desktop, and the installer built from this branch (CI compiles it).
