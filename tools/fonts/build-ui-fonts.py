#!/usr/bin/env python3
"""Builds Atlas Reader's Arabic-script interface font from pinned Noto sources.

Atlas Sans Arabic = Noto Sans Arabic at fixed weights 400 and 600, with a
                    Segoe UI-like line height, Latin from Noto Sans and
                    zero-width bidi control glyphs. It draws Arabic and Urdu
                    everywhere: interface, lists, trees and titles.

Why the fonts are derived instead of bundled unmodified
-------------------------------------------------------
On Windows, Qt reads every installed font family the first time a piece of
text needs a glyph its font lacks, or asks for a weight the family does not
have. With thousands of fonts installed that takes seconds and happens before
the first frame. The interface fonts therefore carry every character the
interface shows (Latin letters, punctuation, direction marks) and both weights
the interface uses, so no lookup outside the font is needed.

The families are renamed because a PC may have the original Noto fonts
installed; two different fonts under one family name would be ambiguous.

Usage:
    python tools/fonts/build-ui-fonts.py --sources <dir> [--out assets/fonts]

<dir> must hold the pinned inputs listed in SOURCES (see assets/fonts/README.md
for where each comes from). Every input is verified by SHA-256 and the build is
deterministic: the same inputs and fontTools version give byte-identical files.

Requires fontTools (tested with 4.67.0).
"""
from __future__ import annotations

import argparse
import hashlib
import io
import sys
from pathlib import Path

from fontTools import subset
from fontTools.merge import Merger
from fontTools.ttLib import TTFont
from fontTools.ttLib.tables._g_l_y_f import Glyph
from fontTools.varLib import instancer

SOURCES = {
    "NotoSansArabic-wdth,wght.ttf": "63111b5b2e074dd48cc67692e0a2726d86ee94c1c37fe8598257b7b4e87e869e",
    "NotoSans-Regular.ttf": "478c558ea716033cd60c03438f628dfa75694dcf6b5f6d505a2f05fd2b4f3823",
    "NotoSans-SemiBold.ttf": "a4e91fd530ac2b4ef5367240144ff37d7d65d66cf76f2e9a2187b93c676f92d0",
}

# Fixed timestamp (2026-11-21 00:00 UTC, seconds since 1904) keeps builds reproducible.
FIXED_TIMESTAMP = 3878755200
FONT_VERSION = 1.0

# Latin and symbols taken from Noto Sans. Characters the Arabic
# font already has (digits, space, some punctuation) keep the Arabic font's glyphs.
LATIN_RANGES = [
    (0x0020, 0x007E),  # Basic Latin
    (0x00A0, 0x00FF),  # Latin-1 Supplement
    (0x0100, 0x017F),  # Latin Extended-A
    (0x2010, 0x2027),  # dashes, quotes, bullet, ellipsis
    (0x2030, 0x2030),
    (0x2039, 0x203A),  # single guillemets (breadcrumb separator)
    (0x20AC, 0x20AC),
    (0x2190, 0x2193),  # arrows
    (0x2212, 0x2212),
]

# Direction and joining controls. They draw nothing, but the font must map them
# or the text engine goes looking for another font that does.
CONTROL_CODEPOINTS = [0x200B, 0x200C, 0x200D, 0x200E, 0x200F, 0x202A, 0x202B, 0x202C, 0x202D, 0x202E,
                      0x2060, 0x2066, 0x2067, 0x2068, 0x2069, 0xFEFF]
CONTROL_GLYPH = "atlas.control"


def load(sources: Path, name: str) -> TTFont:
    data = (sources / name).read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    if digest != SOURCES[name]:
        sys.exit(f"{name}: SHA-256 {digest} does not match the pinned {SOURCES[name]}")
    return TTFont(io.BytesIO(data))


def latin_subset(font: TTFont) -> TTFont:
    options = subset.Options()
    options.layout_features = ["kern", "mark", "mkmk", "ccmp", "locl"]
    options.name_IDs = [0, 13, 14]
    options.notdef_outline = True
    options.glyph_names = True
    options.hinting = False
    options.legacy_cmap = False
    options.symbol_cmap = False
    options.prune_unicode_ranges = True
    subsetter = subset.Subsetter(options)
    unicodes = [cp for first, last in LATIN_RANGES for cp in range(first, last + 1)]
    subsetter.populate(unicodes=unicodes)
    subsetter.subset(font)
    return roundtrip(font)


def roundtrip(font: TTFont) -> TTFont:
    buffer = io.BytesIO()
    font.save(buffer)
    buffer.seek(0)
    return TTFont(buffer)


def add_control_glyph(font: TTFont) -> None:
    missing = [cp for cp in CONTROL_CODEPOINTS if cp not in font.getBestCmap()]
    if not missing:
        return
    font.getGlyphOrder()
    if CONTROL_GLYPH not in font["glyf"].glyphs:
        font["glyf"][CONTROL_GLYPH] = Glyph()
        font["hmtx"][CONTROL_GLYPH] = (0, 0)
        order = font.getGlyphOrder()
        if CONTROL_GLYPH not in order:
            order.append(CONTROL_GLYPH)
            font.setGlyphOrder(order)
        if "HVAR" in font:
            del font["HVAR"]
    for table in font["cmap"].tables:
        if table.isUnicode():
            for cp in missing:
                if cp <= 0xFFFF or table.format in (12, 13):
                    table.cmap.setdefault(cp, CONTROL_GLYPH)
    if "GDEF" in font and font["GDEF"].table.GlyphClassDef is not None:
        font["GDEF"].table.GlyphClassDef.classDefs.pop(CONTROL_GLYPH, None)


def set_names(font: TTFont, family: str, style: str, weight: int, description: str) -> None:
    name = font["name"]
    keep = {0: None, 13: None, 14: None}
    for nid in keep:
        keep[nid] = name.getDebugName(nid)
    name.names = []
    regular = style == "Regular"
    legacy_family = family if regular else f"{family} {style}"
    full = family if regular else f"{family} {style}"
    postscript = f"{family.replace(' ', '')}-{style}"
    records = {
        0: keep[0],
        1: legacy_family,
        2: "Regular",
        3: f"{FONT_VERSION:.3f};ATLS;{postscript}",
        4: full,
        5: f"Version {FONT_VERSION:.3f}",
        6: postscript,
        10: description,
        13: keep[13],
        14: keep[14],
    }
    if not regular:
        records[16] = family
        records[17] = style
    for nid, value in sorted(records.items()):
        if value:
            name.setName(value, nid, 3, 1, 0x409)
    os2 = font["OS/2"]
    os2.usWeightClass = weight
    os2.achVendID = "ATLS"
    os2.fsSelection = (os2.fsSelection & ~0b100001) | 0b1000000  # REGULAR; not ITALIC/BOLD
    font["head"].macStyle = 0
    font["head"].fontRevision = FONT_VERSION
    font["head"].created = FIXED_TIMESTAMP
    font["head"].modified = FIXED_TIMESTAMP
    if "CFF " not in font and "post" in font:
        font["post"].isFixedPitch = 0


def save(font: TTFont, path: Path) -> None:
    font.recalcTimestamp = False
    for tag in ("DSIG", "FFTM"):
        if tag in font:
            del font[tag]
    font.save(path)
    print(f"{path.name}: {path.stat().st_size} bytes, sha256 {hashlib.sha256(path.read_bytes()).hexdigest()}")


def compact_line_metrics(font: TTFont) -> None:
    """Gives Noto Sans Arabic a Segoe UI-like line height.

    The source declares a 2.1 em line (ascent 1374, descent 738) to leave room
    for stacked marks that interface text and titles almost never use; the
    letters themselves span about +940 to -420. With the source metrics every
    Arabic or Urdu line in the interface was a third taller than its English
    neighbour and two-line ribbon labels did not fit. The new line is 1.45 em,
    close to Segoe UI (1.33 em). The Windows clipping box stays generous so a
    rare tall mark is drawn, only overlapping the line above.
    """
    ascent, descent = 1000, 450
    hhea, os2 = font["hhea"], font["OS/2"]
    hhea.ascent, hhea.descent, hhea.lineGap = ascent, -descent, 0
    os2.sTypoAscender, os2.sTypoDescender, os2.sTypoLineGap = ascent, -descent, 0
    os2.usWinAscent, os2.usWinDescent = 1374, 738
    os2.fsSelection |= 1 << 7  # USE_TYPO_METRICS


def build_sans_arabic(sources: Path, out: Path, style: str, weight: int, tmp: Path) -> None:
    variable = load(sources, "NotoSansArabic-wdth,wght.ttf")
    static = roundtrip(instancer.instantiateVariableFont(variable, {"wght": weight, "wdth": 100}, inplace=False))
    latin = latin_subset(load(sources, f"NotoSans-{style}.ttf"))
    a_path, l_path = tmp / f"sansarabic-{style}.ttf", tmp / f"latin-{style}.ttf"
    static.recalcTimestamp = latin.recalcTimestamp = False
    static.save(a_path)
    latin.save(l_path)
    merged = roundtrip(Merger().merge([str(a_path), str(l_path)]))
    add_control_glyph(merged)
    compact_line_metrics(merged)
    set_names(merged, "Atlas Sans Arabic", style, weight,
              f"Noto Sans Arabic 2.012 at fixed weight {weight} with Latin from Noto Sans 2.015 and "
              "zero-width direction-control glyphs, built for the Atlas Reader interface.")
    save(merged, out / f"AtlasSansArabic-{style}.ttf")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--sources", type=Path, required=True)
    parser.add_argument("--out", type=Path, default=Path("assets/fonts"))
    parser.add_argument("--tmp", type=Path, default=None)
    args = parser.parse_args()
    tmp = args.tmp or (args.sources / "_build")
    tmp.mkdir(parents=True, exist_ok=True)
    args.out.mkdir(parents=True, exist_ok=True)
    for style, weight in (("Regular", 400), ("SemiBold", 600)):
        build_sans_arabic(args.sources, args.out, style, weight, tmp)


if __name__ == "__main__":
    main()
