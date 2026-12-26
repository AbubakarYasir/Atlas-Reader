# Changelog

<!-- atlas-status: N7|planned -->

All notable changes to Atlas Reader Native are documented here.

**Which one do I have?** Help, About Atlas Reader shows the version. The current download is [`2.0.0-beta.4`](#200-beta4-pen-and-comments-2026-12-26).

## 2.0.0-beta.4: pen and comments (2026-12-26)

In short. [Every single change](https://github.com/AbubakarYasir/Atlas-Reader/blob/v2.0.0-beta.4/CHANGELOG.md) is in the history as it was kept while this version was made.

- **Comments and a pen:** highlight, underline, notes, typed text, shapes and drawing, saved into the PDF so that Foxit and other readers show them.
- **A Comments panel** to sort, filter, search and answer them, and to export them or make a summary.
- **Bookmarks** can have colours, notes, tags, and links to web pages and other PDFs.
- **Search** also looks in bookmarks, comments and other books of the Library.
- **Safer saving:** the whole file is compared before the new one takes its place.
- **Your books open where you stopped.**
- **Updates install in the background,** and messages have "Don't show this again".
- **Your library is copied before it is changed for this version.** Beta 3.1 cannot read a library that beta 4 has used; the [guide](docs/GETTING_STARTED.md#common-questions) says how to go back.
- **A new icon.**

## 2.0.0-beta.3.1: update to beta 3 (2026-12-06)

Repairs found by the owner in the installed beta 3. Installed copies are offered this update by Help → Check for Updates, and by the automatic check where it is on.

- **Bookmarks work on any PDF you open.** Atlas no longer asks you to "add this book's folder": a PDF opened from anywhere is remembered as a book by itself, takes bookmarks straight away and appears in **Recently opened** and **All books**. If its folder is added later, the book joins that folder and keeps its bookmarks.
- **Books that are gone no longer look ready.** After a scan, a deleted or moved file shows **Missing**, and books in a folder that cannot be reached show **Folder offline**; Open is off for both. Nothing about them is deleted, so they come back when the files do.
- **Adding a folder such as Documents works.** A folder with a subfolder Windows will not open used to add no books at all; the books that can be read are now added. One folder or file failing no longer stops the whole scan, and the exact cause is written to `atlas-problems.log` in the profile folder.
- **Ctrl+= and Ctrl+-** zoom the page wherever the focus is (bookmarks panel, ribbon), and with the number pad's + and −.
- **Update checks:** choose Every day, Every 3 days (default), Every week or Never, on first start and in Preferences → General, which also shows when Atlas last checked.
- The thin light line around the window now takes the title bar's colour.

## 2.0.0-beta.3: bookmarks and safe saving (2026-12-05)

- **Bookmarks:** add (Ctrl+B), rename, move, nest and delete them, with undo. Find one, make them from the headings of a book, export and import them.
- **Safe saving:** Save writes bookmarks into the PDF with a checked backup, and recovers if it is interrupted. Signed, certified, damaged and read-only PDFs are never changed; your bookmarks for them stay in Atlas.
- **Changed elsewhere:** if another program changed the bookmarks of a PDF, Atlas shows what changed and keeps yours.
- **A Windows installer** that needs no administrator rights and updates in place. Atlas can be your PDF reader.
- **A faster start:** about half a second on a PC with thousands of fonts, before about two seconds.

## 2.0.0-beta.2: the reader (2026-11-02)

- PDFs open inside Atlas: tabs, smooth scrolling and zoom, page layouts, Read mode, Full Screen.
- Find and Search. Arabic and Urdu words are found with or without vowel signs.
- Bookmarks and page pictures at the side, printed page numbers, links, Select Text, SnapShot, Word Count, AutoScroll.
- The whole app in English, Arabic and Urdu, with Foxit's layout.
- Each book opens where you left it.

## 2.0.0-beta.1: the Library (2026-09-28)

- Add folders, and Atlas lists the PDFs in them. Search in English, Arabic and Urdu.
- List and grid, Favorites, recent books.
- A book that was moved or renamed keeps its place. Books on a drive that is not connected are not deleted.

## Before 2.0

The first Atlas was a Flutter app, up to `0.8.0-beta.2`. It is no longer developed. Its code is kept under the tag [`archive/flutter-app`](https://github.com/AbubakarYasir/Atlas-Reader/tree/archive/flutter-app).
