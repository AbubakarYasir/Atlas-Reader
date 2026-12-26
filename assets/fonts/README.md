# Bundled fonts

| File | Family | Built from | SHA-256 | Use |
|---|---|---|---|---|
| `AtlasSansArabic-Regular.ttf` | Atlas Sans Arabic (400) | Noto Sans Arabic at weight 400 + Latin from Noto Sans Regular | `fe20f0eb66ec1546769b3194103f94723d1a74e88f74f71ca8fb975c534d9b2b` | Arabic and Urdu wherever Segoe UI is missing or incomplete |
| `AtlasSansArabic-SemiBold.ttf` | Atlas Sans Arabic (600) | Noto Sans Arabic at weight 600 + Latin from Noto Sans SemiBold | `6cbd12f6f0bd4a63518a6232c775db83c2d5ec6ac1ff531adcf33317c9f83733` | Arabic and Urdu headings, same rule |

Both map the Unicode direction and joining controls (U+200B–U+200F, U+202A–U+202E, U+2060, U+2066–U+2069, U+FEFF) to one empty zero-width glyph.

## One font for Arabic and Urdu

Until 2026-12-10 Atlas drew Arabic in Atlas Naskh and Urdu in Atlas Nastaliq. The owner found three problems: the Urdu interface, the bookmark tree and the menus each used a different font; Nastaliq needs about twice the line height, so ribbon labels, rows and buttons were cut off; and Atlas Naskh shaped Urdu final heh (ہ, U+06C1) wrongly, so "اللہ" looked broken. Foxit and Windows draw both languages in one plain sans font (Segoe UI), and so does Atlas on Windows when Segoe UI has every Arabic and Urdu character the interface uses (checked at startup). Atlas Sans Arabic is the fallback for PCs without a complete Segoe UI and for other platforms. See [ADR-0013](../../docs/decisions/ADR-0013-one-arabic-script-font.md).

## Why the font is derived

On Windows, Qt reads every installed font family the first time a text needs a character its font lacks, or asks for a weight the family does not have. On a PC with thousands of fonts that takes seconds. The font therefore carries every character the interface shows (Latin letters, punctuation, direction marks) and both weights it uses. `tools/fonts/check-ui-coverage.py` (CI) fails if an interface string contains a character its font lacks.

Two more changes from the source:

- **Line height.** Noto Sans Arabic declares a 2.1 em line (ascent 1374, descent 738) for stacked marks that interface words and book titles almost never use; its letters span about +940 to −420. The derived font uses ascent 1000 and descent 450 (1.45 em, close to Segoe UI's 1.33 em), with USE_TYPO_METRICS set. The Windows clipping box keeps the source values, so a rare tall mark is still drawn.
- **Name.** The family is renamed because a PC may have the original Noto fonts installed; two different fonts under one family name would be ambiguous.

Letter shapes and positions are unchanged: shaping the same text with the source and the derived font gives the same glyphs and advances.

## Sources (pinned)

| Input | Pin | SHA-256 |
|---|---|---|
| `NotoSansArabic-wdth,wght.ttf` | google/fonts `main`, fetched 2026-12-10, `ofl/notosansarabic/NotoSansArabic[wdth,wght].ttf` (version 2.012) | `63111b5b2e074dd48cc67692e0a2726d86ee94c1c37fe8598257b7b4e87e869e` |
| `NotoSans-Regular.ttf` | notofonts/notofonts.github.io commit `739604e080c772760ae37106fa0013805251eb49`, `fonts/NotoSans/hinted/ttf/` (version 2.015) | `478c558ea716033cd60c03438f628dfa75694dcf6b5f6d505a2f05fd2b4f3823` |
| `NotoSans-SemiBold.ttf` | same commit | `a4e91fd530ac2b4ef5367240144ff37d7d65d66cf76f2e9a2187b93c676f92d0` |

The variable Noto Sans Arabic file is saved under a name without square brackets.

## Rebuilding

```text
python tools/fonts/build-ui-fonts.py --sources <folder with the three inputs> --out assets/fonts
```

The script verifies every input by SHA-256 and is deterministic: the same inputs and fontTools version (4.67.0) give byte-identical files. The N2 PDF evidence downloads its own unmodified Noto files and is not affected.

## Licence

The sources and the derived fonts are licensed under the SIL Open Font License 1.1 ([OFL.txt](OFL.txt)), which allows modification, bundling and redistribution. None of the sources declares a Reserved Font Name. The derived fonts keep the original copyright and licence records and state the modification in their description record.
