#!/usr/bin/env python3
"""A020: every annotation type Atlas reads, on plain, cropped and rotated pages.

Written object by object so the file is the same on every run and holds exactly
the cases the reader has to tell apart. No libraries are needed.
"""
from pathlib import Path

OUT = Path(__file__).resolve().parents[1] / "generated" / "A020_annotations.pdf"


def u16(text: str) -> str:
    return "<" + (b"\xfe\xff" + text.encode("utf-16-be")).hex().upper() + ">"


NOTE = u16("حاشیہ: ہر حدیث")
DATES = "/CreationDate (D:20261222093000+05'00') /M (D:20261222100000Z)"
objects: dict[int, str] = {
    1: "<< /Type /Catalog /Pages 2 0 R >>",
    2: "<< /Type /Pages /Kids [3 0 R 4 0 R 5 0 R] /Count 3 /MediaBox [0 0 600 800] >>",
    # Page 1: one of each; the last two have no object of their own.
    3: "<< /Type /Page /Parent 2 0 R /Contents 6 0 R /Resources << /Font << /F1 7 0 R >> >> /Annots ["
       "10 0 R 11 0 R 12 0 R 13 0 R 14 0 R 15 0 R 16 0 R 17 0 R 18 0 R 19 0 R 20 0 R 21 0 R 22 0 R 23 0 R 24 0 R 25 0 R "
       "<< /Type /Annot /Subtype /Underline /Rect [60 300 360 320] /QuadPoints [60 320 360 320 60 300 360 300] /C [0 0.5 0] >> "
       "<< /Type /Annot /Subtype /Link /Rect [0 0 50 50] /A << /S /URI /URI (https://example.org/) >> >>] >>",
    # Page 2: cropped, so the crop box is the page. Page 3: also turned.
    4: "<< /Type /Page /Parent 2 0 R /CropBox [100 200 500 700] /Contents 6 0 R /Resources << /Font << /F1 7 0 R >> >> /Annots [30 0 R] >>",
    5: "<< /Type /Page /Parent 2 0 R /CropBox [100 200 500 700] /Rotate 90 /Contents 6 0 R /Resources << /Font << /F1 7 0 R >> >> /Annots [31 0 R] >>",
    7: "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>",
    10: "<< /Type /Annot /Subtype /Highlight /NM (hl-1) /Rect [60 660 360 720] /QuadPoints [60 720 360 720 60 700 360 700 60 680 240 680 60 660 240 660]"
        f" /C [1 0.8 0] /CA 0.5 /T ({'Reader'}) /Contents {NOTE} {DATES} >>",
    # The same shape written going round it, as the standard's figure shows.
    11: "<< /Type /Annot /Subtype /StrikeOut /Rect [60 620 360 640] /QuadPoints [60 620 360 620 360 640 60 640] /C [1 0 0] >>",
    12: "<< /Type /Annot /Subtype /Ink /Rect [60 540 160 600] /InkList [[60 540 90 600 160 560] [100 550 110 555]] /C [0 0 1] /BS << /W 2.5 >> >>",
    13: "<< /Type /Annot /Subtype /Text /Rect [400 700 420 720] /Contents (first thought) /C [1 1 0] /Name /Comment /Popup 26 0 R >>",
    14: "<< /Type /Annot /Subtype /FreeText /Rect [60 480 260 510] /DA (0 0 1 rg /Helv 14 Tf) /Contents (typed) >>",
    15: "<< /Type /Annot /Subtype /Line /Rect [60 420 260 460] /L [60 420 260 460] /LE [/None /OpenArrow] /C [0] >>",
    16: "<< /Type /Annot /Subtype /Line /Rect [60 380 260 410] /L [60 380 260 410] /C [0 1 1 0] /Border [0 0 3] >>",
    17: "<< /Type /Annot /Subtype /Square /Rect [300 540 420 600] /RD [2 2 2 2] /C [0 0 0] /BS << /W 4 >> >>",
    18: "<< /Type /Annot /Subtype /Circle /Rect [440 540 560 600] /C [0 0 0] /IC [1 1 1] >>",
    19: "<< /Type /Annot /Subtype /Square /Rect [300 460 420 520] /C [0 0 0] /BS << /W 1 /S /D /D [3 2] >> /BE << /S /C /I 1 >> >>",
    20: "<< /Type /Annot /Subtype /Stamp /Rect [440 460 560 520] /Name /Draft /Contents (stamp) >>",
    21: "<< /Type /Annot /Subtype /Text /Rect [400 700 420 720] /Contents (a reply) /IRT 13 0 R /C [1 1 0] >>",
    22: "<< /Type /Annot /Subtype /Highlight /Rect [60 340 360 360] /C [1 1 0] /F 132 >>",  # no quads, locked
    23: "<< /Type /Annot /Subtype /Squiggly /Rect [60 340 360 360] /QuadPoints [60 360 360 360 60 340 360 340] /C [1 0 1] /F 2 >>",
    24: "<< /Type /Annot /Subtype /Square /Rect [900 900 950 950] /C [0 0 0] >>",  # off the page
    25: "<< /Type /Annot /Subtype /FreeText /Rect [300 380 500 410] /DA (0 g /Helv 0 Tf) /Contents (fits its box) >>",
    26: "<< /Type /Annot /Subtype /Popup /Rect [420 600 560 700] /Parent 13 0 R >>",
    30: "<< /Type /Annot /Subtype /Square /Rect [200 325 300 450] /C [0 0 0] >>",
    31: "<< /Type /Annot /Subtype /Highlight /Rect [200 325 300 450] /QuadPoints [200 325 200 450 300 325 300 450] /C [1 1 0] >>",
}
CONTENT = b"BT /F1 24 Tf 60 740 Td (Atlas N6 Fixture A020 annotations) Tj ET\n"


def main() -> None:
    out = bytearray(b"%PDF-1.7\n%\xe2\xe3\xcf\xd3\n")
    offsets: dict[int, int] = {}
    for number in sorted([*objects, 6]):
        offsets[number] = len(out)
        if number == 6:
            body = b"<< /Length %d >>\nstream\n" % len(CONTENT) + CONTENT + b"endstream"
        else:
            body = objects[number].encode("latin-1")
        out += b"%d 0 obj\n" % number + body + b"\nendobj\n"
    size = max(offsets) + 1
    start = len(out)
    out += b"xref\n0 %d\n0000000000 65535 f \n" % size
    for number in range(1, size):
        out += b"%010d 00000 n \n" % offsets[number] if number in offsets else b"0000000000 00000 f \n"
    out += b"trailer\n<< /Size %d /Root 1 0 R /ID [<A020A020A020A020A020A020A020A020> <A020A020A020A020A020A020A020A021>] >>\n" % size
    out += b"startxref\n%d\n%%%%EOF\n" % start
    OUT.write_bytes(bytes(out))


if __name__ == "__main__":
    main()
