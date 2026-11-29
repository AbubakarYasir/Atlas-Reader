# Librera Reader study

Studied 2026-11-30 at the owner's request: [foobnix/LibreraReader](https://github.com/foobnix/LibreraReader), version 10.2.22 (commit `d408bb4`, 2026-11-29), its user guide (`docs/faq`), changelog and the code behind the features below. Librera is an Android reader (Java/Kotlin) for PDF, EPUB, DjVu, FB2, MOBI, comics, DOC and TXT on MuPDF and PDFium.

**Rule:** Librera is GPL-3.0-or-later and its main engine MuPDF is AGPL-3.0. Atlas studies **what Librera does and why**, written here in our own words; no code, text or assets are copied, translated or ported. Every adopted idea is designed and implemented from Atlas's own requirements. What was adopted, and where, is in the table at the end and in [PLAN.md §9](../../PLAN.md#9-decision-log).

## How Librera does the things that matter to Atlas

| Area | What it does | Lesson for Atlas |
|---|---|---|
| Crop white space | Draws the page small (about 400 × 400 px), takes its average brightness, then steps in from each edge in thin strips (up to a third of the page); the first strip that is not blank marks the margin. Applies per page, optionally to every page | Atlas already finds the content box the same way for Fit Visible; a view-only "crop margins" mode is cheap |
| Split two-page scans | Shows every page as two pages, left half and right half; right half first when the book reads right to left; remembered per book | Always cuts at 50 %. Atlas should find the real gutter (a blank vertical band) and keep research on the source page |
| Page offset ("re-paginate") | One number per book added to every shown page number; contents and bookmarks follow | Fills the gap when a PDF has no printed page labels (most scans). Atlas uses the PDF's labels first |
| Read aloud | Reads page by page: removes styling, rejoins hyphenated words, turns "…" and long dashes into pauses; the last unfinished sentence of a page is carried to the next page; resumes from the first words of the paragraph and which occurrence of them, so it still finds the place after the layout changes; highlights the sentence being read; sleep timer; records to MP3 per page; pronunciation rules (plain or regular expression) with pause, stop, skip and next-page commands; can skip cropped headers and footers | Sentence breaks recognise only Latin punctuation: Arabic ؟ ؛ ، and Urdu ۔ are missing, so Arabic and Urdu sentences run together. Atlas must include them |
| Bookmark positions | A bookmark stores the percentage through the book and a snippet of the page's text; after the layout changes it searches about ten pages around the estimate for the snippet | Atlas's exact PDF destinations are better for PDFs; the text anchor is a good fallback for reflowable formats |
| Bookmarks ribbon | An always-visible strip of the book's bookmarks; one press adds a quick bookmark | A compact reading aid beside the Bookmarks panel |
| Reflow PDF to EPUB | Each page's text and images in reading order, lines and hyphens rejoined, one anchor per page, the outline kept, packed as an EPUB | No columns, headers, footnotes or Arabic shaping repair: fine for simple Latin books, not for scholarly Arabic. Supports keeping Atlas's reflow strictly gated |
| Sync between devices | Each device writes only its own progress file; readers merge by newest time, ignore times too far in the future (wrong clocks), and sync deletions as markers; through Google Drive or any synced folder | Avoids write conflicts without a server; fits Atlas's tombstones if sync is added |
| Backup and migration | One zip with settings, bookmarks, progress and tags; "migrate" rewrites folder prefixes when books move | Atlas finds moved books by identity already; its N8 backup covers the rest |
| Engine self-test | In the background opens every library book, reads pages, outline and first-page text, logs errors with a per-book time limit, continues after a crash, and lists failed books to open with one tap | A local compatibility check of the owner's own library for QA, with nothing leaving the computer |
| Scan readability | Contrast, brightness and an "emphasize" (thicker text) filter for faded scans | Useful for old Arabic prints; a view filter that never changes the file |
| Library | Tags (with a tag manager that can open before the book), sort by last read, search by format or author | Atlas's N7 tags and collections cover this |
| Other | Folder of images opened as a book; in-text footnotes (EPUB); dictionary lookup (installed apps or a web page); OPDS catalogues; settings profiles; app lock; RSVP speed reading; musician auto-scroll; tap zones | Considered below |

## Where Atlas is already ahead

Arabic/Urdu search normalization (Librera has none); safe save with backup, verification and recovery (Librera asks "Save changes?" and overwrites or renames); local bookmarks when a PDF may not be changed; capability, permission and signature checks.

## Not adopted

Librera's dense, settings-heavy mobile interface (Atlas follows Foxit's workspace); MuPDF (AGPL) and DjVuLibre (GPL) as dependencies without a licence decision; uploading books to online converters; ads and analytics; RSVP speed reading, musician mode, tap zones, background textures and settings profiles (low value for a Windows research reader, or covered by skins).

## Adopted into the plan

| Idea | Where |
|---|---|
| View-only crop margins; split two-page scans with gutter detection; page offset when the PDF has no printed labels; scan readability filter; per-book reading direction and display | Before 2.0, N7 (`N7-READ-01`–`05`) |
| Library compatibility check of the owner's own books | Before 2.0, N10 |
| Read aloud details (Arabic/Urdu sentence breaks, cross-page sentences, text-anchor resume, sentence highlight, sleep timer, pronunciation rules, skip headers/footers, record to an audio file) | After 2.0, Track A (C11) |
| Bookmarks ribbon; look up a word in an offline dictionary | After 2.0, Track A (A5, A6) |
| EPUB text-anchor fallback for locations; foliate-js (MIT) as an EPUB engine candidate; in-text footnotes | After 2.0, Track B (F1) |
| DjVu feasibility (common for classical Arabic scans; licence decision first) | After 2.0, Track B (F5) |
| Folder of images as a book | After 2.0, Track C (C2) |
| Sync through a synced folder with per-device files; OPDS catalogues | After 2.0, Track J (J6, J7) |
