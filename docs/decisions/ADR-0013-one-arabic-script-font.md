# ADR-0013: One sans font for Arabic and Urdu

- **Status:** Proposed (becomes Accepted with `N6 PASS`)
- **Date:** 2026-12-10
- **Checkpoint:** N6.R Product design correction
- **Amends:** [ADR-0006](ADR-0006-interface-languages.md) §4 (fonts)

## Context

Since N4 Atlas drew Arabic in a bundled Naskh font and Urdu in a bundled
Nastaliq font (Atlas Naskh and Atlas Nastaliq since 2026-11-21). In N6.R the
owner compared Atlas with Foxit on the same Urdu book and rejected the result:

- The Urdu interface, the bookmark tree and the search fields used three
  different fonts on one screen.
- Nastaliq needs about twice the line height of Latin text. Two-line ribbon
  labels, tree rows and buttons were cut off or forced taller than Foxit's.
- Atlas Naskh shaped Urdu final heh (ہ, U+06C1) wrongly, so words like "اللہ"
  looked broken in the tree.
- Foxit, and Windows itself, draw Arabic and Urdu in one plain sans font
  (Segoe UI), at the same row height as English. The owner asked for exactly
  that ("nastaliq doesn't work everywhere").

## Decision

1. Arabic and Urdu are drawn in one font in the interface, menus, lists,
   trees and user-content titles: on Windows the system interface font
   (Segoe UI), exactly as Foxit draws them, when it has every Arabic-script
   character the interface uses in both weights (checked at startup,
   `atlas::fonts::arabicScriptFamily`), then Tahoma, whose Arabic-script
   letters are very close. Otherwise, and on every other
   platform, the bundled **Atlas Sans Arabic**: Noto Sans Arabic at fixed
   weights 400 and 600 with Latin from Noto Sans and the direction-control
   glyphs, built by `tools/fonts/build-ui-fonts.py`.
2. Atlas Sans Arabic's line height is reduced from the source's 2.1 em to
   1.45 em, close to Segoe UI, so Arabic and Urdu lines fit the same rows as
   English. The Windows clipping box keeps the source values.
3. Atlas Naskh and Atlas Nastaliq are removed from the app.
4. Text sizes match Foxit: Arabic, Urdu and English at the same size. Only
   the bundled fallback font, whose Arabic letters are small for their pixel
   size, is drawn 10% larger (`atlasArabicScriptScale`).

## Consequences

- One font on every screen in all three languages, the same one Foxit uses
  on the owner's PC; no extra script height (`Theme.scriptExtra` is 0).
- Linux renders use the bundled font, so screenshots made there differ from
  Windows; the Windows visual review renders an Urdu outline (fixture A019)
  in Segoe UI.
- Urdu readers lose Nastaliq in the interface. It can return later as an
  opt-in reading font for running text, never for interface rows.
- The app is about 1 MB smaller.
- `tools/fonts/check-ui-coverage.py` now checks every Arabic and Urdu string
  against Atlas Sans Arabic.

## Rejected

- **Keep Nastaliq for Urdu and fix row heights.** Rows and the ribbon would
  stay much taller than Foxit's, and the screen would still mix fonts.
- **Always the bundled font.** Tried first on 2026-12-10; the owner compared
  it with Foxit and said it was not the Urdu font he reads every day. Segoe UI
  is, so Atlas uses it wherever it is complete.
- **Always Segoe UI, unchecked.** A PC without it, or with an incomplete copy,
  would make Qt read every installed font for a missing letter (see
  `assets/fonts/README.md`); the startup check falls back instead.
