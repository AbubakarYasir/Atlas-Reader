# N5 Bookmarks and Document Safety Acceptance

**Checkpoint:** N5 — Bookmarks + document safety

**Version:** `2.0.0-beta.3`

**Accepted:** 2026-12-05

**Owner decision:** accepted in the owner's words (below), treated as `N5 PASS`

## Accepted result

N5 is Accepted. Atlas edits bookmarks (add, rename, move, nest, delete, undo/redo, find, Auto Create, export and import), keeps them locally when a PDF may not be changed, and saves them into PDFs through a backed-up, verified and recoverable save. Encrypted, signed, damaged and read-only files are handled explicitly; changes made in other programs are reconciled. From this release Atlas ships a Windows installer with in-place updates and can be the default PDF reader ([ADR-0011](../decisions/ADR-0011-installer-updates-default-app.md)).

The owner reviewed build `2.0.0-beta.2-n5-review.3` (commit `cf3f49d`) on his own PC and wrote on 2026-12-05: "i passed this, ok from me", and when asked whether that meant the whole stage: "i find my workflow / usage to be fine, features working - finish the work of n5 and let's push it to main and complete it and do the pass thing you need to do". He did not return the per-check form of the [review guide](../N5_REVIEW.md); the acceptance is of the stage as a whole.

Evidence: [N5 evidence ledger](N5_BOOKMARKS_SAFETY_EVIDENCE.md), [N1–N5 closure ledger](N1_N5_CLOSURE.md), [menu and dialog size comparison](N5_UI_SIZE_COMPARISON.md).

## Exact accepted evidence

- Reviewed build: `cf3f49da825e2ef59adc8b5cfec44f430a012f42`. On it, Windows CI (Debug and Release, with the review package and the installer's install, update-in-place and uninstall check) and all nine N2 workflows passed.
- Startup measured by the owner on that build with a copy of his own library (2,661 font files installed): first frame 523–615 ms in English, Arabic and Urdu against the 800 ms target; 3 font families read in every scenario.
- Later commits before the release change only the review command (`83e07a6`), the status pages (`9ba1c77`) and this release record.
- Decisions accepted with the stage: [ADR-0009](../decisions/ADR-0009-outline-safe-save.md) (what Save writes), [ADR-0010](../decisions/ADR-0010-screen-reader-interfaces.md) (screen-reader interfaces), [ADR-0011](../decisions/ADR-0011-installer-updates-default-app.md) (installer, updates, default reader); ADR-0006 as amended for the interface fonts.

## Open items carried forward (not blocking, by owner decision)

- Not judged by a person: how Narrator sounds (what it is told is verified by UI Automation in CI), and Windows at a real 200 % on a physical screen → N9 (accessibility qualification) and N10 (hardware pass).
- Installer on real PCs: *Set as Default* confirmed in Windows, the update from beta.3 to the next release, upgrades from earlier betas, Arabic/Urdu installer pages → the next release and N11.
- "Unknown publisher" and SmartScreen warnings until a DerekSol code-signing certificate signs the build → N11 (earlier if the certificate is ready).
- Startup limits recorded in the closure ledger: a character outside the interface fonts that first appears in a place not routed through `I18n.content()` during the half second after the first frame costs one full font read; Windows 10 without Segoe Fluent Icons may pay one read.
- Items already assigned in the closure ledger and the plan (N7 reading aids, N10 library compatibility check and physical-media faults) keep their owners.

## Frozen boundaries

- The bookmark exchange format stays `1.0.0`; the location envelope is `atlas-location/1`.
- Atlas writes a PDF only when the user saves, always with a verified backup; signed and certified files are not changed.
- No annotations or ink yet: N6.
