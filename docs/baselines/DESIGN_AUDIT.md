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
| D-07 | Bookmarks | In an English window arrows pointed the wrong way, and Urdu titles did not sit where Foxit puts them | Arrow direction and title alignment were inherited, not set | The tree follows the interface direction and arrows are chosen per direction; as in Foxit, Arabic and Urdu titles sit on the right and English titles on the left, in every interface language | Rendered EN/AR/UR with an Urdu/Arabic/English outline |
| D-08 | Fonts | Three fonts on one Urdu screen (Nastaliq interface, Naskh content, system font in the tree); Nastaliq cut off ribbon labels and doubled row heights; the Naskh font broke final ہ ("اللہ") | One font per script, and a Naskh font that shapes U+06C1 wrongly | One bundled sans font for Arabic and Urdu everywhere, Atlas Sans Arabic (Noto Sans Arabic, line height cut from 2.1 em to 1.45 em), like Segoe UI in Foxit; Naskh and Nastaliq removed ([ADR-0013](../decisions/ADR-0013-one-arabic-script-font.md)); Arabic and Urdu interface text 10% larger; Arabic-script tree titles 25% larger | `atlas_interface_fonts` (registered, both weights, line ≤ 1.5 em); coverage check; rendered EN/AR/UR ribbon and tree, light and dark |
| D-09 | Bookmarks | Rows had no icon, unlike Foxit and Acrobat; long titles cut with no way to read them | — | Bookmark icon on every row (state icon when not in the PDF); full title in a tooltip when cut | Rendered |
| D-15 | Bookmarks | Text size could not be changed; the panel title was cut to "Bookmar…" next to the buttons | — | As Foxit: A+ / A- buttons, Ctrl+wheel and touchpad pinch set the size (10–32 px, saved); rows grow with it; the title has its own line above the buttons | `atlas_app_preferences` (size kept, capped); rendered at 14 and 19 px. Pinch on a real touchpad: Windows check pending |
| D-16 | Colours | Atlas did not carry the publisher's brand | — | DerekSol skin, the default: near-black title bar, DerekSol red accent, DerekSol dark neutrals; a saved beta.3 colour keeps its colour | `atlas_app_preferences` (default, migration); rendered light and dark |

## Open, in order

| # | Area | Finding | Severity |
|---|---|---|---|
| D-10 | Terminology | The known departures listed in [TERMINOLOGY.md](../TERMINOLOGY.md#known-departures-still-to-fix) | S3 |
| D-11 | Dialogs | About, Word Count, Zoom To, link confirmation and the update and welcome dialogs are in-window popups; each is reviewed for window type (modal window, popup or inline) the same way as Preferences | S2 |
| D-12 | Search fields | Find a bookmark, Find a setting, Library search and the Find bar are styled one way; each is checked against its purpose (clear button, icon, focus, Esc) | S3 |
| D-13 | Typography | Type sizes and row heights across the app after the font change, at 100% and 200% | S3 |
| D-14 | Every other screen | Ribbon, File page, Library, status bar, context menus, tooltips and empty and error states, each in EN/AR/UR, light/dark, 100%/200% | — |
