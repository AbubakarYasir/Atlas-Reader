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
| `kind` | always | `ink`, `highlight`, `underline`, `strikeout`, `squiggly`, `note`, `freeText`, `line`, `arrow`, `polyline`, `rectangle`, `ellipse`, `polygon`, `caret` (where words go in) or `other`. What each can do: [annotation-types.md](annotation-types.md). |
| `page` | always | Page index from 0. |
| `color` | always | `#rrggbb`. |
| `opacity` | always | 0 to 1. |
| `replyTo` | replies | `id` of the comment it answers. It may be missing from a file of selected comments. |
| `group` | grouped comments | The same text for all comments of one group on a page: the `id` of one of them. |
| `contents` | when written | The note. |
| `markedText` | text marks, and a caret that replaces words | The words under the mark. Left out when the PDF does not allow copying. |
| `author`, `created`, `modified` | when known | Times are ISO 8601. |
| `subject` | when written | What the comment is about. |
| `status` | reviewed comments | `accepted`, `rejected`, `cancelled`, `completed`, `deferred` or `future`. |
| `checked` | comments with a checkmark | `true`. |
| `statusBy`, `statusAt`, `checkedBy`, `checkedAt` | when known | Who said it last, and when (ISO 8601). |
| `quads` | text marks, and a caret that replaces words | One `[topLeft, topRight, bottomRight, bottomLeft]` for each line of text. |
| `strokes` | ink | `{points, pressure}`. `pressure` has one value from 0 to 1 for each point, and is there only when a pen gave it. |
| `from`, `to` | line, arrow | The two ends. |
| `points` | polygon, polyline | The corners in order. A polygon goes back to the first. |
| `fromEnd`, `toEnd` | line, arrow, polyline | What is drawn at each end: `none`, `openArrow`, `closedArrow`, `reverseOpenArrow`, `reverseClosedArrow`, `butt`, `circle`, `square`, `diamond` or `slash`. A callout has `fromEnd` only, at the tip of its pointer. |
| `rect` | the other kinds | `[left, top, right, bottom]`. |
| `width` | ink, lines, shapes | Line width in points. |
| `fill` | shapes, line ends and typed text with one | The colour inside, `#rrggbb`. |
| `cloud` | rectangle, ellipse, polygon | How large the bumps of a cloudy border are: `1` or `2`. |
| `dash` | broken lines | Lengths of line and gap in points, repeated along the line. |
| `fontSize` | typed text | In points. |
| `textLook` | typed text with a look of its own, notes | Words with a space between them: `bold`, `italic`, `underline`, `strikeout`; `align=` with `left`, `center`, `right` or `justify`; `direction=ltr` or `direction=rtl`; `spacing=` with the line spacing (1 is single); and last `font=` with the name of the font. A note has only `icon=` with its icon's name in the PDF, such as `Note` or `Help`. |
| `frame` | text boxes and callouts | Colour of the border when it is not the colour of the words, `#rrggbb`. |
| `pointer` | callouts | Two or three points, from the tip to the box. |
| `locked` | locked comments | `true`. |
| `turn`, `aspect` | turned rectangles, ellipses and typed text | Degrees clockwise, and the width of the page over its height. `rect` is where it would stand upright; it is drawn turned round the middle. Other kinds have their points turned already. |

A point is `[x, y]`. All places are fractions of the crop box of the page as a reader shows it, with the PDF's own `/Rotate` applied and no turning in the view: `0,0` is the top left and `1,1` the bottom right.

Never in the file: passwords, file paths, database IDs.

## Import

Atlas reads this file, FDF, XFDF and another copy of the PDF (Comment → Manage Comments → Import Comments).

- The comments become Atlas's own in the open book, in the same places, with their author, subject, dates, status and checkmark. They get new IDs; `replyTo` still ties a reply to its comment.
- A comment of the same kind, in the same place and with the same note as one in the book is not added again. If the file has a later status or a checkmark for it, the one in the book gets that.
- Left out and counted for the reader: comments of kind `other`, hidden ones, ones with missing or impossible members, and ones for a page the book does not have.
- A file with another `format`, or a major version other than 1, is refused.
- `document` is for people. It never decides which book the comments go to.

## Versions

A minor version adds optional members only. Anything that changes the meaning of an existing member is a new major.

## Markdown and text (for reading)

- **Markdown:** `# <book title>`, then `## Page <label>` for each page and one list item for each comment: kind, author and time, the marked words as a `> ` quote, then the note. Replies are indented. Markdown signs in the reader's words are escaped.
- **Highlighted text** (Export Highlighted Text, Ctrl+I): UTF-8 text with BOM. The words of each highlight under its page.
