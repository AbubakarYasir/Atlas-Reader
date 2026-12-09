# Architecture Decision Records

ADRs record decisions that materially constrain Atlas architecture, data formats, dependencies, portability, security, or release engineering.

## Status values

- **Proposed** — being evaluated; not binding.
- **Accepted** — current project decision.
- **Superseded** — replaced by a newer ADR; history retained.
- **Rejected** — evaluated and intentionally not chosen.

## Naming

`ADR-####-short-title.md`

Never renumber/remove an accepted ADR. Supersede it with a new record.

## Required sections

1. Status/date
2. Context/problem
3. Decision
4. Alternatives considered
5. Consequences/tradeoffs
6. Revisit conditions
7. Related checkpoints/docs

## Decisions that normally require an ADR

- application language/UI framework;
- PDF engine responsibility split;
- database/search architecture;
- dependency manager;
- canonical build/toolchain policy when it affects reproducibility/platform support;
- persisted interchange/backup format;
- document identity strategy;
- threading/task architecture;
- installer/update architecture;
- runtime plugin/extension system;
- licensing/distribution changes;
- major cross-platform storage abstraction changes.

Ordinary implementation details do not need an ADR.

## Current records

- `ADR-0001-native-stack.md` — **Accepted** — C++23 + Qt Quick native successor architecture.
- `ADR-0002-vcpkg-manifest.md` — **Accepted** — vcpkg manifest mode for non-Qt native production dependencies.
- `ADR-0003-n1-qt-toolchain-pin.md` — **Accepted** — public N1 Qt 6.10.3/MSVC 2022 baseline while newer compatible Qt kits may be separately qualified.
- `ADR-0004-pdf-engine-responsibilities.md` — **Accepted** — N2 evidence-driven assignment of read/render/text/navigation versus structure/security/transformation responsibilities.
- `ADR-0005-document-identity-and-reconciliation.md` — **Accepted** — Atlas-owned document IDs with conservative, reviewable move/copy/offline reconciliation.
- `ADR-0006-interface-languages.md` — **Accepted** — English/Arabic/Urdu interface via checked string tables, live switching, bundled Nastaliq and Naskh fonts.
- `ADR-0007-foxit-workspace-parity.md` — **Accepted** — Foxit PDF Editor ribbon workspace, measurements and shortcuts reproduced with Atlas's own icons, colours and three languages; Foxit features staged before/after 2.0.
- `ADR-0008-bookmark-overlay-and-location-envelope.md` — **Proposed** — bookmark overlay in the profile database (schema 5) with explicit storage states, base snapshot and tombstones, plus the versioned `atlas-location/1` envelope; Accepted with `N5 PASS`.
- `ADR-0009-outline-safe-save.md` — **Accepted** — what Save writes into the PDF (the visible bookmark tree; hidden PDF bookmarks kept unless removal is chosen), qpdf `--update-from-json` with a fresh outline item set that keeps every existing key, destination conversion through crop box and /Rotate, and the proof chain before Embedded; Accepted with `N5 PASS`.
- `ADR-0010-screen-reader-interfaces.md` — **Accepted** — screen-reader interfaces on Qt 6.10 through Qt Quick's private accessibility API: native tree open/closed state, focus on the current list item, named dialog containers; revisit at the Qt 6.12 upgrade; Accepted with `N5 PASS`.
- `ADR-0011-installer-updates-default-app.md` — **Accepted** — Inno Setup installer (per-user, fixed AppId for in-place updates, Installed apps entry, Default-apps registration, uninstall keeps the profile); in-app default-reader button, one window per profile, opt-in update check against GitHub Releases with SHA-256-verified in-place install; moved forward from N11 for beta.3; Accepted with `N5 PASS`.
- `ADR-0013-one-arabic-script-font.md` — **Proposed** — Arabic and Urdu drawn in one bundled sans font (Atlas Sans Arabic, from Noto Sans Arabic) with a Segoe UI-like line height everywhere; Atlas Naskh and Atlas Nastaliq removed; Accepted with `N6 PASS`.
- `ADR-0012-annotation-model-and-pdf-route.md` — **Proposed** — one annotation model for every N6 type in page fractions (PDF user space only when reading and saving, every `/Rotate`), bookmark storage states (a deleted PDF annotation is removed on the next save), editing engine with undo, profile-database storage, and the qpdf JSON route through the N5 safe save; Accepted with `N6 PASS`.

ADR-0004 was Accepted by owner `N2 PASS` on 2026-09-27: Qt PDF 6.10.3 for reading/rendering plus qpdf 12.4.1 CLI for structure/security/writes. ADR-0005 governs identity and reconciliation (implemented in N3, extended by N5). Scope and priority decisions that are not architectural are recorded in the [PLAN.md decision log](../../PLAN.md#9-decision-log).
