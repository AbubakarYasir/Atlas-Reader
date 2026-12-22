# ADR-0012: Annotation model, local layer and the route into the PDF

- **Status:** Proposed (becomes Accepted with `N6 PASS`)
- **Date:** 2026-12-10
- **Checkpoint:** N6 Ink + annotations (`2.0.0-beta.4`), set at N6.1

## Context

N6 adds ink, text markup, notes and shapes. PLAN §4.4 and DATA_AND_SAFETY.md
already fix the rules: live ink never waits on PDF saving; a PDF is changed
only through a validated write and reopen; protected files keep everything in
Atlas; nothing is reported as in the PDF before that is proven. ADR-0004 gives
reading and rendering to Qt PDF and structural writes to the qpdf 12.4.1 CLI.
Still open were the shape of an annotation inside Atlas, its coordinate frame,
how edits and undo work, where annotations live before a save, and how they
reach the PDF.

## Decision

1. **One model for every type** (`core/annotations/Annotation.h`, pure C++):
   ink, highlight, underline, strikeout, squiggly, note, free text, line,
   arrow, rectangle, ellipse, and `other` for PDF types Atlas shows but does
   not edit (stamps, links, form widgets and the rest). Text is UTF-8 kept
   exactly as typed, up to 64 KB per note. Text markup has one four-cornered
   shape per line, named as the reader sees the text upright, so slanted and
   rotated text is marked correctly. `order` is the drawing order on the page.
   An annotation from the PDF keeps its object reference, or its place in the
   page's `/Annots` array when it has no object of its own.
2. **Coordinates are page fractions** (0 to 1) of the page as displayed at view
   rotation 0, origin top-left, the frame of the bookmark location envelope
   (ADR-0008). Line widths are in points so a stroke keeps its thickness at
   every zoom. `PageGeometry` converts to PDF user space using the crop box
   (media box when there is none) and `/Rotate`, and back; tests cover every
   rotation and an offset crop box. Nothing outside reading and saving uses
   PDF units.
3. **Storage states are the bookmark states** with the same meaning:
   `Embedded`, `LocalOnly`, `PendingEmbed`, `LocalOverride`, `LocallyHidden`,
   `Conflict`. Editing a PDF annotation makes it `LocalOverride`. Deleting a
   PDF annotation makes it `LocallyHidden`, which for annotations means "remove
   from the PDF on the next save" (Foxit deletes on save; bookmarks keep hidden
   nodes by default, annotations do not). Atlas's own annotations are removed
   outright, and undo restores them with the same ID and drawing position.
   Show/hide (C16) is a view flag and never changes the stored state.
   Read-only types can be hidden or deleted, never edited. Conflicts are
   resolved before any edit.
4. **Editing engine** (`AnnotationEditor`): every command validates first
   (finite geometry on the page, valid UTF-8, sane width and opacity, at most
   100,000 points per annotation), changes the in-memory set at once so the
   page redraws, and returns the change for the store to write on a worker
   thread. One eraser pass, one move of a selection or one paste is one undo
   step; history keeps 500 steps. Changes are numbered. The store writes them
   in that order and confirms each one. After a failed write it stops and
   writes everything not yet confirmed, or loads the document again. A save
   into the PDF is refused while a change is not stored or a conflict is open.
5. **Where they live before a save:** the profile database, beside the bookmark
   overlay (N6.2), so backup takes one consistent snapshot and annotations
   follow document identity through renames and moves.
   Migration 6 adds the tables. The PDF's own version of an annotation changed
   or deleted in Atlas is kept beside it, and geometry is stored exactly, so
   undoing a change gives back what the PDF has. An annotation is never stored
   as `Embedded` unless it matches that version. Reading the PDF again follows
   the PDF where the reader did nothing, keeps all local work, and marks a
   conflict where both changed the same annotation, where the PDF has older
   words than Atlas, and where one Atlas saved is no longer in the PDF.
   Annotations are matched by the PDF's own name for them (`/NM`), then by look
   and place on the page, then by look over the whole book, so they are found
   when pages move; an uncertain match is never made.
   Atlas edits an annotation only when it can write back all of its look. Fills,
   dashes, clouds, line ends, callouts, fonts and locks were added to the model
   on 2026-12-22 (owner: "don't settle on just one or two"). Bevelled borders,
   mixed text formatting, measurements and other programs' text boxes are shown
   read-only ([full list](../formats/annotation-types.md)).
6. **Route into the PDF (N6.5):** the N5 safe-save pipeline (ADR-0009) with the
   same reading and writing tools: `qpdf --json=2` to read `/Annots`, and
   `qpdf --update-from-json` to write new annotation objects, change
   overridden ones and drop deleted ones from the page's `/Annots`, keeping
   every other key of an existing annotation (including ones Atlas does not
   understand). Each written annotation gets an appearance stream so every
   reader draws it the same. A PDF whose permissions forbid annotating keeps
   its annotations in Atlas; signed or certified files get only a saved copy.
   Flatten writes a new file and never touches the source.
7. **Live ink is separate from all of this** (N6.3): pointer samples go to a
   stroke buffer drawn by the scene graph; the stroke becomes one `add` when
   the pen lifts. The live layer never waits on the store or on qpdf.

## Consequences

- Shared models stay format-neutral: the core model has no PDF-only fields
  except where the annotation sits in its PDF, so EPUB or images later can reuse it.
- Rendering of the PDF's own annotations stays with Qt PDF until Atlas has
  read them (N6.2); after that, Atlas draws editable types itself so an edit
  shows at once, and Qt PDF draws the page without them.
- Changing the coordinate frame or the storage-state meaning needs a new ADR.

## Alternatives considered

- **PDF user space inside Atlas:** every view, selection and hit test would
  need the page's box and rotation. Fractions match the location envelope and
  keep geometry independent of zoom.
- **Writing annotations with PDFium or another library:** PDFium is kept for
  comparison only (ADR-0004); qpdf already passed N5's safe-save
  qualification.
- **Hiding deleted PDF annotations but keeping them in the file (the bookmark
  default):** surprises people who expect Foxit's behaviour; the save preview
  still lists deletions before the first write.
