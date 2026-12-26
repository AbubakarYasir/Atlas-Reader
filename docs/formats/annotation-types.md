# Comments Atlas can make, change and show

Status: **Implemented** (N6). How each one is kept in a PDF, and which ones from other programs Atlas only shows. The rules behind it are in [ADR-0012](../decisions/ADR-0012-annotation-model-and-pdf-route.md).

## Types

| In Atlas | In the PDF | What it can have |
|---|---|---|
| Highlight, Underline, Strikeout, Squiggly | `/Highlight`, `/Underline`, `/StrikeOut`, `/Squiggly` with `/QuadPoints` | Colour, opacity |
| Insert Text | `/Caret` with `/IT /Insert Text` | Colour, opacity |
| Replace Text | `/Caret` with `/IT /Replace`, and a `/StrikeOut` that hangs on it (`/IRT`, `/RT /Group`) | Colour, opacity |
| Area Highlight | `/Highlight` | Colour, opacity |
| Note | `/Text`, its picture in `/Name` | Colour, opacity, picture |
| Pencil, Highlighter | `/Ink`; pen pressure in `/AtlasPressure` | Colour, opacity, width |
| Arc | `/Ink` with the subject "Arc" | Colour, opacity, width |
| Line, Arrow | `/Line`, ends in `/LE` | Colour, opacity, width, dashes, ends, colour inside the ends |
| Polyline | `/PolyLine`, ends in `/LE` | The same |
| Rectangle, Oval | `/Square`, `/Circle` | Colour, opacity, width, dashes, fill, cloud |
| Polygon, Cloud | `/Polygon`; bumps in `/BE` | The same |
| Typewriter | `/FreeText` | Colour, opacity, font, size, bold, italic, underline, strikeout, alignment, fill |
| Textbox | `/FreeText` with a border | The same, and border colour, width and dashes |
| Callout | `/FreeText` with `/CL` | The same, and the end of its pointer |
| Reply | `/Text` with `/IRT` | Words only |

Each one is written with its own drawing (`/AP`), so other programs show it as Atlas does.

## What can be done with them

| | Marks on text | Note | Pencil, Highlighter | Lines and shapes | Typed text | Reply | Shown only |
|---|---|---|---|---|---|---|---|
| Write or change its note or words | Yes | Yes | Yes | Yes | Yes | Yes | No |
| Reply | Yes | Yes | Yes | Yes | Yes | Yes | Yes |
| Set a status, tick with a checkmark | Yes | Yes | Yes | Yes | Yes | Yes | Yes |
| Change its look | Yes | Yes | Yes | Yes | Yes | No | No |
| Move | No, its ends are dragged | Yes | Yes | Yes | Yes | No | No |
| Resize | No | No | Yes | Yes | Yes | No | No |
| Turn | No | No | Yes | Yes | Yes, but not a callout | No | No |
| Drag single points | Its two ends | No | No | Ends and corners | The callout's tip | No | No |
| Copy, cut, paste, duplicate | Yes | Yes | Yes | Yes | Yes | No | No |
| Rub out a part | No | No | Yes | No | No | No | No |
| Group with others on the page | Yes | Yes | Yes | Yes | Yes | No | No |
| Combine into one | No | No | Yes | No | No | No | No |
| Lock, delete | Yes | Yes | Yes | Yes | Yes | Delete | Yes |
| Export to FDF and XFDF | Yes | Yes | Yes | Yes | Yes | Yes | Only when it is one of the types above |
| Export to JSON and Markdown | Yes | Yes | Yes | Yes | Yes | Yes | Yes |

A locked comment refuses every change except unlocking, hiding, replies, a status and a checkmark. A status and a checkmark are kept as other programs keep them: a hidden reply with `/State` and `/StateModel`. A group is kept as `/IRT` with `/RT /Group`.

Replace Text goes with the marks on text: its two ends are dragged, and the caret follows. Insert Text stays where it was put.

## Shown only

Atlas shows these and leaves them in the PDF as they are. It changes a comment only when it can write back all of its look.

- Stamps, attached files, sounds, redaction marks and every type not listed above.
- Bevelled, inset and underlined borders, and dimension and measuring lines.
- Text boxes with a border and callouts made in another program. Their border colour is kept in ways that differ from program to program.
- Typed text with several looks in one box.
- Comments that belong to a layer, are marked read-only by the program that made them, or answer something Atlas does not list.
- A caret with a paragraph sign.
- A comment without the points or area its type needs.

A comment longer than 64 KB stays in the PDF as it is; Atlas lists its beginning and does not change it. Links, form fields and pop-up windows are not comments.
