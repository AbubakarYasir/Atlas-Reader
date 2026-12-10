# N6 Ink and Annotations: Evidence Ledger

<!-- atlas-status: N6|in-progress -->

Evidence for N6 ([CHECKPOINTS.md](../../CHECKPOINTS.md#n6--ink--annotations-200-beta4)); contract in [DATA_AND_SAFETY.md](../DATA_AND_SAFETY.md). Entries are added as work lands; statuses use Planned · Implemented · Verified · Accepted · Released.

## Start (2026-12-05)

- The owner accepted N5 on 2026-12-05; see [N5 acceptance](N5_ACCEPTANCE.md). `2.0.0-beta.3` is released from `main`.
- No N6 work has started. The stage branch is opened from `main` when it does; its first sub-stage is set in CHECKPOINTS before any code.

## N6.1 Annotation core (2026-12-10)

- Stage branch `native-v2-n6-ink-annotations` opened from `main` at `212edfb`. Sub-stages set in CHECKPOINTS; decisions in [ADR-0012](../decisions/ADR-0012-annotation-model-and-pdf-route.md).
- **Implemented** (`src/core/annotations`, pure C++): the annotation model for every N6 type; `PageGeometry` (page fractions to PDF user space and back for `/Rotate` 0/90/180/270, offset crop boxes, any multiple of 90 normalized); `InkGeometry` (simplify with pressure kept per point, hit tests in points for ink, markup, notes, lines, rectangles and ellipses, partial eraser that cuts strokes where it passes, whole-stroke eraser, lasso and rectangle selection, move limited to the page, resize); `AnnotationEditor` (add, delete, move, resize, style, note text, show/hide, duplicate, erase, undo/redo with 500 steps, storage-state rules).
- **Tests:** `atlas_annotation_core` (rotation corners and round trips, eraser leaves nothing inside its radius and keeps untouched ends exactly, deleted PDF annotations come back with undo in drawing order, read-only and conflicted annotations refuse edits, NaN, off-page points and invalid UTF-8 refused, Arabic note text kept byte for byte, history cap). Passed locally with GCC 13 (`-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror`) and with AddressSanitizer and UndefinedBehaviorSanitizer. Windows Debug/Release CI: pending at the branch head.
- Not yet: storage, reading the PDF's annotations, any screen. N6.1 has no UI, so no rendered review applies.

## N6.R Product design correction (2026-12-10)

- Owner directive: stop adding features until Atlas behaves and reads like one Windows application that follows Foxit. Findings, causes, fixes and checks are in the [design audit](DESIGN_AUDIT.md) (D-01 to D-12 and D-15 to D-18 implemented; D-13 and D-14 open).
- Rendering: Atlas now builds on Linux with Qt 6.10.3 from the same source, and each changed screen is rendered offscreen to PNG in English, Arabic and Urdu, light and dark, before it is committed. A run with `--screenshot-file` now also saves each secondary window (Preferences) as `<name>-<objectName>.png`.
- Tests: `atlas_app_preferences` (positions reload as numbers), `atlas_reader_controller` (restore last session on by default; the front tab comes back in front). Windows Debug/Release CI pending.
- Fonts (D-08, ADR-0013): Atlas Sans Arabic replaces Atlas Naskh and Atlas Nastaliq. Rebuilt twice from the pinned sources with byte-identical output (SHA-256 in `assets/fonts/README.md`). `atlas_interface_fonts` checks both weights and a line of 1.40–1.50 em; `check-ui-coverage.py` passes for every Arabic and Urdu string. Rendered: the ribbon in EN/AR/UR fits two-line labels; the bookmark tree shows "فہرست", "اللہ" and "کربلاء کا دن" correctly shaped in one font.
- Bookmark text size and DerekSol skin (D-15, D-16): `atlas_app_preferences` covers the default size, the cap, persistence, DerekSol as default and the move of a beta.3 colour. Rendered at 14 and 19 px, light and dark. Touchpad pinch and Ctrl+wheel are not testable offscreen: Windows check pending.
