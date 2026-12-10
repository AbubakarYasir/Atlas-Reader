#!/usr/bin/env python3
"""Generate A019, a 30-page book whose outline mixes Urdu, Arabic and English.

Used by the Windows visual review to check the bookmark tree as the owner
reads it in Foxit: Urdu and Arabic titles (including final heh, as in
"اللہ" and "فہرست") next to English ones, nested two levels deep. The pages
are blank apart from their number; the titles live only in the outline.

Pinned generator dependency: pypdf==5.9.0.
"""

from __future__ import annotations

from pathlib import Path

from pypdf import PdfWriter
from pypdf.generic import ArrayObject, ByteStringObject

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "generated" / "A019_mixed_script_outline.pdf"


def main() -> None:
    writer = PdfWriter()
    for _ in range(30):
        writer.add_blank_page(width=595, height=842)
    top = writer.add_outline_item("بغاوت یا اجتہاد؟", 0)
    writer.add_outline_item("فہرست", 1, parent=top)
    titles = ["سیدنا حسین رضی اللہ عنہ کا تعارف", "بیعت نہ کرنا: کیا یہ بغاوت تھی؟",
              "مکہ سے نکلنا: کیا یہ بغاوت تھی؟", "تیسرا سوال: کیا انہیں روکا گیا؟"]
    for index, title in enumerate(titles):
        parent = writer.add_outline_item(title, 2 + index, parent=top)
        writer.add_outline_item(f"ذیلی عنوان {index + 1}", 2 + index, parent=parent)
    writer.add_outline_item("کربلاء کا دن", 8, parent=top)
    yazid = writer.add_outline_item("یزید بن معاویہ", 9, parent=top)
    writer.add_outline_item("Chapter 3 — Notes (ص ١٢)", 9, parent=yazid)
    writer.add_outline_item("مقدمة الكتاب: في بيان الحديث الصحيح", 10)
    writer.add_outline_item("Introduction to the edition", 11)
    writer.add_outline_item("آخری بات", 12)
    # A fixed document ID keeps the file the same on every run.
    fixed = ByteStringObject(b"atlas-a019-fixture")
    writer._ID = ArrayObject([fixed, fixed])
    writer.add_metadata({"/Producer": "Atlas Reader fixture generator"})
    with OUT.open("wb") as handle:
        writer.write(handle)
    print(OUT.name)


if __name__ == "__main__":
    main()
