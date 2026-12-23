# Architecture Decision Records

An architecture decision record (ADR) says what was decided, why, and what else was considered. It is for choices that are hard to change later.

## Status values

- **Proposed**: being evaluated; not binding.
- **Accepted**: current project decision.
- **Superseded**: replaced by a newer ADR; history retained.
- **Rejected**: evaluated and intentionally not chosen.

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

| Record | Decision | Status |
|---|---|---|
| [ADR-0001](ADR-0001-native-stack.md) | Atlas is written in C++23 with Qt Quick | Accepted |
| [ADR-0002](ADR-0002-vcpkg-manifest.md) | Libraries other than Qt come through vcpkg, at fixed versions | Accepted |
| [ADR-0003](ADR-0003-n1-qt-toolchain-pin.md) | Qt 6.10.3 with the Visual Studio 2022 compiler | Accepted |
| [ADR-0004](ADR-0004-pdf-engine-responsibilities.md) | Qt PDF reads and draws PDFs; qpdf checks and writes them | Accepted |
| [ADR-0005](ADR-0005-document-identity-and-reconciliation.md) | How Atlas recognises a book that was moved, copied or is offline | Accepted |
| [ADR-0006](ADR-0006-interface-languages.md) | English, Arabic and Urdu screens, switched while Atlas runs. Its fonts are replaced by ADR-0013 | Accepted |
| [ADR-0007](ADR-0007-foxit-workspace-parity.md) | Foxit's layout, sizes and shortcuts, with Atlas's own icons and colours | Accepted |
| [ADR-0008](ADR-0008-bookmark-overlay-and-location-envelope.md) | How bookmarks are kept in Atlas beside the PDF | Accepted |
| [ADR-0009](ADR-0009-outline-safe-save.md) | What Save writes into the PDF, and the checks before it counts as saved | Accepted |
| [ADR-0010](ADR-0010-screen-reader-interfaces.md) | How screen readers are told about lists, trees and windows | Accepted |
| [ADR-0011](ADR-0011-installer-updates-default-app.md) | The installer, updates, and Atlas as the default PDF reader | Accepted |
| [ADR-0012](ADR-0012-annotation-model-and-pdf-route.md) | How comments are kept and written into the PDF | Proposed, until `N6 PASS` |
| [ADR-0013](ADR-0013-one-arabic-script-font.md) | One font for Arabic and Urdu | Proposed, until `N6 PASS` |

Scope and priority decisions are in the [decision log of the plan](../../PLAN.md#9-decision-log).
