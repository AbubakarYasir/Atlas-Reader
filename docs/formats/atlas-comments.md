# Atlas comments file (`.atlas-comments.json`), schema 1.0.0

Status: **Implemented** (N6.4). Machine-readable schema: [atlas-comments.schema.json](atlas-comments.schema.json) (JSON Schema 2020-12). Checked by `atlas_comments_model`.

Every comment of a book, or the selected ones, with its place and look. Atlas writes this file and does not read it back yet.

To take comments to another PDF program, export **FDF** or **XFDF** instead: the same objects a save writes into the PDF, with the drawing of each comment in the FDF. Comments of kind `other` cannot go into those two, and Atlas says how many were left out.

## File

UTF-8 JSON, one object:

| Member | Required | Meaning |
|---|---|---|
| `format` | yes | Always `"atlas-comments"`. |
| `schemaVersion` | yes | `MAJOR.MINOR.PATCH`. This document describes `1.0.0`. |
| `exporter` | yes | `{name, version, exportedUtc}`. |
| `document` | yes | `{title, fileName, pageCount}`: which book the comments came from. |
| `comments` | yes | Array of comments in reading order: by page, then from the top. A reply follows the comment it answers. |

A comment:

| Member | When | Meaning |
|---|---|---|
| `id` | always | Atlas ID. Unique in the file. |
| `kind` | always | `ink`, `highlight`, `underline`, `strikeout`, `squiggly`, `note`, `freeText`, `line`, `arrow`, `rectangle`, `ellipse` or `other`. |
| `page` | always | Page index from 0. |
| `color` | always | `#rrggbb`. |
| `opacity` | always | 0 to 1. |
| `replyTo` | replies | `id` of the comment it answers. It may be missing from a file of selected comments. |
| `contents` | when written | The note. |
| `markedText` | text marks | The words under the mark. Left out when the PDF does not allow copying. |
| `author`, `created`, `modified` | when known | Times are ISO 8601. |
| `quads` | text marks | One `[topLeft, topRight, bottomRight, bottomLeft]` for each line of text. |
| `strokes` | ink | `{points, pressure}`. `pressure` has one value from 0 to 1 for each point, and is there only when a pen gave it. |
| `from`, `to` | line, arrow | The two ends. An arrow points at `to`. |
| `rect` | the other kinds | `[left, top, right, bottom]`. |
| `width` | ink, lines, shapes | Line width in points. |
| `fill` | rectangles and ellipses with one | The colour inside, `#rrggbb`. |
| `dash` | broken lines | Lengths of line and gap in points, repeated along the line. |
| `fontSize` | typed text | In points. |

A point is `[x, y]`. All places are fractions of the crop box of the page as a reader shows it, with the PDF's own `/Rotate` applied and no turning in the view: `0,0` is the top left and `1,1` the bottom right.

Never in the file: passwords, file paths, database IDs.

## Versions

A minor version adds optional members only. Anything that changes the meaning of an existing member is a new major.

## Markdown and text (for reading)

- **Markdown:** `# <book title>`, then `## Page <label>` for each page and one list item for each comment: kind, author and time, the marked words as a `> ` quote, then the note. Replies are indented. Markdown signs in the reader's words are escaped.
- **Highlighted text** (Export Highlighted Text, Ctrl+I): UTF-8 text with BOM. The words of each highlight under its page.
