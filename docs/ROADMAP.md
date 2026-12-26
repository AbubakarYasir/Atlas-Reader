# Atlas Reader: Roadmap to Windows 2.0

<!-- atlas-status: N7|planned -->

This page says what is done, what is being built and what comes next. [PLAN.md](PLAN.md) says why. What was built and tested before is in the [records](RECORDS.md).

Atlas is built in twelve stages, N0 to N11. Each stage ends with a version you can install, tested by machine and then by the owner. "Accepted" means the owner has tried it and approved it.

## Status now

| | |
|---|---|
| Active stage | **N7: Everyday tools**, planned `2.0.0-beta.5` |
| Now | **Not started.** The first part of N7 is set here before any code |
| Done | N6 Ink + annotations **Accepted** (owner, 2026-12-26; [acceptance](baselines/N6_ACCEPTANCE.md)) |
| Released | `2.0.0-beta.4` (Pen and comments), 2026-12-26 · `2.0.0-beta.3.1` (update to beta 3), 2026-12-06 · `2.0.0-beta.3` (Bookmarks + document safety, first installer), 2026-12-05 · `2.0.0-beta.2` (Reader), 2026-11-02 · `2.0.0-beta.1` (Library), 2026-09-28 |
| Next owner review | End of N7, with one review build and one short guide |
| Records | [What was built and tested](RECORDS.md) |

## Roadmap

| ID | Stage | Version | Status |
|---|---|---|---|
| N0 | Repository bootstrap | `2.0.0-alpha.0` | **Accepted** 2026-09-22 |
| N1 | Windows toolchain + app shell | `2.0.0-alpha.1` | **Accepted** 2026-09-22 |
| N2 | PDF engine qualification | `2.0.0-alpha.2` | **Accepted** 2026-09-27 |
| N3 | Library and index | `2.0.0-beta.1` | **Accepted; Released** 2026-09-28 |
| N4 | Reader | `2.0.0-beta.2` | **Accepted; Released** 2026-11-02 |
| N5 | Bookmarks + document safety | `2.0.0-beta.3` | **Accepted; Released** 2026-12-05 |
| N6 | Ink + annotations | `2.0.0-beta.4` | **Accepted; Released** 2026-12-26 |
| N7 | Everyday tools | `2.0.0-beta.5` | **Next** (not started) |
| N8 | Backup, restore + migration | `2.0.0-beta.6` | Not started |
| N9 | English/Arabic/Urdu + accessibility qualification | `2.0.0-beta.7` | Not started |
| N10 | Speed, hardware + release candidate | `2.0.0-rc.1` | Not started |
| N11 | Stable Windows 2.0 | `2.0.0` | Not started |

After 2.0: every remaining Foxit feature, formats and platforms in tracks A–K of [docs/AFTER_2_0.md](AFTER_2_0.md) (full map in [FOXIT_PARITY.md §3](FOXIT_PARITY.md#3-complete-foxit-feature-catalogue-and-atlas-plan)). Versions after beta.1 were renumbered on 2026-11-01 (focused 2.0); nothing after beta.1 had been published. A corrective build uses `+N` build metadata or the next beta number, and a version is never reused for different bytes.

## How a stage runs

This replaces the earlier rule that every sub-stage waited for an owner sign-off.

1. **Build in order.** Sub-stages go in sequence. Each one closes on **automated evidence**: tests at the exact branch head, Debug and Release CI green, plus a rendered self-review (screenshots in English/Arabic, light/dark, 100%/200%, wide/narrow) recorded in the evidence ledger.
2. **Ask early when design needs a decision.** When a visual direction is uncertain, the owner gets a short screenshot or video check-in. This is optional and never blocks progress.
3. **One owner review per stage.** At the end of the stage the owner receives one checksummed review build and one plain-language guide: at most about 10 checks, about 45 minutes, and every skip stated.
4. **Fix before moving on.** Each defect from the review gets a fix plus a regression test or numbered manual check. Only the failed items are rechecked.
5. **Next stage may start** once the review build is delivered and all automated gates are green. Fixing review defects takes priority over new work. **Merging to `main`, tagging and publishing the beta wait for the owner's explicit `N# PASS`.**

### A stage is Accepted only when

1. Its scope is implemented and its exclusions were respected.
2. All required automated checks pass at the exact head.
3. Every changed screen was reviewed rendered, in populated, empty, error, narrow, 200%, Arabic/RTL, light and dark states. Approving from code or one screenshot is not enough.
4. Every known limitation is fixed or moved to a named later stage with a blocking test. "Later" on its own is not allowed.
5. Shared models (identity, Library, metadata, search, progress, backup) gained no unnecessary PDF-only assumptions.
6. The owner has written the exact words **`N# PASS`**.

A passed stage is not reopened without new evidence of a user-facing regression.

---

## N7: Everyday tools (`2.0.0-beta.5`) ← **active**

**Goal:** the essential desktop utilities, without turning Atlas into an office suite.

- Printing with preview, ranges, labels, layout and grayscale, with or without the comments and with a list of them (File → Print, Ctrl+P); source hash unchanged.
- **Repair and open a copy:** some cut-off PDFs that cannot be opened can be read after qpdf has repaired them. Atlas offers a repaired copy and never touches the damaged file.
- Moved from N4.4/N4.5: Open a Copy; image context menu (copy, save image as); Destinations panel; open PDF links in a new tab; thumbnail size; single-key accelerators (off by default); Preferences → Full Screen, Reading (reading order, caret browsing) and rendering options.
- Foxit File page and Preferences completed: Properties (Ctrl+D), Preferences categories for every shipped feature, Quick Access Toolbar customization (above/below ribbon), Help tab (offline User Guide F1, Command Line Help, Set as default PDF reader, Report Error as a local diagnostic bundle); optional classic menu bar (File, Edit, View, Tools, Help); minimize to tray; print current/all tabs; Preferences → Print, File Associations.
- **N7-LIB-01 Covers:** queued first-page library previews, cancellation, invalidation on content change, bounded disk/memory cache, and explicit locked/offline/error fallbacks. N4 reader page thumbnails do not satisfy this item.
- **N7-LIB-02 Name source:** remembered Book title (default) / File name setting. Title mode: explicit local title → usable embedded title → filename stem; filename mode: filename stem. Alternate name remains available in details, extension stays separate. Setting changes must not alter file bytes or paths; define migration for existing profiles.
- **N7-LIB-03 Edit details:** clearly separate Atlas-only title/author/tags from PDF metadata. Permit selected metadata/XMP edits with preview through N5 safe save; preserve unrelated metadata and refuse unsafe protected-original writes.
- **N7-LIB-04 Rename file:** separate action with extension protected, collision/error recovery, and retained book identity/research. No hidden rename when editing the display title.
- Sorting, filters, safe rename, collections and tags, for books and for comments (C09, C10, C21).
- **Reading aids for scanned books** (from the [Librera study](https://github.com/AbubakarYasir/Atlas-Reader/blob/v2.0.0-beta.4/docs/research/LIBRERA_READER_STUDY.md); all view-only, per book, remembered, never written into the PDF):
  - **N7-READ-01 Crop margins:** hide blank page margins while reading (one page or all pages; reuses the Fit Visible content box), with a manual adjust and reset. Search, selection, links and bookmarks still use the real page.
  - **N7-READ-02 Split two-page scans:** show a scanned spread as two pages, cut at the detected gutter (blank vertical band; 50 % fallback with a manual adjust); right page first when Reverse View is on. Page numbers, search hits, bookmarks and future annotations map to the source page and position.
  - **N7-READ-03 Page offset:** for a PDF without printed page labels, the reader sets which page is "page 1"; page box, Go To, contents, bookmarks and exports show the shifted number and the real page. Printed labels always win when present.
  - **N7-READ-04 Scan readability:** contrast, brightness and thicker text for faded scans, beside the existing reading colours; a view filter only.
  - **N7-READ-05 Per-book direction:** Reverse View and page display remembered per book, alongside page and zoom.
- Open With, drag and drop, clipboard, long and Unicode paths, session-end safety; settings; privacy-safe logs and diagnostic bundle.

### Automated QA

- Cover cancellation and cache bounds; missing/locked/offline/corrupt/changed first pages; name-mode persistence and migration; missing/garbled/generic embedded titles; custom-title precedence, Arabic/Urdu names and unchanged file bytes when switching names; print range model and hash invariance; metadata preservation fixtures.
- Sorting with ties, missing metadata, 10k entries and RTL; rename collision and recovery; collections that survive rescans and moves.
- Launch, Open With, drag and drop, clipboard and long-path behavior; settings defaults and reset; log redaction.
- Full Index/Reader/Bookmarks regression suite.
- Reading aids: margin detection on blank, dark, image-only and rotated pages; gutter detection on single pages, spreads, a shadowed gutter and right-to-left books; every split or cropped view maps search, selection, links and bookmarks back to the source page; page offset with and without printed labels; source hash unchanged.

### Owner review

Read two scanned Arabic books with crop margins, split spreads and a page offset; print to a real printer, edit permitted metadata, rename a book, build a collection, open through Windows entry points and drag-and-drop, review settings, and preview a diagnostic bundle. Confirm the source hash is unchanged and logs are private.

### Stop gate

**`N7 PASS`**, with no regression in Library, Reader or Bookmarks.

---

## N8: Backup, restore + migration (`2.0.0-beta.6`)

**Goal:** existing users can move over safely and restore their research on a clean profile.

- Versioned backup package; consistent snapshot; restore with preview and unresolved books (C12).
- Read-only, idempotent import from the Flutter profile; side-by-side use and rollback; never relink by filename.

### Automated QA

- Manifest/schema validation and rejection of newer versions; clean-profile restore; interrupted backup; insufficient space.
- Legacy import repeated twice; ambiguous identity; corrupted or partial input; legacy and source hashes unchanged.

### Owner review

Using a copy of real legacy data: preview matches, import twice, run old and new apps side by side, restore the backup to a clean profile. Confirm nothing in the legacy profile or the PDFs changed.

### Stop gate

**`N8 PASS`**, after clean-profile restore and representative migration pass.

---

## N9: Languages + accessibility qualification (`2.0.0-beta.7`)

**Goal:** close the remaining gaps across everything built. This is qualification, not the first time these are done.

Accessibility ribbon tab completed: Reading Option (reading order, page/document reading), Setup Assistant (first-run accessibility settings), Reading Order view. Run the full workflow matrix (Library, Reader, Bookmarks, protected/local, conflicts, import/export, ink, print, metadata, backup/migration) in the English, Arabic and Urdu interfaces with an any-script content corpus (Arabic, Urdu, Persian, English, Hebrew, Devanagari, CJK, mixed direction), keyboard-only, with Narrator, Accessibility Insights, 100%/200%, high contrast and reduced motion (C13).

### Automated QA

- Translation completeness in all three languages with no English fallback in core screens; Urdu Nastaliq and Arabic Naskh rendering checks.
- Bidi isolation, exact Unicode round trips, normalization, search and collation.
- Keyboard traversal and UI Automation role/name/state assertions; scale and high-contrast checks; a coverage report with no blank core cell.

### Owner review

Repeat the matrix above personally in English, Arabic and Urdu, focusing on reading comfort, translation quality and Narrator flow.

### Stop gate

**`N9 PASS`**, with no core workflow untested or failing in the published matrix.

---

## N10: Speed, hardware + release candidate (`2.0.0-rc.1`)

**Goal:** prove the feature-complete build on real hardware and package it.

Large libraries; long PDFs; 10k+ bookmark trees; a **library compatibility check** (opt-in: Atlas opens every book in the owner's library in the background with a time limit per book, records pages, outline, first-page text and errors to a local log, continues after a crash, and lists failed books to open; titles and paths never leave the computer, learned from the [Librera study](https://github.com/AbubakarYasir/Atlas-Reader/blob/v2.0.0-beta.4/docs/research/LIBRERA_READER_STUDY.md)); SSD and HDD/external drives; pen and touch; multiple DPIs and monitors; a physical printer; interrupted saves, conflicts and offline folders; long sessions; install/upgrade candidate; SBOM, notices and security review; network-observed offline run (C05, C14, C22).

Moved from N6: with a real pen, writing as soon as the pen touches while the hand scrolls, without choosing a tool.

Moved from N4: tiled rendering for pages beyond 8,192 px (clip renders); untagged-document prompt and tagged reading order for screen readers; one shared in-memory copy of each PDF for pages, thumbnails and text (today up to three).

### Automated QA

- Full Debug/Release regression; benchmark thresholds; long memory/handle soak.
- Fuzzing of Atlas-owned parsers (bookmark JSON, backup manifest, migration input); failure injection.
- Clean package, install and upgrade dry runs; reproducibility; dependency vulnerability, license, notice, SBOM and secrets review.

### Owner review

Run the hardware matrix on named machines and compare core tasks against mature readers on the same files. Every skipped item is recorded; a skipped required item fails the review.

### Stop gate

**`N10 PASS`**. Missing required hardware evidence or a failed P0 budget blocks stable.

---

## N11: Stable Windows 2.0 (`2.0.0`)

**Goal:** promote the accepted release candidate without changing it.

Installer qualified here (technology chosen in N5, [ADR-0011](decisions/ADR-0011-installer-updates-default-app.md): upgrades from every earlier beta, Arabic/Urdu installer pages); installer and executable signed with DerekSol's code-signing certificate so Windows names the publisher ([WORKFLOW.md](WORKFLOW.md#5-versions-and-releases)); clean install/upgrade/uninstall; optional, user-controlled `.pdf` association; uninstall never deletes books, research or backups; release notes with known limitations; source, tag, artifact, checksum, SBOM and notices archived.

### Automated QA

- Payload equivalence between the accepted RC and stable; install/upgrade/uninstall matrix; checksum, tag, notices and SBOM verification; final smoke test from the distributable.

### Owner review

Install, upgrade, use and uninstall the exact candidate on a clean profile; confirm file association choice and preserved data.

### Stop gate

**`N11 PASS`** before tagging `v2.0.0`. No payload drift, missing evidence or user-data deletion.

---
