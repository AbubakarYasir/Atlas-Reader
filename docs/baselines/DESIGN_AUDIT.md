# Product design audit (owner directive, 2026-12-10)

<!-- atlas-status: N6|in-progress -->

The owner found that Atlas's screens were built as separate pieces instead of one Windows application that follows Foxit: Preferences sat inside the main window as an overlay, settings were boxed and oddly named, Urdu bookmarks were misaligned and switched fonts, and two everyday features (reopen last PDFs, reopen where you stopped) did not work. This ledger records each finding, its cause, the fix and how it was checked. Severity: **S1** breaks a task or loses work · **S2** wrong behaviour or misleading · **S3** visual or wording.

Screens are checked rendered, not from code: a Linux build of the same source (Qt 6.10.3) renders every state into PNGs for review, and Windows CI repeats the run. Windows-only behaviour (title bar, Default apps, Narrator) is checked on Windows.

## Fixed in this pass

| # | Area | Finding | Cause | Fix | Checked |
|---|---|---|---|---|---|
| D-01 | Startup | Last session's PDFs did not reopen | "Restore last session" was off by default and few people find it | On by default, like Foxit's option; the tab that was in front comes back in front | `atlas_reader_controller` (default on, front tab restored); rendered: two tabs reopen |
| D-02 | Reading position | Every book reopened on page 1 | (a) the saved fit mode came back from the settings file as text, so `===` never matched and a fixed zoom was applied instead; (b) the jump to the saved page ran before the first full layout, which then scrolled back to the top | Positions come back as numbers; the jump repeats after the layout settles; nothing is saved until it has | `atlas_app_preferences` (types after reload); rendered: closed on page 4, reopened on page 4 |
| D-03 | Preferences | An overlay inside the main window with a dimmed backdrop; clicking outside did nothing | Built on the in-window Popup component | A separate modal window owned by the main window, with the system title bar, moving and resizing like Foxit's Preferences; Esc and the close button cancel | Rendered EN/AR/UR, light and dark |
| D-04 | Preferences | A box around every setting; a clipped Check for Updates button; selected and hovered categories looked alike | GroupBox per setting; fixed page height | Headings with a hairline and spacing; the page scrolls; the selected category has a fill, a bar and bold text; hover is lighter and only on others | Rendered |
| D-05 | Preferences | Changes took effect while the window was open but OK/Cancel suggested they would not | Live preview with a snapshot restore | Staged: nothing changes until OK or Apply; Cancel drops it; Apply is enabled only when something changed | Rendered; behaviour checked by hand in the Linux build |
| D-06 | Preferences wording | "Basic Tools" over one check box; "Reopen these tabs when Atlas starts"; "Look for a new version…" over a sentence about GitHub | Labels written per screen | Foxit's wording and a shared glossary ([TERMINOLOGY.md](../TERMINOLOGY.md)); Updates is its own category | Strings check (EN/AR/UR) |
| D-07 | Bookmarks | In an English window, Urdu titles pulled to the far edge and arrows pointed the wrong way | Arrow direction and title alignment were inherited, not set | The tree follows the interface direction; each title reads in its own direction next to its arrow and icon; arrows are chosen per direction | Rendered EN and UR with an Urdu/Arabic/English outline |
| D-08 | Bookmarks | Urdu titles in Nastaliq made rows about twice Foxit's height, and some Urdu rows fell back to the Arabic font ("کربلاء کا دن", "آخری بات") | Titles were drawn in a script-specific font; Urdu was recognised only by a few letters | As Foxit: every title in the system interface font (Segoe UI shapes Arabic and Urdu) at interface size, 24 px rows; Nastaliq stays for running text and the Urdu interface. Urdu detection also counts ک گ ی پ چ ژ | Rendered EN/UR (Linux uses a fallback font; Windows check pending) |
| D-09 | Bookmarks | Rows had no icon, unlike Foxit and Acrobat; long titles cut with no way to read them | — | Bookmark icon on every row (state icon when not in the PDF); full title in a tooltip when cut | Rendered |

## Open, in order

| # | Area | Finding | Severity |
|---|---|---|---|
| D-10 | Terminology | The known departures listed in [TERMINOLOGY.md](../TERMINOLOGY.md#known-departures-still-to-fix) | S3 |
| D-11 | Dialogs | About, Word Count, Zoom To, link confirmation and the update and welcome dialogs are in-window popups; each is reviewed for window type (modal window, popup or inline) the same way as Preferences | S2 |
| D-12 | Search fields | Find a bookmark, Find a setting, Library search and the Find bar are styled one way; each is checked against its purpose (clear button, icon, focus, Esc) | S3 |
| D-13 | Typography | Urdu rows in the bookmark tree are tall; Nastaliq line height is reviewed against Foxit-sized rows at 100% and 200% | S3 |
| D-14 | Every other screen | Ribbon, File page, Library, status bar, context menus, tooltips and empty and error states, each in EN/AR/UR, light/dark, 100%/200% | — |
