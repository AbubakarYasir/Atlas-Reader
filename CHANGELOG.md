# Changelog

<!-- atlas-status: N7|planned -->

All notable changes to Atlas Reader Native are documented here.

**Which one do I have?** Help, About Atlas Reader shows the version. The current download is [`2.0.0-beta.4`](#200-beta4-pen-and-comments-2026-12-26).

## 2.0.0-beta.4: pen and comments (2026-12-26)

In short. The three sections after this one give the details.

- **Comments and a pen:** highlight, underline, notes, typed text, shapes and drawing, saved into the PDF so that Foxit and other readers show them.
- **A Comments panel** to sort, filter, search and answer them, and to export them or make a summary.
- **Bookmarks** can have colours, notes, tags, and links to web pages and other PDFs.
- **Search** also looks in bookmarks, comments and other books of the Library.
- **Safer saving:** the whole file is compared before the new one takes its place.
- **Your books open where you stopped.**
- **Updates install in the background,** and messages have "Don't show this again".
- **Your library is copied before it is changed for this version.** Beta 3.1 cannot read a library that beta 4 has used; the [guide](docs/GETTING_STARTED.md#common-questions) says how to go back.
- **A new icon.**

## Comments, repairs and new icon (2026-12-22, for 2.0.0-beta.4)

Earlier work was checked again, against the code and against Foxit in use. These faults were found and repaired.

**Saving and bookmarks**

- Save to PDF now compares every object in the file before and after, and stops if anything other than the bookmarks changed. It also stops when the new file cannot be read back.
- Save waits for bookmark changes that are still being stored. Agreeing to remove hidden bookmarks counts only for the bookmarks you were shown.
- When an interrupted save cannot be repaired, Atlas says why: no backup, no space, another save running, or not safe.
- Export can no longer write over the PDF that is open, and keeps each bookmark under the right parent. Import keeps the shape of deep trees. "Replace existing bookmarks" removes all the old ones.
- Notes and tags on a bookmark are kept when another program removes that bookmark from the PDF.
- Text in PDFs that forbid copying can no longer be copied.
- Saving works in books whose objects are packed together, as most programs write them, and in books with a line break inside a bookmark title. Large tagged books show their bookmarks again.
- A bookmark that opens a web page, an email address or another PDF now does so when clicked. Programs, scripts and files on other computers are never opened.
- When the disk is full, your latest bookmark changes stay on screen and are tried again. Closing asks first, so nothing is lost without your knowing.

- The File page has Save As and Revert. Save As makes a new PDF that takes the place of the open book, and Ctrl+Shift+S does the same; Save a Copy leaves the book open as before. Revert asks first, and one Undo brings your changes back.
- An update that needs you keeps a sign in the title bar until you install or skip it. A download you asked for can go on while you read. The first start of a new version says so and links to what is new.
- About Atlas Reader has Check for Updates, License Information and Copy All Info, which copies the versions of Atlas and Windows and the size of the screens for a report.
- Preferences → General brings back every message you turned off. Clear History asks first. The text cursor on pages (F7) stays on until you turn it off.
- Atlas checks for free memory before it opens a book or draws a page, and says so when there is too little. Before, the PDF engine could end the whole program. A PDF over 4 GB is named as too large.
- Files held over the window say what will happen. A dropped folder can be taken back with Undo.
- The password box can show the password and says when Caps Lock is on. A slow opening can be cancelled.
- Comments can be grouped, and then move, change and delete as one. Several can be lined up, spaced evenly, made the same size or centred on the page. The group is kept in the PDF.
- Comments that have a note show a small sign, with the note's first words when the mouse is over it. Tab goes from comment to comment on the page.
- While a drawing tool is on, a click on a comment of its own kind chooses it, and holding Space moves the page.
- The Hand selects words when it is over them, and a small toolbar comes with them. Both can be turned off.
- A phrase that goes on over the end of a page is found, and a web address in the text works as a link over its whole length.
- Page Display settings say how a new book opens: its layout, zoom and side panel. Scroll lock keeps the page from sliding sideways or up and down.
- Word Count shows characters with and without spaces, and lines, for the selection, the page and the book.
- When a window is too narrow for the ribbon, arrows at its edges bring the other commands into view. A collapsed ribbon closes again when a command has run, and Tab passes it in one step.
- A search result has a menu: go to it, copy its words, or open the folder of its book.
- A note can have the icon of a note, a comment, help, a key, an insertion or a paragraph, as in Foxit. Typed text can be justified, given a line spacing and a direction, and made see-through.
- Find and Search also look in bookmarks and comments, for other books of the Library too. Page text can be left out. The Find bar can be dragged, and it moves out of the way of a result.
- Search results can be ticked before they are highlighted, copied with their page, sorted by book, date or number, and stopped. Books that were not searched are listed with the reason.
- Ctrl+Shift+F in the Library searches inside its books.
- Bookmarks can be exported as the XML that Foxit reads, all or only the chosen ones. New bookmarks can be given a zoom and a look, and a bookmark can set a percent, Fit Height or Fit Visible.
- Two buttons in the Bookmarks panel move a bookmark a level up or down, a double click renames it, the words found are marked, and the tree opens as the file says.
- Auto Create Bookmarks can put a level on another one, give each level a look and match the case of words.
- The notice that a book has no text stays closed for that book once it is closed.
- The last five colours of your own stand under the ten colours, and an eyedropper takes one from the page, with the mouse or the arrow keys.
- A saved style can have a name and be moved among the others.
- A pop-up note keeps its place and size after the book is closed, stays in view while its page is, and can have its own font. A second double click closes it.
- The small bar at a comment has Delete, and two buttons for the size of typed words.
- One book can be taken out of the Library, from its menu or with Del. Its file, bookmarks and comments stay, and it is listed again when you open it or add its folder again.
- A missing book can be pointed to its file.
- Recently Opened in the Library and the File page show the same files, so Clear History clears both.
- Home, End, Page Up and Page Down work in the Library, the Pages panel and the Signatures panel.
- Page colours: Invert Colors, High Contrast as black on white, and pages that take the colours of a Windows contrast theme.
- A reading ruler, on the Accessibility tab, keeps the lines at the pointer clear and shades the rest of the page.
- An answer to an answer stands under it, in the Comments panel and in the pop-up note. An answer that is not sent yet waits as a draft.
- Comment Properties shows the review history: every status and checkmark, with name and time.
- The Comments panel can turn the order round, close all groups with one button, and filter by comments with or without a note.
- F8 and Shift+F8 go to the next and the previous comment. Copy Text and Copy Conversation are in the menu of a comment.
- Import Comments takes several files as one step. FDF, XFDF and Atlas comments files can be opened like a PDF; Atlas finds the book they belong to.
- Undo names grouping, combining, statuses and locks.
- Summarize Comments opens a window: a PDF or a table, paper, letter size, which comments, which type and which pages. The file can open afterwards, and Atlas remembers the choices.
- Export can write only the comments that the list shows.
- Arc is among the drawing tools: drag for a quarter of an oval, with Shift a quarter of a circle.
- The small tips on icon buttons show their words again. They had opened as empty boxes.
- Read Mode keeps the title bar, the ribbon tabs and the open books in view. A ribbon tab shows its commands over the page and goes again after use.
- The zoom in the status bar is a box: type a percent and press Enter, or choose from its list.
- An exported bookmark keeps the view its PDF asks for, such as Fit Width or one part of a page. The XML for Foxit writes web addresses and headings as Foxit does, and reads them back.
- Exporting comments says how many stamps and other comments the file cannot hold, also those without words.
- A tip goes away when its button is pressed, and no longer lies over an open menu.
- A saved style on typed words, and OK in Bookmark Properties and Comment Properties, are one step to undo.
- A comment that two pages share keeps its status on the page where it stays, and the save no longer refuses it.
- The Hand and Select Text behave as readers know them from Foxit. Select Text is an arrow and becomes a text pointer only over words; a click beside the words no longer jumps to far away ones, and a drag from empty paper draws a box. The Hand becomes a text pointer only when it rests on words, so a quick pull always moves the page. Over a comment the pointer is an arrow, and the tools that mark words show their picture beside the pointer.
- Select All colours each line as one band, not letter by letter.
- Replace Text and Insert Text mark a proof: drag over words to strike them out, or click where words are missing, and type the new ones. Each is one comment, kept in the PDF as Foxit and Acrobat keep theirs, and those made there are now read and changed in Atlas.
- In PDFs that give every letter a box of its own, a selection, a search result and a text mark now cover whole lines evenly.
- Searching for a common word in a long book takes about a second instead of half a minute (15,916 results in 457 pages: 1.1 s, before 33 s). Where the results stand is worked out for the pages in view.
- Marks, selected words and search results cover their line from top to bottom, whatever letters are in it, and vowel signs no longer show as darker spots.
- Strikeout, underline and squiggly are as thick as Foxit draws them, and at the same height.
- The two ends of words marked with Replace Text can be dragged, as with a highlight.
- After one comment the Hand is back, as in Foxit. Keep Tool Selected, in Manage Comments and in Preferences, keeps the tool; the pencil, highlighter and eraser always stay.
- A right-click on the empty part of the Comments panel offers Import, Export and Show or Hide.
- Import Comments and Locate the File start in the folder of the book, and Import Bookmarks no longer asks for a position when there is only one.
- Comments can be filtered by date, and a box on the card ticks one with a click.
- In a small window and in touch mode the File page shows whole dates and scrolls to its last commands, and the buttons of the Comments panel wrap instead of pushing its search box off the edge.
- Replies stay with their comments: a reply can no longer be added to a deleted comment, rubbing out a whole drawing takes its replies along and one Undo brings all back, and restoring a reply restores what it answers.
- After a save that deletes one comment and adds another, the deleted one no longer comes back in place of the new one. The same status given by another person is saved too.
- A damaged PDF whose bookmarks point in a circle can no longer keep Atlas busy for ever, and the Bookmarks panel stops waiting when a book's pages cannot be shown.
- When Atlas is ended in the middle of a save, the unfinished hidden file beside the book is removed the next time the book is opened.
- When a part of the library file is damaged, the next start says so and offers the last good daily copy. Before, only a file that could not be opened at all was noticed.
- The Comments panel could freeze the whole window while it opened, when a card's words were cut off and the Show More button took their room. A card now keeps its width, and a test drags the panel through every width.
- Windows that open beside the page (Summarize Comments, Auto Create Bookmarks, the comment filter, the list of what a PDF forbids) tell a screen reader their name and where the focus is.
- When one of Atlas's own files is missing, the Bookmarks panel says so and no longer calls the PDF damaged.
- Arrows for exporting, importing, going back and undoing point the right way in Arabic and Urdu, the same in the ribbon, the menus and the title bar search.
- Add Note Here in the page's menu makes a note again, and Check for Updates opens its window. Up and Down in the File page could freeze Atlas; they go round the list now. After a command of the File page is called off, the keys work in the book at once.
- The page of a search result, link, bookmark or comment you go to is the current page, also while the page before it is still partly in view.
- Files with comments or bookmarks held over a book say that they will go into that book.
- Closing a book while a question about it is open closes the question too.
- A shape picked in the Drawing menu stays chosen when it was already in use. A screen reader hears whether a colour is for the line, the border or the inside.
- The keyboard stays in a note, a reply or a bookmark's name opened from a menu. It went back to the page a moment later, and the rest of the words were taken as tool letters.
- Copy and Highlight pressed right after selecting wait for the words you chose, also on a slow computer. Before, they could take the words chosen earlier, or none.
- In the contrast themes of Windows, controls that cannot be used now are a clear gray instead of almost invisible.
- A comment deleted while one of its answers was being changed no longer causes an error.
- Starting with a book is quick again. Windows, side panels and menus are made when they are first opened, and not all at the start.
- Arabic and Urdu words with joined letters are found and copied as they stand on the page. In books made with Word, words with لا or لأ were not found, and the text of Urdu books in Nastaliq came out as nonsense.
- In a menu longer than the window, the scroll bar has its own place and no longer covers the shortcut keys.
- With Select Text, a click beside a chosen comment lets go of it, so its bar does not stay open next to the one for the words.
- Arabic lines keep the spaces between their words. In some books a whole line was copied, searched and named as one long word.
- The box with the page number takes a click anywhere, and a marked line has no gaps between its words.
- Preferences follows the Tab key to a setting further down, and screen readers say every row of the shortcut list.
- Three clicks take the whole line as you see it, also in Arabic and Urdu books whose text is broken in the middle of a line. The Up and Down keys go by the same lines. Choosing a word answers about four times faster.
- Marks over chosen or highlighted text stay one line high when the next line begins with a star, a quotation mark or another small sign.
- Two pages side by side that are wider than the window show the page you asked for.
- The words of a comment no longer pop up over the page while you draw or erase.
- While a window such as About or Preferences is open, the keys of the main window rest. Before, they worked on the book behind it, and with a message at the bottom of the window Esc closed nothing.
- Screen readers can ask which link or comment Tab has reached on a page.
- Changing the color of a Replace Text comment made in Foxit changes its struck line too, also after saving.
- A save tries again when another program, such as a virus scanner, holds the new file for a moment.
- "There are no changes to save" goes by itself, and a reason why a save was refused goes once a save works.
- Scroll bars in Windows contrast themes show their thumb; the whole bar was solid white.
- Pages are as sharp as the screen allows, at every zoom. Until now Atlas drew them a little too large and pressed them together, which made the letters soft.
- Arabic and Urdu books made with Word give the right words. Many of them name a wrong letter for the stroke that stretches a word, or none for the vowel signs, so words you could see were not found and were copied with other letters. Atlas now asks the font inside the book. Words with vowel signs were also torn apart, because Word draws the signs by themselves; they are whole now, for searching, selecting and copying, in books with a password as well.
- Your own page colors, changed while a page is still being drawn, are on that page too. It could keep the old ones.
- Atlas starts much faster when its window was left maximised: about one second in place of two and a half on a PC with many fonts.
- The hint about full screen goes when you leave it, and Preferences opens on the page you left, also after you changed the language.
- The search result you are at has no dark line round it any more, only a stronger color.
- Books open and are searched quickly while other programs keep the PC busy, such as a video being made. Opening could take ten seconds or more.
- Three clicks take the line also when the PC is busy and the clicks arrive late.
- Importing bookmarks skips those that are already there, also when the other program rounded their place on the page. They were added twice.
- The chosen bookmark stays marked while you read on. A command that had nothing to do says so for a moment and no longer waits to be closed.
- The title bar search finds settings too, says why a command is grey, shows every match on request, and starts with the commands used last.
- A small arrow on the edge of each side panel hides and shows it, as in Foxit. The arrow keys, Home and End set its width.
- Undo and Redo say what they will take back or bring back.
- New keys: F10 (ribbon), F5 (page), Ctrl+Shift+F5 (panel), Alt+5 (Marquee Zoom), Ctrl+Insert, Shift+Insert, Shift+Delete, and a letter to reach a menu row. Up and Down move through the panel buttons.
- A click on the picture in the title bar opens the window menu; a double click closes Atlas.
- Recent documents can be searched and walked through with the arrow keys, and Delete takes one off the list. Recent folders can be pinned, removed or shown in File Explorer.
- File and folder addresses are written the Windows way, on the screen and when copied.
- Ctrl+Tab goes through the tabs in the order you last used them, and the mouse wheel over the tabs switches them. Preferences → General can turn both off, and can let a double-click close a tab. Tabs show the whole file name while there is room.
- Closing several tabs at once asks first, unless you tell it not to. Closing Atlas does not ask when the same tabs come back at the next start.
- Preferences finds every setting on every page and marks it, also by its Arabic or Urdu words in any spelling. Restore Defaults brings back the settings of a new installation; nothing changes until you press OK.
- When a book ends Atlas while it opens, its tab comes back at the next start but the book stays closed, so Atlas can always be started again.
- A problem message stays until you close it; the next message stands above it. "Saving…" stays for as long as the save takes, also when Atlas is waiting to close.
- Atlas starts in the language of Windows when that is English, Arabic or Urdu, and the Welcome window offers all three.
- A book that another program holds, an empty file, a damaged PDF and a file that is no PDF each have their own message. All of them were called missing or unreadable.
- Closing a book whose comments or bookmarks are not in its PDF yet asks whether to save, as other PDF programs do. "Don't show this again" turns the question off, and Preferences → Documents brings it back. Atlas keeps the work either way, and Windows shutting down is never held up by it.
- When the file of an open book is moved, deleted or its drive is unplugged, Atlas says so within a few seconds and offers Locate.
- A comment made while comments are hidden shows all of them again. A sign in the status bar says when they are hidden, and the panel says whether the search or the filter left nothing to list.
- F3 also works after the Find bar was closed, and a search that goes past the last match says so.
- Enter opens the note of a chosen comment. Ctrl+Enter sends a reply in the note and in the panel alike, and Enter starts a new line. The Clipboard menu copies and cuts chosen comments.
- Preferences → Commenting can open the note of each new highlight or shape, and hide the small toolbar beside a chosen comment.
- F1 lists the keyboard shortcuts, F4 brings back the panel you used last, Shift+F4 does the same for Search and Format, and a right-click works on the ribbon and the status bar.
- Updates come in the background and are installed when you close Atlas. No window opens for them. Preferences → Updates can turn this off or let you choose the moment.
- Import reads the bookmark files (XML) that Foxit exports, with colours, bold and italic.
- "Don't show this again" in the Welcome window and in the question before the first save, and "Don't ask again for" a site when a web link is opened. Preferences brings each question back.
- A save waits up to five seconds when another program is just reading the book, and has the new file written to the disk before it replaces the old one.
- What an interrupted save left beside a book is removed by the next save, and the Library no longer lists it.
- Opening a book no longer writes a second copy of it into the Windows temporary folder.
- The problem log no longer names your folders and books.
- The Library tells a folder that is offline from one that may not be read and one that was read only in part.
- A save can no longer leave a book without its file: the old one is set aside until the new one is in place.
- A book you renamed or moved keeps its bookmarks and comments when you open it, without a scan first.
- When a different book is put under the name of an old one, Atlas asks before using your bookmarks and comments there.
- Books saved by Atlas or another program no longer show as missing after the next scan.
- A bookmark that is already in the PDF is not added a second time.
- An interrupted save can be repaired after the book was moved.
- When an older copy of a PDF comes back, the comments you had saved are kept and Atlas asks what to do with them. Before, they disappeared.
- Comments stay on their page when another program adds or removes pages.
- One damaged comment, or one page without a size, no longer hides all the other comments of a book.
- A very long comment made in another program is listed by its beginning. Before, nothing told you it was there.
- Words you finish while a save is running are kept as a note when their comment is gone afterwards.
- Giving up a drag no longer takes away what you could redo.
- Saving a flattened copy says that hidden comments are left out.
- A reply whose comment was deleted in another program no longer stops every save. It becomes a note.
- Deleting or changing a comment that two pages share works, and only on the page you chose.
- Comments wait while an interrupted save is being settled, so none are lost when the original is restored.
- A long piece of handwriting no longer makes each new stroke slower.
- When the library file is damaged, locked, or was last used by a newer Atlas, Atlas now says so. Before, it closed without a word. It keeps a checked copy of that file for each of the last five days of use and offers the newest one if the file is damaged. The damaged file is kept.
- Books in very long folder paths can be saved in place.
- Closing a large book no longer waits for its reading to end.
- Bookmarks can be nested 48 levels deep, the most that can be saved. Before, deeper ones were accepted and then every save failed.
- Bookmarks show the color, bold and italic the PDF gives them, and you can change all three. A color that would be hard to read on the panel is shown a little lighter or darker.
- A bookmark can go to another page with a zoom of its own, to a web or email address, or nowhere, as a heading. Set it in Properties.
- Choose several bookmarks with Ctrl, Shift or Ctrl+A, then delete them, change their look, or cut and paste them after or under another one. Each is one step to undo.

**Library**

- A folder inside another library folder no longer doubles its books, and doubled ones become one again.
- Books appear in the list while a folder is still being read.
- A file name ending in Arabic or Urdu letters after its last dot no longer stops the scan.
- Books that change are read again at the next scan, so titles stay right and a half-finished download becomes readable.
- Files kept only in the cloud are listed without being downloaded.
- A library folder may be a link to another folder. Searching inside a folder finds every match.
- New and removed books in your folders appear by themselves, without a rescan. A drive that can be pulled out is looked at every half minute, so it can still be removed.
- A scan can be stopped. Stopping never takes a book out of the Library.
- A folder that was moved can be pointed to with Locate Folder, and its books keep their place, bookmarks and comments.
- Each opened book shows the page you are on, and the choice of list or cards is kept.
- Books that OneDrive keeps online can be opened from the Library.

**Reading**

- Search starts from the page you are on, turns to the right page in Single Page view, finds text in books whose first pages are scans, and matches more Arabic letter forms. Clearing the box clears the results.
- Select text from one page to the next, and double-click a word to select it. Marking such a selection makes one mark on each page and one Undo removes them all.
- Previous View and Next View also bring back the zoom and the place on the page. Books reopen at that place, not at the top of the page.
- Thumbnails turn with the pages. A page number that does not exist is refused with a message.
- The last page can always be reached in Single Page view. Fit Page fits each page as you turn. Fit Visible works on rotated pages. Marquee Zoom goes to the area you marked. Links and bookmarks scroll sideways when they need to.
- Select text with the keyboard: Shift with the arrows, Home and End, and Ctrl+Shift for words or the rest of the book. In Arabic and Urdu the arrows follow the line. F7 turns on a text cursor that the arrows move, and screen readers speak what it passes.
- Three clicks select a line and four the page. Shift+click moves the end of a selection. A double click held and dragged goes on by whole words.
- The arrow keys go past numbers in Arabic and Urdu text. Search no longer holds up selecting text or following links, and stops at 20,000 results. Closing a tab does not wait for its work to end.
- Hold Alt and drag to select a box, such as one column of a table. Columns are copied with a tab between them, ready for a spreadsheet.
- Ctrl+A selects the whole book, and Ctrl+C copies all of it while you read on. Select All on This Page is a command of its own.
- Snapshot copies the page itself and not the screen: sharp at any zoom, at 150, 300 or 600 dpi (Preferences → General), over several pages, with your comments and in the book's own colours. A click copies the whole page.
- Links go to the exact place the book names, with the zoom or fit it asks for, and so do bookmarks. Links over two lines work on both, links into another PDF open it at the right page, and commands such as Next Page work. Rest on a link to see where it leads.
- To keep your own zoom when you follow links and bookmarks, tick it in Preferences → Page Display. Fit Height is a new page fit.
- The status bar has the full zoom list. Links inside the book no longer offer to open in a browser.

**Windows, menus and languages**

- The Library comes back in front if it was in front when you closed Atlas. New files appear in the recent list even with twenty pinned ones.
- Clear History in Preferences acts at once and says so.
- Search in all open documents, in the library's folders or in any folder. The results stand under the name of each book; a click opens the book at the place. It can be stopped, and says how many files it could not search.
- Search for an exact phrase, for all of the words on one page or for any of them. The digits 12, ١٢ and ۱۲ find each other, sahih finds ṣaḥīḥ, and hidden signs in the text no longer break a match. "Match diacritics" asks for the exact spelling.
- Find shows results while you type and offers your last ten searches. The result in turn has a line round it, so it can be told without the colour.
- The Library finds Arabic and Urdu titles however they are spelled, the words of a query in any order, and part of a word: بخاري finds البخاري. Volume 2 comes before volume 10, and Arabic names follow the alphabet.
- A folder can be taken out of the Library (right-click it, or Del). No file is deleted, and books you opened or marked keep their bookmarks and comments.
- The Library shows its books at once when a network drive is off. A folder added while another is being read is read next.
- The mouse does more on the page: Shift and the wheel go sideways, the Back and Forward buttons go through the views, the middle button starts AutoScroll, and the wheel goes as many lines as Windows is set to.
- AutoScroll takes the keys 0 to 9 for its speed, minus to turn round, Space to pause and the arrows for the page.
- Zoom In and Zoom Out go to the next zoom in the list. A click with Marquee Zoom goes one step in, with Ctrl one step out.
- The Pages panel shows the part of the page in view; drag the box to move the page.
- Go to Page and Find work in Read Mode and Full Screen. The page box no longer goes empty when you click it.
- The window behaves as any other in Windows: round corners and a shadow on Windows 11, the snap layouts over the maximise button, movement when it is maximised or minimised, and the window menu on a right-click of the title bar.
- A book stays turned the way you left it. The window comes back where it was, at its size. Several files can be opened at once.
- Search can include bookmarks and comments. They come first in the results, each with its icon.
- Tab goes through the links on the page and Enter opens them. Two fingers zoom the page.
- A bookmark has a Properties window for its name, notes and tags.
- The small page pictures show your comments as soon as you make them.
- Preferences → Tablet: the button on the pen can be the eraser or Lasso Select. The pointer hides while the pen writes.
- In every window the main button comes first and Cancel last, as in Windows.
- Every window was drawn again after Foxit's: settings in thin named frames, smaller text and controls, no heading that repeats the title, and OK and Cancel always in view. Zoom To, Word Count and the question before a web link are windows of their own now.
- Auto Create Bookmarks shows each heading level it found, with its size and an example, so you can take a level out. Select a heading on the page to add all of that size. Choose pages such as 1, 5-9, 12, odd or even pages, words to leave out, and titles without signs. Click a heading in the list to see it on the page. Your choices are remembered.
- A scan stopped just after it was started stays stopped.
- Dates and counts in Arabic use the same digits as page numbers.
- Drop PDFs, a folder, or a file with comments or bookmarks on the window. PDFs open, a folder joins the Library, and comments and bookmarks go into the book in front.
- Ctrl+Shift+T opens the tab you closed last, then the one before it, up to ten.
- A tab shows * while bookmarks or comments are not in the PDF yet, and its tip shows the whole path, so two editions with one name can be told apart.
- The letter shortcuts, Alt+Q and the zoom keys work on Arabic, Urdu and other keyboards too, by the place of the key.
- Books of the last run are read when you go to their tab, so Atlas starts as fast with twenty tabs as with one.
- The recent list shows when you opened each file, says which are gone, offers their folders, and can hold 10 to 100 files (Preferences → History).
- Open a file at a page or at some words from a shortcut, a note or another program: `"book.pdf#page=12"`, `"book.pdf#search=words"`, or `--page` and `--search`.
- Word Count counts the selected text and the page you are on as well. The tip of the page box shows the size of the page.
- When another program changes the open file, Atlas says so when you come back and offers Reload. Your place, comments and bookmarks stay.
- A missing file can be found again with Locate; the place you were reading at goes with it.
- A book opens for the first time in the layout and direction it asks for, such as facing pages from right to left (Preferences → Page Display).
- The page glides on after a quick pull with the Hand tool, unless Windows animations are off.
- Press and hold with a finger opens the right-click menus.
- Help → Keyboard Shortcuts lists every command that has keys. The search in the title bar also changes the language, searches the text of the open book, and works from Read mode and Full Screen.
- The Signatures panel shows the name, date, reason and location each signature gives. Atlas does not check them.
- Screen readers hear the page and the zoom you stop at, and how many books a library search found.
- Page colors: green, and a pair of your own (Preferences → Accessibility).
- The gaps between pages can be hidden (View → View Setting).
- Copy Without Line Breaks joins the lines of a paragraph and mends words divided at the end of a line.
- Search finds words that stand near each other, within ten words, and saves its results as a CSV table or as Markdown. Books that do not allow copying are saved without their text.
- Bookmarks: find the bookmark of the place in view, open the tree to a level, sort by page, delete or hide one bookmark and keep those inside it, and hide the panel after use.
- Automatic bookmarks can keep to a range of pages, take lines that begin with words you give, and leave out titles with others.
- The Pages panel marks pages that have bookmarks or search results.
- F6 goes from part to part of the window, and the arrow keys go along the ribbon. Move and nest bookmarks with Alt+Shift+arrows; Alt+Left alone is always Back.
- Side panels can be made wider or narrower with the mouse or the arrow keys. In a small window Search or Format takes the place of the other panel until you close it.
- A collapsed ribbon opens over the page, so the page does not jump.
- Messages wrap, and a problem stays on screen until you close it.
- In Arabic and Urdu: Close Left and Close Right close the side you see, arrows point the right way, and the Command Center also finds commands by their English names.
- Panels open when you ask for them in a small window, in Read Mode and in Full Screen. In a low window the options of Search fold away, so the results have room.
- Type the first letters of a bookmark to go to it. Number boxes take Arabic and Urdu digits.
- Screen readers are told the search results, the groups of comments and which buttons are on.
- Menus are redesigned. A right-click shows only what you can do there, with icons and shortcuts, instead of a long list that was mostly grey. Marked words offer Copy and the text markup tools; the page offers zoom, page fit and Read Mode; a bookmark and the Bookmarks panel each have their own menu. Books in the Library and every box you type in have a right-click menu in your language.
- Menu text and corners are smaller, measured against Foxit, and buttons, boxes and windows have tighter corners to match. The arrow keys go round a menu; Home and End reach its ends.
- Hold the mouse on a button of the ribbon or the title bar and a card says what it does and its shortcut. Buttons that are off explain themselves too.
- Zoom, Page Fit Option, Rotate View and Drawing are two buttons in one: the picture zooms in, fits the page, turns it or draws the last shape; the words open the menu.
- A long menu scrolls. Move Up, Move Down and Nest are grey when there is nowhere to move.
- Dialogs taller than the screen scroll, so their buttons are always reachable at 200% scaling. Buttons have a visible border in dark mode. English command names use one style of capitals.
- Books that need a password open from the Library and ask for it.
- Arabic and Urdu wording and number forms corrected. More controls have names for screen readers. Touch mode has larger targets.

**Comments**

- New tools: Squiggly, Callout, Polygon, Polyline and Cloud. Click for every corner; Enter, a double click or a click on the first corner finishes the shape, and Backspace takes a corner back.
- Rectangles, ovals and polygons can have a fill, five kinds of line and two sizes of cloudy border. Lines have ten kinds of ends.
- Typed text has a font, bold, italic, underline, strikeout and alignment, and a text box has its own border and fill colours. Ctrl+B, Ctrl+I and Ctrl+U work while you type.
- Marked the wrong words? Drag either end of the mark. Its note stays. Change To makes a highlight an underline and back.
- Drag the end of a line, the corner of a shape or the tip of a callout by itself. Shift keeps lines, pencil and highlighter straight.
- Ctrl+click chooses several comments, Ctrl+A all on the page. Align them, space them evenly or make them one size.
- Cut, Paste where you click, and Paste in Place, on the same page or in another book. Locked comments cannot be changed or deleted by mistake.
- The Format panel shows a comment exactly as it will be on the page.
- These comments from other programs can now be changed too. Before, many were shown only. The [full list](docs/formats/annotation-types.md) says what Atlas can do with each kind.
- Export comments as FDF or XFDF, the files Foxit and Adobe Acrobat import.
- Import comments from FDF, XFDF, an Atlas comments file or another copy of the PDF (Comment → Manage Comments). Comments that are already in the book are not added twice, replies stay under their comment, and one Undo takes the import back.
- In the Comments panel, choose several comments at once with Ctrl+click, Shift+click or Ctrl+A, then delete, recolor or export them together. Previous and Next step through them, and the list can be filtered by color.
- The panel lists comments in reading order, right to left on Arabic and Urdu pages.
- Select words and highlight them in one of five colors with one click, or highlight and write a note in one step.
- Properties shows who wrote a comment, its subject and dates, and changes them for one comment or several.
- Summarize Comments makes a PDF to read or print: the chapters of the book, the page, the marked words and your notes, in reading order. Comments can also be exported as a CSV table for a spreadsheet.
- Give a color a name of your own, such as "proof" or "to check" (Preferences → Commenting, or F2 on a color in the Comments panel). The panel, the filter and exported files use it.
- Keep the looks you use most: up to nine for each tool under My Styles in the Format panel.
- Turn drawings, shapes and typed words with the round handle above them. Shift turns in steps of 15 degrees, and the right-click menu turns by 90. Other programs show them turned too.
- Hold the pencil still at the end of a rough line, rectangle, oval or polygon and it becomes a tidy one. Writing is left alone. You can turn this off in Preferences → Commenting.
- A pop-up note shows the replies and has a box to answer in. Drag a lower corner to make it larger, and choose the size of its text in Preferences → Commenting.
- An older copy of a PDF cannot undo a status or a checkmark you saved. Two reviewers who wrote the same words both keep their comments when you import them.
- Typed words, highlights and the frame of a chosen comment can be seen on Night and High contrast pages.
- Give a comment a status (Accepted, Rejected, Cancelled, Completed, Deferred, Future) or a checkmark, one or several at once. Atlas shows the ones Foxit and Acrobat set, and they see yours. Sort and filter by both. Importing a colleague's file brings their status to comments you already have.
- Ctrl+V puts copied words on the page as text. Copied comments give their words to other programs.
- By a setting, the note of a new highlight, underline or strikeout has the marked words in it.
- The keys for comments are Foxit's: Shift+1 to Shift+0 pick a color, Shift+L takes the next one, Shift+O opens the note, Shift+U goes through the highlight tools and Shift+D through the drawing tools. Atlas adds Callout Shift+C, Highlighter Shift+M, Eraser Shift+X, Rectangle Shift+R, Arrow Shift+W and Select Comments Shift+A. Single letters, also Foxit's, can be turned on in Preferences → General.
- A language button in the title bar, beside the search, changes the whole program between English, Arabic and Urdu.
- Your Windows user name is written on your comments until you give another one in Preferences → Identity.

**New icon**

- Atlas has a new icon, an open doorway, in the app, the installer and on PDF files. It is as large on the taskbar as the icons beside it.
- Toolbar icons are larger, the size Foxit uses. The toolbar's height is the same.

## Design correction (2026-12-10, for 2.0.0-beta.4)

- Atlas reopens the PDFs you had open last time, with the same tab in front, and opens each book where you stopped reading. Both are on by default (Preferences → General and Documents). Reading position was broken: books reopened on page 1.
- Preferences is now its own window, like Foxit's: it moves and resizes, the reading window stays visible behind it, and nothing changes until you click OK or Apply. Settings are grouped under headings instead of boxes, wording follows Foxit, and Updates has its own page.
- Bookmarks: every row has an icon; arrows point the right way in every language; as in Foxit, every title starts beside its icon, whatever its language; long titles show in full on hover. Make the text bigger or smaller with the new A+ and A- buttons, Ctrl+mouse wheel or a touchpad pinch; Atlas remembers the size.
- One font for Arabic and Urdu everywhere, the one Foxit uses: Segoe UI on Windows, at the same size as English. Where Segoe UI is missing or incomplete, Atlas uses its own Atlas Sans Arabic (built from Noto Sans Arabic). Both replace Atlas Naskh and Atlas Nastaliq, which mixed three fonts on one Urdu screen, cut off ribbon labels and drew final ہ wrongly ("اللہ") ([ADR-0013](docs/decisions/ADR-0013-one-arabic-script-font.md)).
- Dialogs are real windows now, like Preferences: About, the welcome window, Check for Updates, Save to PDF, Export, Import and Auto Create Bookmarks. They have the system title bar and move on their own; the window behind is never dimmed.
- One search box everywhere (Find, Search, Find a bookmark, Find a setting, Library): magnifier at the start, a clear button once you type, Esc clears first.
- Bookmarks: Options → Wrap Long Bookmarks shows long titles in full, as in Foxit. Foxit's keys work in the tree: - closes, * opens a bookmark and everything under it, Shift+* on the number pad opens all, / closes a branch.
- Preferences comes back where you left it.
- No machine-sounding text: the Library's slogan is gone, the empty Library and About say plainly what they mean, and the About notes read in the right order in Arabic and Urdu. Docs, comments and commit messages lost their em dashes and stock phrases, and a new check (`tools/docs/check-human-writing.py`, in CI and as a commit hook) keeps them out. AGENTS.md section 8 makes this a standing rule for writing, design and code.
- Preferences → Page Display → Reading Direction: books open left to right or right to left (which page sits on the right in Facing view and which way pages turn). Each book remembers its own direction, including a change made with Reverse View.
- When Windows animations are off (Settings → Accessibility → Visual effects), Atlas turns its small animations off too.
- New default skin in DerekSol's colours: near-black title bar and DerekSol red, with DerekSol's dark greys in dark mode. The Atlas colours stay in Skins; a colour chosen in beta 3 is kept. New icons: `font_increase` and `font_decrease` from the pinned Fluent commit, for the bookmark text size.
- A shared English/Arabic/Urdu terminology list ([docs/TERMINOLOGY.md](docs/TERMINOLOGY.md)).

## N6 started: annotation core (2026-12-10, for 2.0.0-beta.4)

- A **Comment** tab with highlight, underline, strikeout, area highlight, note, typewriter, pencil, highlighter, eraser, shapes, select and lasso. Each tool remembers its colour, width and opacity, in the Format panel.
- A **Comments** panel lists every comment of the book. Sort, filter, search, reply, hide and export (JSON, Markdown, highlighted text).
- Notes open beside their mark. One Undo covers comments and bookmarks. New Preferences pages: Commenting and Tablet.
- Comments stay in Atlas for now. Saving them into the PDF comes next.
- N6 Ink + annotations has begun on its own branch. First part: the engine behind every annotation type (ink, highlight, underline, strikeout, notes, text boxes, lines, arrows, rectangles, ellipses), with exact placement on rotated and cropped pages, a partial eraser, lasso and rectangle selection, move and resize, and undo/redo. No screens yet ([ADR-0012](docs/decisions/ADR-0012-annotation-model-and-pdf-route.md)).

## 2.0.0-beta.3.1: update to beta 3 (2026-12-06)

Repairs found by the owner in the installed beta 3. Installed copies are offered this update by Help → Check for Updates, and by the automatic check where it is on.

- **Bookmarks work on any PDF you open.** Atlas no longer asks you to "add this book's folder": a PDF opened from anywhere is remembered as a book by itself, takes bookmarks straight away and appears in **Recently opened** and **All books**. If its folder is added later, the book joins that folder and keeps its bookmarks.
- **Books that are gone no longer look ready.** After a scan, a deleted or moved file shows **Missing**, and books in a folder that cannot be reached show **Folder offline**; Open is off for both. Nothing about them is deleted, so they come back when the files do.
- **Adding a folder such as Documents works.** A folder with a subfolder Windows will not open used to add no books at all; the books that can be read are now added. One folder or file failing no longer stops the whole scan, and the exact cause is written to `atlas-problems.log` in the profile folder.
- **Ctrl+= and Ctrl+-** zoom the page wherever the focus is (bookmarks panel, ribbon), and with the number pad's + and −.
- **Update checks:** choose Every day, Every 3 days (default), Every week or Never, on first start and in Preferences → General, which also shows when Atlas last checked.
- The thin light line around the window now takes the title bar's colour.
- Corrective builds are numbered `beta.3.1`, `beta.3.2`, … so installed copies see them as newer.

## 2.0.0-beta.3: Bookmarks and document safety accepted (2026-12-05)

- The owner accepted N5 ([acceptance](docs/baselines/N5_ACCEPTANCE.md)). Atlas Reader `2.0.0-beta.3` edits bookmarks, keeps them locally when a PDF may not be changed, and saves them into PDFs with a verified backup and recovery.
- First release with a Windows installer (`atlas-reader-2.0.0-beta.3-setup-x64.exe`) beside the portable zip; later installers update in place. Windows says "Unknown publisher" until the installer is signed.
- Starts in about 0.5–0.6 s on a PC with 2,661 font files (about 2 s before).
- `main` builds the accepted beta package and installer; N6 (ink and annotations) is next.

## Installer, updates and default PDF reader (2026-11-30, for 2.0.0-beta.3)

- New Windows installer (`atlas-reader-<version>-setup-x64.exe`): installs for you without administrator rights (or for all users), adds Atlas Reader to the Start menu and to Settings → Apps with DerekSol's details, and offers to make it your PDF reader. A newer installer updates the installed copy in place; uninstall keeps your books, bookmarks, settings and backups ([ADR-0011](docs/decisions/ADR-0011-installer-updates-default-app.md)).
- First start: a welcome dialog with **Set as Default** (Windows asks you to confirm in Settings) and an optional daily update check. Both are also in Preferences → General.
- Help → **Check for Updates** (also in the Command Center): asks GitHub for the list of releases, offers a newer version, downloads its installer, checks its SHA-256 and updates in place. Nothing is checked unless you ask or turn on automatic checks.
- Double-clicking another PDF while Atlas is open opens it as a tab in the same window.
- The Visual C++ runtime now ships beside the program, so Atlas starts on a PC that never installed it.
- Installers and releases are built only when a stage ends or a review build is asked for.

## Plan: ideas adopted from Librera Reader (2026-11-30)

- Studied Librera Reader (Android, GPL) and recorded what it does in [docs/research/LIBRERA_READER_STUDY.md](docs/research/LIBRERA_READER_STUDY.md); no code is used.
- Added to the plan before 2.0 (N7): crop blank margins, split two-page scans, a page offset for scans without printed page numbers, a readability filter for faded scans, reading direction remembered per book. N10: a local compatibility check of your own library.
- Added after 2.0: better read aloud for Arabic and Urdu, a bookmarks ribbon, offline dictionary lookup, EPUB location fallback, DjVu feasibility, a folder of images as a book, sync through a synced folder, OPDS catalogues.

## N1–N5 repair pass (2026-11-04, for 2.0.0-beta.3)

- 2026-12-05: Startup with the owner's real library on his PC (2,661 font files), review build 3: first frame 523–615 ms in English, Arabic and Urdu; target 800 ms, about 2 s before.
- 2026-12-05: Startup, last causes: a book's name was still drawn unheld in the recent-files list, the "all tabs" menu and the loading page, and the title bar laid a new title out once in the previous title's font. User content is now held against every interface font until the idle font read is done. The review package finds the Visual C++ runtime again, and the installer no longer creates empty `samples` and `docs` folders.
- 2026-11-21: Startup on a PC with thousands of fonts (the owner's has 2,661 font files): first frame 0.54–0.59 s with an empty library, in place of about 2 s. Qt on Windows reads every installed font family when a text needs a character or a weight its font lacks; the interface now never asks for either. The Arabic and Urdu interface fonts are **Atlas Naskh** and **Atlas Nastaliq**: the same Noto letter shapes with Latin (Noto Sans), direction marks and both weights built in, under their own names. Book titles, file names and bookmarks with characters from other scripts or emoji are drawn without those characters for a moment after startup, then completed. New CI checks: every interface character is in its font, and a start on a library with Chinese, emoji and direction marks in its names reads fewer than 40 font families.
- 2026-11-21: Found by running the nine N5 review checks with real key presses, and fixed: Delete and Ctrl+Z did nothing after naming a bookmark or after using the title-bar search (a hidden text field kept the keyboard); Enter now presses the default button in Save, Export, Import, Auto Create and Preferences; screen readers hear "Bookmarks saved" and save errors (the announcement was attached to a popup, which Qt drops); a damaged PDF says **Damaged** with the reason instead of "Not checked"; Export and Import name a renamed bookmark by its new title. The review guide's password sample is now A015 (A008 is deliberately damaged). Windows CI presses the same keys through UI Automation in EN/AR/UR, and `tools/qml/check-qml-rules.py` keeps the two QML mistakes from returning.

- 2026-11-08: SnapShot copied the blue selection box into every image (owner report); the box is now removed before the page is captured. Regression test in `atlas_reader_viewport_render`.

- 2026-11-08: Narrator: bookmark rows report open/closed natively (Expand/Collapse work), focus follows the current bookmark or book instead of staying on the list, and dialogs are announced by name ([ADR-0010](docs/decisions/ADR-0010-screen-reader-interfaces.md)). Focus starts on the first book and moves into the File page.
- 2026-11-08: Windows CI now presses real keys through UI Automation (EN/AR/UR), renders the main screens at 100 %, Windows 125 %, 200 % and in high contrast, and smoke-tests the review package from a clean PATH.
- 2026-11-08: Auto Create leaves headings that are already bookmarks unchecked; in Urdu its list of headings is visible again. Counts read correctly for any number ("Results: 1"). Arabic Zoom menu renamed so it differs from Zoom in.
- 2026-11-08: Every menu uses one density, measured against Foxit Reader's bookmark menu (23 px rows; Atlas 25 px in English, growing for Arabic and Urdu).

- 2026-11-07: Startup: bundled fonts are registered once before the interface loads instead of by QML FontLoaders, which made Qt rebuild its list of every installed font. Windows CI first frame is now 470–767 ms (EN/AR/UR, target 800 ms); it was 4.9–5.3 s on the owner PC.
- 2026-11-07: Saving: a full backup drive no longer reports an interrupted save; a drive removed mid-save leaves a recovery that settles once the original is back. New RAM-disk tests for full and unplugged drives, and a broader Save a Copy audit.
- 2026-11-07: Accessibility: bookmark rows are tree items (level, open/closed, page, state) instead of buttons; radio buttons, check boxes and menu commands are exposed. A new accessibility dump and checker runs on Windows CI in EN/AR/UR across ten surfaces.
- 2026-11-07: Arabic and Urdu wording review; Urdu sidebar rows no longer overlap.
- 2026-11-07: The repository is public so GitHub-hosted CI runs again. All nine N2 workflows and Windows CI pass.

- Local inspection package delivered from 0d6d726; both final 59-test Windows suites pass. Independent warm launches expose a 4.9–5.3 s startup target miss, which remains an open repair. Actual OS 175% and Night sky recovery screens verified in all three languages; real 200% and Narrator are not counted as passed.

- Preflight raw outline references before Qt constructs its bookmark model; cyclic A016 now runs in the normal regression suite without exhausting memory. Unsupported outlines remain protected.
- Normalize link and outline destinations for inherent page rotation, with production tests at all four right-angle rotations and a rotated bookmark save/reopen.
- Consolidate recovery choices into one dialog, validate evidence before resolving, preserve displaced versions outside ordinary retention, and focus Cancel initially.
- Measure nested 10,000-bookmark import/export and panel model operations; avoid recomputing document-wide counts during expand/collapse. Measurements distinguish model work from rendered frames.
- Integrate the three published audit commits without rewriting history; perform Windows verification locally at the owner's request while GitHub Actions is blocked by account billing.

- Reader shutdown now waits for background capability probes; globally increasing request IDs prevent an old probe from updating a reopened tab. The full-suite cancellation test exposed the lifetime bug.
- Custom theme colours now honor Windows high-contrast preferences through the system palette.
- Explicit **Review recovery → Keep current file** preserves verified copies of both versions and a resolution receipt before clearing a recovery hold; local research is unchanged and the reader must reopen. Invalid backups or another concurrent edit leave the hold in place.
- Added a cryptographically signed synthetic PDF, independent OpenSSL integrity/tamper checks, signed-original refusal and working-copy regression. No production signing feature or trusted-identity claim is added.
- Added actual Windows private-memory sampling during 400 jumps in a 2,000-page document. The last 200 jumps grew from 294 to 309 MiB; this sparse-fixture check does not qualify every complex book.


- Added a versioned recovery journal, per-book save lock and six actual process-termination recovery tests; unknown external revisions are preserved and block further saves.
- Import/export and import merge preparation now run on the existing worker, with busy/cancel state and stale-result rejection. Tested a 10,000-bookmark import/export, single-step undo and tab closure.
- Ambiguous outline identities no longer match by order. Fixed the bookmark panel's duplicate `currentRow` property/function name; added selectable accessibility state and spoken toast announcements.
- Arabic UI now explicitly uses the bundled Naskh font. Save/Import/Export dialogs keep actions visible with scrollable content in short windows, including Urdu.
- Added an opt-in 2,000-page end-to-end search measurement. Review binaries use `beta.2-n5-review.2`, not the accepted beta.2 or a released beta.3.

- Late save failures now attempt verified atomic restoration without deleting the current PDF first. A failed restoration has an explicit recovery-required message in all three languages.
- Added regression checks for final reopen, overlay commit and failed restoration, including a real database transaction exception.
- N5 packaging selects the N5 review instructions, includes the closure ledger and a bookmark exchange sample, and checks that the package version matches the executable. START-HERE links to the packaged guide so its relative evidence links work. Added a requirement closure ledger; restart recovery and worker exchange are implemented, with their final qualification tracked explicitly.
- Corrected the last two N5 commits locally to owner authorship and registered SSH signing; added a pre-push identity/signature gate.
- This entry supersedes the earlier claim that N5 was complete: acceptance waits for the closure ledger and owner review.

## N5.5: export and import bookmarks (2026-11-03)

- **Export Bookmarks…** (Bookmarks panel ⋯, or the title-bar search): save your bookmarks as an Atlas bookmarks file (complete, with notes and tags, and can be imported again), as Markdown for reading, or as CSV for a spreadsheet. Export all of them, one bookmark with everything under it, or only what you added or changed in Atlas.
- **Import Bookmarks…**: Atlas checks the file first and shows what it holds (and warns if it came from another book). Add the bookmarks at the end, under the selected bookmark, at the end without the ones already here, or instead of the current ones. One Undo takes the whole import out; the PDF changes only when you save.
- Files from a newer Atlas Reader are refused with a clear message, and a damaged file imports nothing.
- The file format is published (`docs/formats/atlas-bookmarks.md`).
- Historical readiness claim withdrawn by the 2026-11-04 repair audit; see the closure ledger.

## N5.4 (part 3): bookmarks changed elsewhere, and Save a Copy (2026-11-03)

- If another program changed a PDF's bookmarks, Atlas now catches up when you open the book: new bookmarks appear, changed ones update, removed ones go, and the panel tells you what happened. Your own bookmarks and edits are kept. If a bookmark was changed both in Atlas and in the PDF, it is marked; right-click it to keep your version or use the PDF's. If most of the PDF's bookmarks seem to have vanished, Atlas asks before removing them.
- **Save a Copy with Bookmarks** (Ctrl+Shift+S): for books Atlas can't change in place (read-only, in use, signed, certified), save a new PDF with your bookmarks in it. The original stays untouched.
- Review builds are now made only when asked for.

## N5.4 (part 2): Save bookmarks into the PDF (2026-11-03)

- Press **Ctrl+S** (or the Save button at the top left) to put the bookmarks you see into the PDF itself, so other PDF readers show them too. The first time for a book, Atlas says how many will be added and changed, and offers to also remove the PDF's own bookmarks you deleted in Atlas (they are kept unless you choose this).
- Saving is careful: Atlas writes a copy, checks it, compares it with the original, opens it again, keeps a backup of the original in your profile, and only then replaces the PDF. Failures before replacement preserve the original. Later failures attempt validated restoration; unresolved recovery retains the files and blocks another save.
- Protected, signed, certified, read-only or in-use PDFs are never changed; your bookmarks stay in Atlas. A PDF changed by another program since Atlas read it is never overwritten.
- After saving, the bookmarks show as being in the PDF; notes and tags stay in Atlas. Undo starts fresh after a save.
- Auto Create Bookmarks now keeps headings of the same level side by side when a level is missing.

## N5.4 (part 1): groundwork for saving bookmarks into the PDF (2026-11-03)

- Behind the coming Save: Atlas can now write a bookmark tree into a copy of a PDF and prove it is right before anything is replaced: the copy is checked by qpdf, every untouched bookmark keeps everything it had, nothing outside the bookmarks changes (pages, links, forms, document details, encryption), and Atlas's own PDF engine reads the result back. Encrypted PDFs stay encrypted with the same passwords. Nothing in the app writes PDFs yet.
- Decided: Save will put the bookmarks you see into the PDF. A PDF bookmark you deleted in Atlas stays in the PDF unless you choose to remove it when saving; notes and tags stay in Atlas.

## N5.3 (part 4): Auto Create Bookmarks (2026-11-03)

- In the Bookmarks panel's options (or the Command Center), choose **Auto Create Bookmarks…**. Atlas reads the whole book in the background and suggests headings: lines in larger type, and short lines that start like a heading in English, Arabic or Urdu (Chapter, الفصل, باب …). Running headers, footers and page numbers are left out, and a heading over two lines becomes one bookmark.
- Check the preview, untick anything you don't want, choose how many levels (1–4) and whether the new bookmarks go after, before or instead of the existing ones, then create them. One Undo takes them all back. Nothing is written into the PDF.
- Atlas estimates type size from what the PDF engine reports, so bold headings at body size are found only when they start like a heading; the preview is there so you decide.
- Radio buttons in Preferences and Skins now match the check boxes in every skin.
- With this, the bookmark editor (N5.3) is complete; next comes saving bookmarks into the PDF safely (N5.4).

## N5.3 (part 3): Command Center, Undo/Redo, Identity, Security, Signatures (2026-11-03)

- **Command Center:** click the magnifier in the title bar or press **Alt+Q**, then type. Atlas lists matching commands (with their shortcuts), books in your library and bookmarks in the open book; use ↑/↓ and Enter, or Esc to close. Commands can be found by their English name in any interface language.
- **Undo and Redo** buttons in the Quick Access Toolbar, and Ctrl+Z / Ctrl+Y anywhere in the reader, undo and redo your bookmark edits. Save comes with safe saving in the next part.
- **Preferences → Identity:** your name, organization and email, for notes and markups later. **Preferences → Security:** whether Atlas re-checks a file when you return to its tab, and whether the status bar shows the protection label. Preferences categories are now in alphabetical order, as in Foxit.
- **Signatures panel** (left rail): which signature fields a PDF has, whether each is signed, on which page, and whether the document is certified. Atlas does not check whether signatures are valid, and says so.
- Fixes: books outside your library get an **Add This Book's Folder** button in the Bookmarks panel; the bookmark marked as current now follows the top of the view, within the page as well; Home → Bookmark uses the plain bookmark icon; disabled title-bar buttons are dimmed correctly in the colourful skin.
- Three icons added from the same pinned Fluent UI System Icons commit (signature, undo, redo).

## N5.3 (part 2): an editable Bookmarks panel (2026-11-03)

- Press **Ctrl+B** (or Home → Bookmark, or right-click the page) to bookmark what you are reading; name it straight away, or keep the selected text or page number Atlas suggests.
- In the Bookmarks panel: rename with F2, move with Alt+↑/↓, nest under the bookmark above with Alt+→ (Alt+← in Arabic and Urdu) and out again with the opposite arrow, set a bookmark to the current view, undo and redo, and find any bookmark by its title, notes or tags.
- Bookmarks that came with the PDF are never removed from the book: deleting one hides it in Atlas, and "N bookmarks are hidden" brings them back. Small icons say which bookmarks live only in Atlas or were changed in Atlas; hover or use a screen reader for the words.
- Books outside your library show their own bookmarks read-only, with a note on how to add the folder so you can keep your own.
- Five icons added from the same pinned Fluent UI System Icons commit (bookmark add, delete, edit, eye, eye off) for these commands.

## N5.3 (part 1): the bookmark editing engine (2026-11-03)

- Behind the coming Bookmarks panel: add, rename, move, nest and reorder bookmarks, give them notes and tags, and undo or redo any of it. Deleting a bookmark that belongs to the PDF hides it in Atlas instead, so the book itself is never changed by accident; change a PDF bookmark back and Atlas knows it matches the book again.
- Bookmark search covers titles, notes and tags, and finds Arabic and Urdu words with or without harakat.
- Fast on big books: with 10,000 bookmarks, searching takes well under a millisecond and every edit or undo under 2 ms; saving happens in the background. Windows checks these limits automatically on every build.

## N5.2: bookmarks kept safely in Atlas (2026-11-03)

- Groundwork for the bookmark editor: Atlas can now keep your bookmarks in its own profile, next to the book's own table of contents, and remembers for each one whether it is in the PDF, only in Atlas, waiting to be saved into the PDF, changed in Atlas, hidden in Atlas, or in conflict. Nothing is ever shown as saved into the PDF until it really is.
- Bookmark titles, notes and tags are kept exactly as typed in any language. Bookmarks point at a precise place on a page, and survive a crash or power cut.
- You will see this in N5.3, when the Bookmarks panel becomes editable. The profile is upgraded automatically (schema 5).

## N5.1: what Atlas may change (2026-11-02)

- Atlas now checks every PDF you open: password-protected, restricted by its owner, signed or certified, read-only, in use by another program, or changed outside Atlas. When Atlas may not change a book, a small label in the status bar says so; click it to see why in plain words. Your bookmarks and notes stay in Atlas either way.
- The Windows build includes qpdf 12.4.1 (Apache-2.0) for these checks.

## 2.0.0-beta.2: Reader accepted (2026-11-02)

- Owner wrote **N4 PASS**. Atlas Reader `2.0.0-beta.2` is the first beta that reads PDFs inside Atlas ([acceptance](docs/baselines/N4_ACCEPTANCE.md)).
- `main` now builds the accepted beta package; stage branches build an owner review package.
- N5 (bookmarks and document safety) has started.

## DerekSol as publisher; N4 merged to main (2026-11-02)

- Atlas Reader is published by **DerekSol** ([dereksol.com](https://dereksol.com)). The Windows program now carries DerekSol as company, copyright and description (Properties → Details); About shows DerekSol and how to reach them for custom software; Help has a **Custom Software** button.
- Windows will still say "Unknown publisher" until the program is signed with a code-signing certificate issued to DerekSol; how and when is in [WORKFLOW.md](docs/WORKFLOW.md#5-versions-and-releases) (planned with the installer, N11).
- Windows build: sources are compiled as UTF-8, and printed page labels fall back to page numbers on Qt 6.10.
- N4 is merged into `main` on the owner's direction; the end-of-N4 review continues there.

## N4.4 and N4.5 complete: find, search, bookmarks, links (2026-11-02)

- **Find and Search:** Ctrl+F opens a Find bar over the page (Enter or F3 for the next match, Shift+F3 for the previous one); Ctrl+Shift+F opens the Search panel on the right with every result and the words around it. Arabic and Urdu search ignores harakat, tatweel and letter shapes, so العلم finds العِلْمُ.
- **Bookmarks panel:** the book's own table of contents in the left strip; the current chapter is highlighted.
- **Select Text, SnapShot and Copy:** select text with Alt+6 and copy with Ctrl+C; SnapShot (Alt+7) copies any area as a picture; Word Count on the View tab.
- **Links:** links inside the book jump there (Alt+Left comes back); web links show their address and open only when you confirm.
- **More zoom:** Fit Visible (Ctrl+3), Zoom To (Ctrl+M), Marquee Zoom and Foxit's full zoom list; AutoScroll (Ctrl+Shift+H).
- **Atlas remembers each book:** page, zoom and layout come back when you reopen it. New Preferences pages: Documents, History, Page Display, Search.
- **Recent files:** pin, copy path, open the folder, remove; pinned files stay at the top.
- Printed page numbers ("iv", "xii") work in the page box. Books without searchable text say so plainly.
- Screen readers now hear the text of the current page.
- Icons added from the same pinned Fluent UI commit for the new commands: cursor, screenshot, copy, clipboard, text_word_count, open, arrow_up, arrow_down, arrow_autofit_down, search_square.

## N4.4 navigation, slices 1–2 (2026-11-02)

- **Page display like Foxit:** Single Page, Continuous, Facing (two pages side by side), Continuous Facing, and Show Cover Page, from the View tab or the status bar.
- **Reverse View** for Arabic and Urdu books: two-page spreads read right to left, and the Left arrow turns forward.

- **Pages panel:** page thumbnails in a side panel opened from the new left icon strip (or F4); click a page to jump; drag the edge to resize, double-click it to hide. Arabic and Urdu mirror it to the right.
- **Previous View / Next View** (Alt+Left / Alt+Right, and two new status-bar buttons) take you back to where you were before a jump.
- **Right-click a document tab:** Close, Close Others, Close Tabs to the Left/Right, Close All, Copy Path, Open Containing Folder.
- Commits are now signed with the owner's key and show Verified on GitHub; earlier commits were re-signed.

## Complete Foxit feature plan and logo colours (2026-11-01)

- **Every Foxit PDF Editor feature is now planned** (owner direction). [FOXIT_PARITY.md §3](docs/FOXIT_PARITY.md#3-complete-foxit-feature-catalogue-and-atlas-plan) catalogues all of them from the owner's reference package, 11 ribbon tabs, the classic menu bar, 114 menus, 159 core dialogs, 34 Preferences categories, every navigation panel and context menu, 107 modules and 62 plug-ins, and gives each a stage before 2.0 or an after-2.0 track.
- [AFTER_2_0.md](docs/AFTER_2_0.md) is reorganized into tracks **A–K** (Reading Plus, Formats, Pages/Create/Convert, Edit, Forms, Protect & Sign, OCR/Accessibility/Standards, Automate, Review & Share, Connected opt-in, Platforms). Offline by default stays; connected features are opt-in. Only cracking, bypasses and hidden data collection are never built.
- Pre-2.0 stages gained the Foxit items they own (N4.4 tab/page/recent menus and rail; N4.5 search options, Word Count, link/image menus; N5 Auto Create Bookmarks, Signatures panel; N6 full Comment tab and panel; N7 Help tab, menu bar, tray; N9 Reading Option).
- **Atlas's main colour now comes from its logo:** Atlas Blue accent (`#0b4fae`, Sky `#6cc4ff` in dark mode), navy title bar (`#0b3d91`), cyan highlight; theme colours Atlas Blue, Midnight, Sky, Teal, Plum, Graphite. Green is gone.

## N4.3 Foxit workspace (2026-11-01)

- **Atlas now looks and works like Foxit PDF Editor** (owner decision, [ADR-0007](docs/decisions/ADR-0007-foxit-workspace-parity.md)): Atlas's own 48 px title bar with Quick Access Toolbar (Open, Mouse/Touch mode) and window buttons; ribbon tabs **File · Home · View · Accessibility · Help** with Foxit-sized buttons and menus (Hand, Zoom, Page Fit Option, Rotate View, Read Mode, Full Screen, Visual Mode, View Setting, Reading Option, Touch Mode, About); collapsible ribbon (Ctrl+F11); Foxit-style document tabs with the **Library as the first tab**; Foxit-style status bar (« ‹ 12 / 340 › », zoom slider and percentage menu, full screen).
- **File page** like Foxit's: Open (Recent Documents, Computer), Close, Close All, Skins, Preferences, Exit. Recent documents are remembered.
- **Preferences window** (Ctrl+K) with a searchable category list: General, Languages, Skins, Accessibility; Cancel undoes changes.
- **Skins:** Light / Dark / Use system setting, and Classic or Colourful title bar with six Atlas theme colours.
- Foxit shortcuts: Ctrl+K Preferences, Ctrl+Q exit, Ctrl+F11 ribbon, Ctrl+Shift+Page Up/Down tabs; Add folder moves to Ctrl+Shift+O; Ctrl+F searches the Library.
- Fixed: text on green buttons and the title bar was drawn black because two colour names started with "on" (QML reads those as signal handlers).
- New study [docs/FOXIT_PARITY.md](docs/FOXIT_PARITY.md): measured layout and every Foxit command mapped to before or after 2.0. Plans updated everywhere.

## N4.3 workspace revamp and three languages (2026-11-01)

- **Atlas speaks English, Arabic and Urdu.** Pick the language from the title bar; the whole interface switches instantly, mirrors for Arabic and Urdu, and is remembered. Urdu uses the bundled Noto Nastaliq Urdu font. Book titles, names and paths in any script display correctly in every language.
- **New workspace design** (Foxit-style layout, Atlas look): title bar, document tabs, a command bar, and a status bar with page navigation, fit buttons and a zoom slider. New icons throughout.
- **Read mode** (Ctrl+H), **Full screen** (F11), view **rotation**, **reading colours** (Paper, Sepia, Night, High contrast, the PDF itself never changes), **Light / Dark / System** appearance and **Touch mode**.
- Library restyled with list and grid views.
- PDFs passed on the command line open in the reader.
- New CI check: every interface string must exist in all three languages.

## N4.2 page display (2026-11-01)

- **Atlas now shows PDF pages.** Opening a book shows a smooth, virtualized page view fitted to the window width, with a page box, page count, zoom out/in, Fit width and Fit page, scroll bars, wheel and keyboard navigation, and Ctrl+wheel zoom at the pointer. Only visible and nearby pages render, on a background thread; texture memory is capped.
- Open PDFs are read into memory once, so the file is never locked and never changed.
- *Restore reader tabs* moved into the reader's "More" menu.
- New test `atlas_reader_viewport_render` renders a generated 60-page PDF offscreen and checks display, clipping, page jumps, zoom, fit page, file release and unchanged bytes.

## N4.2 core viewport model (2026-11-01)

- Added `atlas_reader_viewport`: engine-independent page layout, render planning with scale buckets, a cancelling render scheduler and a byte-budgeted texture cache with pinning. New `atlas_reader_viewport` test includes a 2,000-page memory series (peak 236 MiB within a 256 MiB budget). No UI change yet; page display arrives with the Qt render adapter.

## Focused 2.0 plan and documentation consolidation (2026-11-01)

- **Scope (owner decision):** Windows 2.0 now means Library + Reader + Bookmarks + annotations + everyday tools + backup/migration + Arabic/accessibility qualification. EPUB, comics, DRM-free Kindle files, the KFX decision, PDF editing tools (E1–E5), form filling (C20), side-by-side reading (C17), the reflow view (C18) and read-aloud (C11) moved to [after 2.0](docs/AFTER_2_0.md), with their requirements kept.
- **Process (owner decision):** one owner review per stage instead of per sub-stage. Sub-stages close on automated evidence plus a recorded rendered self-review. N4.1 closes as Implemented and automated-Verified; its owner checks move into the end-of-N4 [review guide](docs/N4_REVIEW.md); **N4.2 is now active**. The next stage may start once a review build is delivered; merge, tag and release still need the owner's `N# PASS`.
- **Versions renumbered** after beta.1 (nothing later was published): N5 beta.3, N6 beta.4, N7 beta.5, N8 beta.6, N9 beta.7, N10 rc.1, N11 2.0.0.
- **Docs consolidated:** 35 reference files in `docs/` became 9 plus an index (DESIGN, ARCHITECTURE, DATA_AND_SAFETY, QUALITY, WORKFLOW, BUILDING, DEPENDENCIES, AFTER_2_0, N4_REVIEW). `INFO.md` was merged into README and CHECKPOINTS. README, PLAN, CHECKPOINTS, AGENTS and CONTRIBUTING were rewritten. Every previous file is preserved unchanged under [docs/history/plan-v1](docs/history/README.md).
- **New design system** ([DESIGN.md](docs/DESIGN.md)): character, measured contrast for the existing palette, a new `controlBorder` token for WCAG 1.4.11, type scale with Arabic rules, spacing, radii, motion, components, keyboard map, a design-review matrix, and a plan for a `Theme` singleton plus Qt Linguist translations in N4.5.
- **Tooling:** the docs governance check now validates the new document set, skips frozen history, and requires Automated QA / Owner review / Stop gate sections for N4–N11. CI copies of the N2/N3 plans point at their history location. The review packager ships `docs/N4_REVIEW.md` as `START-HERE.md`.
- No product code, dependency pin, toolchain or source version changed.

## N4.1 review-build preparation (2026-10-16)

- Synchronized the public roadmap, checkpoint summary, current notes and agent/documentation entry points with the N4.1 Ready for owner review gate. The earlier partial implementation entry below remains historical.
- Added a validated Windows environment helper for the active checkout, replacing reliance on the removed old checkout's vcpkg path while retaining the exact accepted dependency baseline.
- Added separate N4.1 review packaging with runtime deployment, build identity, fixture provenance, notices, file/archive checksums and a packaged startup check. N4 branch builds must no longer be labelled as accepted N3 packages.
- Added plain-language review instructions. N4.1 owner acceptance, N4.2 page display, beta.2 promotion and merge remain pending; no product version or dependency pin changes.
- Rendered/source review found that Reader tabs used embedded titles and lacked keyboard selection. Reader primary names now use filename stems with document titles secondary, tab semantics include name/selected state, Enter/Space and Ctrl+Tab/Ctrl+Shift+Tab work, selected tabs stay visible, and close controls remain inset. Replaced the viewport implementation jargon with plain review-stage wording.
- Extended controller integration checks for disabled-restoration restart, rejected network URLs and unchanged SHA-256 source bytes after the complete open/password/restoration/cancellation lifecycle.

## N4 start (2026-09-28)

- Opened `native-v2-n4-reader-foundation` from verified accepted `main` merge `739508e3e698016e8a6a4cb8b87c2b4aa418d66d` only after PR #5 merged, all permanent-branch workflows passed and the completed N3 branch was deleted locally/remotely.
- Set N4 to **In progress** with N4.1 session/open model as the only active subgate. The source stays `2.0.0-beta.1`; `2.0.0-beta.2` is earned only at N4 acceptance.
- Added a binding read-only reader plan and empty evidence ledger covering virtualized rendering, mixed geometry/rotation, zoom/fit/navigation, outlines/text/search/links, tabs/restoration, side-by-side and simplified text view, offline security, Arabic/Urdu, accessibility, rendered UI review, bounded memory and exact owner/package gates.
- N5 bookmarks, N6 ink/annotations and every PDF mutation remain closed. N4 must prove source hashes unchanged.

## N4.1 partial checkpoint (2026-09-30)

- Added the first Atlas-owned read-session contract and focused lifecycle tests: asynchronous open states, duplicate-tab policy, deterministic tab activation/close, reopen revisions and stale-result rejection.
- Routed Library and direct local PDF opens into an initial in-app tab workspace instead of the external Windows reader. The workspace currently proves open/session/error state only; virtual page rendering remains N4.2 and is not claimed.
- Added opt-in local tab restoration, disabled by default and storing no passwords, plus clear missing, malformed, password-required and unsupported-security states.
- Local Visual Studio 2026/Qt 6.10.3 Debug build, complete 25/25 CTest suite and isolated-profile startup pass. N4.1 remains In progress pending its remaining component, sharing, Release, rendered accessibility/RTL and CI evidence.

## `2.0.0-beta.1` released (2026-09-28)

- Published the first accepted native Library beta as immutable tag `v2.0.0-beta.1` from verified N3 merge `739508e3e698016e8a6a4cb8b87c2b4aa418d66d`.
- Attached the exact Windows x64 ZIP and checksum file to the GitHub prerelease. The ZIP SHA-256 is `75b2ca930c60175e9e8dd97048fba62a131efc47b5bb26691e48b1004fe87692`.
- The beta remains an early evaluation build: it provides the accepted Library foundation and opens PDFs externally; the in-app Reader starts in N4.

## N3 owner acceptance (2026-09-27)

- Owner recorded exact `N3 PASS` after exercising checks 1–11, reviewing the filename-first corrections and receiving the completed Calibre 9.9 comparison for check 12.
- Promoted the native engineering version from `2.0.0-alpha.2` to `2.0.0-beta.1`, the planned first useful Library beta milestone.
- Added the frozen [N3 acceptance record](docs/baselines/N3_ACCEPTANCE.md) and synchronized live status documentation. The separate release act was completed on 2026-09-28 as recorded above.
- N4 may start only from the verified accepted `main` merge on `native-v2-n4-reader-foundation`; the completed N3 branch is deleted after ancestry and remote synchronization checks.

## Planning corrections (2026-09-27)

- Owner confirmed expanded offline 2.0 scope: complete annotation controls, E1 page organization, E2 original PDF text/image editing and equations, E3 forms, E4 secure redaction and E5 later-stage offline signatures. OCR, audio notebooks and online/collaboration remain excluded. Each stage has dependency qualification, actionable work, tests and owner gates; no implementation claim or version bump.
- N8/N9 planned release slots move to beta.14/beta.15 to accommodate E1–E5; N3 was subsequently accepted on 2026-09-27.

- Clarified the owner's competitor audit is about missing 2.0 capabilities and quality, not copying Foxit's design. Recorded supplied Xournal++ and separate Foxit Reader/Editor references, evidence limits, required annotation visibility and honest unsupported forms/signature behavior, plus explicit dispositions for notebook/audio/LaTeX/plugins, OCR, redaction, AI and suite features.
- Added concrete automated and owner tests for F1–F4; planned features remain unimplemented. N3 acceptance does not claim those later formats.

- Owner moved ebook/comic delivery before Windows 2.0: N7 → F1 EPUB → F2 CBZ/CBR → F3 user-owned, DRM-free AZW3, MOBI and PRC files → F4 KFX decision → E1–E5 offline editing → N8 backup/migration → N9 accessibility → RC/stable. Final planned N8/N9 slots are beta.14/beta.15.
- Added stage-owned competitive workflow requirements and tests for focused reading/history, document accessibility, active-content containment, durable ebook locations, pen controls, annotation lists, sorting/filtering, safe rename, offline read-aloud and mixed-format recovery.
- Synchronized release strategy, scope, documentation index and public roadmap. Added explicit open-source dependency obligations. N3 remains PDF-only and awaits owner acceptance.

## N1 to N3: engineering log (September 2026)

### N3 start (2026-09-27)

- Began N3 after N2 owner acceptance, merge, final CI, local/remote synchronization and cleanup were verified. Created `native-v2-n3-library-index-foundation` from accepted native `main` commit `84a9b45b10b24ece595bb7069136fefd2ed2cc5b`.
- Set N3 to In progress and N3.1 storage/schema as its first subgate. Added the binding N3 plan for database/repository/search, scanning, identity/reconciliation, Library UX, QA, owner review and beta stop gate, plus an evidence ledger with no tests/results claimed at start.
- At the initial N3 start record, product code and dependency pins had not yet been established. The engineering version remains alpha.2 until the N3 acceptance/first-useful-beta gates are met.
- Chosen and declared SQLite `3.53.4#1`/FTS5 on pinned vcpkg baseline `9e2895bf6afb246396d85232ba70fcfa1fa67ba1`; added a private SQLite-backed repository adapter with versioned transactional schema migrations, root/book/favorite/recents persistence, FTS triggers/rebuild and isolated CTest coverage. Windows Debug/Release builds and tests pass on CI. Existing root IDs and book locations cannot be reassigned to different paths/documents without an explicit reconciliation decision.
- First CI exposed two integration issues before N3.1 acceptance: an Arabic FTS assertion assumed stemming that `unicode61` does not provide, and the inherited selected-production-route job lacked the new pinned vcpkg setup. Corrected the fixture and configured that job with the exact baseline/toolchain; reruns are green. N3.1 storage/schema is verified, including the corrected runtime linkage in local and final Windows CI Debug/Release builds. N3.2 safe scanning is active. Search currently matches indexed tokens and does not provide Arabic morphological stemming.
- Started N3.2 with a path-only scanner and streaming native directory enumerator. It publishes bounded batches, supports cancellation and explicit unavailable/partial/limit outcomes, skips symlink entries and enforces depth/directory/file caps. Added deterministic fixture-based coverage plus a real Unicode-path filesystem smoke test; local and Windows CI verification pass. Scans do not mutate the index or remove missing records.
- Added explicit multi-root scanning at `609c8b9`: overlapping and nested roots publish each physical PDF path once, duplicate suppression is reported, root IDs are validated before scanning, and an unavailable root keeps its own outcome without invalidating successful roots. Local Visual Studio 2026 Debug and Release builds each pass 20/20 tests; final branch Debug/Release and inherited PDF checks also pass.
- Activated the database's scan-generation safety fields at `352c5d0`. Every root scan receives a durable generation; superseded scans cannot mark locations or overwrite newer outcomes; only a complete scan records a new completion time. Partial, interrupted and offline scans preserve the last trusted completion evidence and all indexed books. Local and Windows CI Debug/Release suites pass.
- Integrated bounded scans with durable root state at `38d3cab`. Existing locations are marked in the active generation; unknown paths stream forward for later identity inspection without creating or relinking documents; overlapping unknown paths are published once. Complete, partial, offline and cancelled outcomes update only the state they can prove. Local Visual Studio 2026 Debug and Release suites pass 20/20 each; final branch Debug/Release and inherited PDF checks pass.
- Added Qt PDF-backed library inspection at `30137a1`. Discovered files now have explicit readable, password-locked, malformed/unreadable, unsupported-security and missing states, with filename/metadata, page count and filesystem revision signals collected where available. The inspector never supplies or bypasses a password. Local Debug and Release suites pass 21/21 each; final branch CI is pending.
- Started N3.3 with an engine-independent identity policy and ADR-0005. Atlas may automatically relink a move only when a complete scan proved the old path missing and filesystem identity is preserved; surviving originals remain distinct copies, content-only matches remain ambiguous, and offline or incomplete roots never authorize guesses. Local Visual Studio 2026 Debug and Release suites pass 22/22 each. Durable reconciliation proposals/apply and restart coverage remain before this subgate is complete.
- Added SQLite schema v4 and durable reconciliation at `f278bec`. Atlas records completed scan generations and opaque filesystem identity, persists a reviewable pending proposal without changing the book, and revalidates every safety condition transactionally before a proven move is applied. Restart tests prove stable document identity and audit state; ambiguous offline proposals cannot apply and can be explicitly dismissed. Local Debug and Release suites pass 22/22 each. Native filesystem identity collection and remaining integration/owner evidence are still required.
- Added the native filesystem identity adapter at `fb84173`. On Windows it records the volume/file identifier via read-attributes-only handles with read/write/delete sharing; the portability boundary also has a POSIX device/inode implementation. Real filesystem tests prove stability across rename, a different identity for a byte-identical copy, Unicode paths and explicit missing-path state. Local Debug and Release suites pass 23/23 each.
- Integrated native identity with bounded scanning at `0ee0237`. Known paths initialize or confirm their stored native identity; a different filesystem object at the same path is emitted as a replacement candidate carrying the preceding Atlas document ID and is not silently marked current, reassigned or deleted. Local Debug and Release remain 23/23 green.
- Added the safe ingestion orchestrator at `8516cd0`. Completed discoveries now become either newly inspected stable documents or durable pending reconciliation proposals; proposals are never applied implicitly. A real Windows filesystem flow proves new ingestion, Unicode rename preview, explicit move application with the same Atlas ID, distinct byte-identical copies and ambiguous same-path replacement. Local Debug and Release suites pass 24/24 each.
- Delivered the real N3 Library workspace through `9753030`: background folder ingestion, safe search, per-folder/list/grid views, Favorites, Recents, explicit file-change review, English/Arabic RTL, keyboard shortcuts and plain unavailable/error states. Local Debug/Release remain 24/24.
- Replaced dated default controls with shared restrained button/input primitives and completed an actual rendered review through `5e15fb2`. The review removed a duplicated Add folder action and noisy ready banner, corrected navigation alignment/focus treatment, and verified English wide, 760 px narrow, Arabic dark and 200% layouts.
- Moved Library queries, mutations and scan preparation onto a serialized background worker at `d14f1ea`; the interface thread no longer performs SQLite work. Added a repeatable N3 Release benchmark at `dd47f4a`; on the named HP Victus/SK hynix NVMe fixture, 1,000 Unicode PDFs scanned in 1 ms, indexed in 541 ms and searched at 707 us p95 across 200 samples. Slower/removable storage remains an explicit owner test.
- Added exact N3 owner-package staging to Windows CI and a plain-language owner checklist. Automatic folder watching is not falsely claimed: N3 uses Add folder/Rescan; bounded/coalesced watching is assigned to N7 if introduced.
- The first exact-head strict Debug CI build exposed MSVC `C4702` inside Qt 6.10.3 generated QML cache code when `/WX` was enabled. Kept warnings-as-errors for Atlas sources and narrowly suppressed that upstream/generated warning on `atlas_reader`; a local `/WX` rebuild then passed before the CI retry.
- Closed the N3 implementation/automation gate at `acfe8df8f18ba59500d7a786c93bdf6df96cb16d`. Windows branch run `36290055257` and PR run `36290052467` pass Debug and Release, while selected-route, coordinate, fidelity and stress workflows pass on the same implementation head. GitHub artifact `10921014058` contains the exact owner package; its 40,056,052-byte ZIP has SHA-256 `6226b038a990497fe1799b3c500ac3e4273db2af0755b238b055c756c227037c`.
- Moved N3 to **Ready for owner test**, not Accepted. The owner must still complete the physical offline/removable-root, keyboard/Narrator, mature-product comparison and real-library checks and record explicit `N3 PASS`; N4 remains closed.
- A final documentation-head Release rerun exposed a nondeterministic parallel-build race: three inherited PDFium qualification probes could deploy the same `pdfium.dll` simultaneously and one copy received `permission denied`. Serialized those three Windows probe deployment targets while preserving parallel compilation elsewhere; this is build reliability, not a product-scope change.
- Added the owner-selected Atlas Reader application mark as a compressed transparent 1024 px master and a 99,055-byte Windows ICO with 16–256 px frames. Wired the ICO into the native executable resource and recorded source provenance, checksums and modification rules; the brand artwork does not change the restrained in-product UI language.
- Configured this PC for native work: added the installed Visual Studio CMake bin to the current user's PATH, bootstrapped vcpkg at the exact pinned baseline, and installed Qt 6.10.3 MSVC 2022 x64 with Qt PDF. Added the VS 2026 configure/build/test preset without changing the VS 2022 CI baseline. The initially self-referential `CMAKE_PREFIX_PATH` preset macro was corrected to inherit the parent environment. Local fixture setup now follows the same generators/validator as CI; full local Debug and Release builds each pass 20/20 tests.
- Local and GitHub link logs exposed MSVC `LNK4098` on SQLite test executables because `x64-windows-static` used a static CRT against Qt's dynamic CRT. Switched to the pinned vcpkg `x64-windows-static-md` triplet across presets, CI, and dependency/build documentation. Corrected local Debug/Release builds and final GitHub PR/push checks each pass all 20 tests; the final GitHub logs contain no linker warning. N3.1 remains verified and N3.2 scanning remains active.
- Updated live status pages and the document checker for checkpoint transitions; closed N2 records retain their historical `N2|accepted` status.
- Corrected the first N3 owner-test findings without opening N4: the Windows app target now launches as a GUI application without a background console; implausible embedded PDF metadata such as `1.docx`, raw `<...>` hex strings and old source paths falls back to the current PDF filename; and Library card actions now keep a consistent safe inset in wide, narrow and Arabic/RTL layouts. Clarified that N3 reviews only identity-sensitive moves/replacements, while first-page cover thumbnails remain an explicit N7 capability. N3 stays Ready for owner retest until the owner confirms the corrected package and completes the skipped comparison check.
- Corrected the second N3 owner-test metadata hierarchy after real PDFs exposed plausible but misleading embedded titles (`Binde.pdf`, `TIFF.pdf` and a wrapped PDF title). Library cards now use the real filename stem as the large primary name, show a distinct embedded/user-set document title underneath, show known author and actual extension as secondary information, and suppress generic unknown-author filler. The extension badge/type is data-driven rather than hardcoded for PDF, establishing the same protected-extension behavior for future EPUB and other admitted formats. The binding scope now requires future normal renames to edit only the stem and preserve the extension; metadata edits remain separate.
- Aligned normal Library, folder and Favorites ordering with the visible filename instead of hidden embedded title metadata. The shared filename/metadata/type contract explicitly covers EPUB, AZW3, KFX, MOBI, PRC, CBR and CBZ as future admitted formats without claiming that N3 can discover or open them; N3 remains PDF-only.
- Repaired this PC's native environment after owner retesting exposed a stale invalid Visual Studio Build Tools CMake PATH entry and a `VCPKG_ROOT` incorrectly aimed at Qt. The saved user environment now points to Visual Studio Community CMake 4.2.3, this checkout's pinned vcpkg tree and Qt 6.10.3; fresh Debug and Release runs each pass 24/24 tests without missing-Qt-DLL dialogs.
- Closed the previously vague post-PDF format gap with a dedicated roadmap and named checkpoints: non-DRM EPUB first, CBZ/CBR second, non-DRM AZW3/MOBI/PRC third, and KFX research-only until a lawful maintainable route is proven. Each track now has security, accessibility, RTL, performance, interoperability, preservation and explicit owner-PASS gates; this planning does not expand the current PDF-only N3 implementation or Windows 2.0 scope.
- Made format readiness a binding N4–N11 review rule: shared book identity, Library, metadata, search, progress, backup and UI models must avoid accidental PDF-only assumptions, while PDF rendering, coordinates, security and writes remain correctly isolated and rigorously PDF-specific. Added F1–F3 and the non-promissory KFX research gate to the release ledger.

### N2 owner acceptance (2026-09-27)

- Moved seven PDF regression workflow push triggers from the retired N2 branch to permanent `main`, preserving their PR triggers. Performance and qpdf qualification retain PR/manual triggers. This keeps accepted PDF checks active after branch cleanup.

- Rewrote the public README with a reader-focused introduction, explicitly planned benefits, honest current availability, next stages and ways to follow the project. Added `docs/DEVELOPER_GUIDE.md` for technical orientation and linked the existing authoritative build, architecture, QA and evidence documents. No product scope or acceptance requirement changed.

- Adopted permanent branch names at the owner's request: native development is `main`, and the discontinued Flutter backup is `legacy/flutter`. Renamed both existing branches without rewriting commits; synchronized local tracking, public notices and workflow documentation. Future checkpoints do not rename either permanent branch.

- Merged N2 PR #4 after all 20 final-head checks passed. Removed four obsolete remote branches and the completed local N2 branch; preserved two unmerged historical branches through explicitly non-release `archive/*` tags. Only native integration and the obsolete Flutter backup remain. Exact recovery references and worktree purposes are recorded in `docs/baselines/N2_ACCEPTANCE.md`.

- Repository landing page and default file tree now target native development (`main`); Flutter `legacy/flutter` is a secondary obsolete backup/reference, with development stopped.

- Removed unreferenced `DO_NOT_USE.tmp` and obsolete encrypted A013 PDF/generator; canonical A013 is image-only and encrypted-write coverage uses manifest/CI-qualified A015. Deleted files remain recoverable from Git history.
- Closed the superseded Flutter roadmap PR #2 after publishing the discontinued-development notice.

- Owner explicitly tested and approved N2 with `N2 PASS`; ADR-0004 is Accepted.
- Added `docs/baselines/N2_ACCEPTANCE.md` with evidence identity, integration route, future obligations and the stop before N3.
- Corrected Git policy: native checkpoint PRs target `main`; `legacy/flutter` retains the discontinued Flutter reference.
- Published that Flutter development has stopped and C++/Qt native development is active.
- At N2 closeout N3 was Not started. The engineering version remained `2.0.0-alpha.2`.

- Audited every tracked Markdown plan/evidence file for status, route and
  checkpoint-ownership drift; corrected the live N2 state and the final Qt
  PDF/qpdf responsibility route without rewriting historical measurements.
- Added a binding N0–N11 QA/owner-test matrix, assigned every N2 limitation to a
  named implementation checkpoint and release blocker, and filled missing QA
  gates for N3–N11 including Windows integration, settings and diagnostics.
- Added an explicit Git/documentation workflow plus automated Markdown link,
  live-status and checkpoint-gate validation in CI.

### N2: PDF engine qualification spike (`2.0.0-alpha.2`)

- N1 was explicitly Accepted by the owner on 2026-09-22 and merged into the accepted integration line at `f8bdc2e5bc74ccb94d593e7a7e5307ae6163afe2`.
- Opened dedicated branch `native-v2-n2-pdf-engine-qualification` from that exact accepted N1 state; `main` remains untouched.
- Advanced native prerelease identifier from `alpha.1` to `alpha.2` without adding a production PDF engine dependency.
- Added `docs/N2_PDF_ENGINE_QUALIFICATION_PLAN.md` defining N2 scope, exclusions, phases, normalized responsibilities, fixture classes, performance rules, hard blockers and owner stop gate.
- Added `docs/baselines/N2_PDF_ENGINE_MATRIX.md` as the binding evidence table. Untested or undecided capabilities remain explicit rather than guessed.
- Added Proposed `ADR-0004-pdf-engine-responsibilities.md`; its frozen decision now selects official dynamic Qt PDF 6.10.3 plus the qpdf 12.4.1 CLI, but it cannot become Accepted before final strict CI and explicit owner `N2 PASS`.
- Added deterministic PDF fixture provenance/privacy/checksum/mutation rules under `tests/fixtures/pdf/`.
- Updated `AGENTS.md` so coding agents operate under N2 boundaries and cannot drift into production Reader, SQLite/index, bookmarks, annotations, migration or installer work.
- Refreshed dependency/upstream catalogs with Qt PDF, PDFium and qpdf qualification constraints.
- Preserved the split-engine possibility: read/render/search/navigation and structural/security/transformation responsibilities may be assigned separately behind Atlas-owned normalized contracts.
- Qualified Qt PDF 6.10.3 core read/text/render behavior on the deterministic corpus without linking Qt PDF into the product shell/domain boundary.
- Qualified PDFium `156.0.8066.0` / `chromium/8066` through a checksum-pinned non-V8 Windows x64 probe package; retained the upstream rule that public PDFium API execution must be serialized.
- Qualified outline/link semantics in both read engines; recorded Qt's duplicate raw external-URI row and required Atlas semantic de-duplication.
- Added deterministic A006 Unicode evidence covering Arabic, tashkīl, mixed Arabic/English, Urdu and Unicode outlines/search. Both engines preserve tested code points but require Unicode normalization before equality/index/search comparison for the vocalized source-order case.
- Added malformed/password fixtures and semantic error-state qualification for Qt PDF/PDFium.
- Added repeated Release performance probes with 3 warmups + 31 measured iterations, while explicitly avoiding a false winner claim from non-equivalent Qt/PDFium search execution models.
- Added qpdf 12.4.1 structural/security/transformation qualification from the first-party MSVC64 package with exact asset checksum and preservation assertions.
- Qualified qpdf user/owner password state and restricted permission inspection on deterministic R2 fixtures; legacy RC4 exists only as test data.
- Qualified qpdf no-op rewrites and controlled ASCII/Unicode existing-outline title mutation while preserving explicit unrelated-document invariants.
- Recorded that qpdf may renumber indirect objects, so PDF object numbers are not Atlas portable identity.
- Added A010 synthetic `/Sig` + `/DocMDP` evidence and established the signed/certified pre-mutation interlock: Atlas must detect before mutation and must never equate surviving signature dictionaries with preserved cryptographic validity.
- Added A011 rendering-fidelity evidence covering effective CropBox geometry, 90° rotation, semantic vector landmarks at 1×/2×, annotation off/on behavior and engine-specific native blank backgrounds. Atlas owns background/compositing policy.
- Added the Atlas portable page-space contract: effective visible page, upper-left origin, X right, Y down, units PDF points.
- Qualified link/search rectangle normalization across normal, cropped and rotated pages; recorded that Qt raw rotated search rectangles can have negative width and must be canonicalized.
- Added A012 explicit `/XYZ` destination evidence. Normal targets pass in both engines; PDFium directly normalizes the 90° target, while Qt requires structural rotation metadata external to `QPdfLink` to complete portable destination normalization.
- Added dedicated stress/concurrency evidence: 500 complete open/render/text/close lifetimes per read engine and a 4-producer × 250-request PDFium queue with exactly one PDFium worker/API lane. All 1,000 queued jobs completed, producer-side PDFium calls remained zero, maximum active PDFium API execution remained one, and shutdown was clean.
- Recorded working-set trends from the 500-cycle stress run without inventing a universal leak threshold. Qt showed a larger upward working-set trend than PDFium in this one synthetic hosted-runner series; it is retained as follow-up evidence rather than declared a leak.
- Added `docs/baselines/N2_STRESS_CONCURRENCY.md` with exact stress implementation/run/artifact identities and architectural serialization conclusions.
- Added `docs/baselines/N2_PRODUCTION_DISTRIBUTION.md` separating qualification packages from shippable routes: official dynamic Qt if selected; Atlas-owned pinned upstream PDFium source build if selected; first-party qpdf CLI process boundary as the current lower-coupling structural route.
- Recorded production compliance requirements for exact provenance, runtime-file inventory, license/NOTICE/SBOM bundle, security-update ownership and rollback before any selected component is promoted to a release dependency.
- Closed B1 image-only rendering, B2 real-font Arabic/Urdu rendering, B3 full outline mutation breadth, and B4 permitted encrypted-write preservation with bounded CI evidence.
- Repaired A015's invalid missing resource dictionary, added strict source validation, and corrected the qpdf permission assertion to read the JSON v2 `encrypt.parameters.P` field.
- Froze the selected production route as official dynamic Qt PDF 6.10.3 for read/render/text/navigation plus the first-party qpdf 12.4.1 CLI for structural/security/write; standalone PDFium remains qualification-only because an official Atlas-controlled source-build route was not frozen.
- Added selected-route CI that disables standalone PDFium, runs the Qt PDF and six qpdf regression slices, stages and smoke-tests the actual Windows runtime, enforces qpdf file hashes, rejects `pdfium.dll`, and emits deployed-file, SPDX, license, attribution, update and rollback evidence.
- Measured the staged qualification package at 64,069,704 bytes across 30 files: 54,965,368 bytes for the deployed Qt/read route and 9,104,336 bytes for qpdf.
- Strict CI passed on the synchronized implementation/documentation head; owner review and explicit `N2 PASS` followed on 2026-09-27.
- Kept N3 and all later product-feature checkpoints closed until N2 is explicitly Accepted.

### N1: Windows toolchain + empty-shell baseline (`2.0.0-alpha.1`) (Accepted)

- N0 was explicitly Accepted by the owner on 2026-09-22.
- Created dedicated branch `native-v2-n1-toolchain-baseline`.
- Advanced native prerelease identifier from `alpha.0` to `alpha.1`.
- Aligned local CMake presets with the Visual Studio 17 2022 x64 generator used by CI instead of using a separate Ninja path.
- Added a Debug + Release Windows CI matrix.
- Added strict Atlas-owned compiler policy: `/W4 /permissive- /Zc:__cplusplus`, with `/WX` in CI.
- Added privacy-safe Qt logging categories for startup, UI, and performance diagnostics.
- Added local-only numeric metrics for QML load, first swapped frame, resize frame intervals, and clean shutdown.
- Added deterministic `--benchmark-shell` resize exercise and `--quit-after-ms` lifecycle test option.
- Added `--language en|ar`, `--theme system|light|dark`, and `--metrics-file` shell test controls.
- Added live English/LTR ↔ Arabic/RTL direction proof in the empty shell.
- Added light/dark shell proof without introducing a production theming system.
- Added `tools/bench/measure-windows-shell.ps1` for physical-machine startup, memory, CPU, and frame baseline measurement.
- Added ignored `artifacts/` output for machine-specific benchmark data.
- Added `docs/TOOLCHAIN.md` and N1 baseline/qualification records.
- Added ADR-0003 documenting the reproducible public Qt 6.10.3/MSVC 2022 alpha pin.
- Added a self-contained Release qualification artifact produced with `windeployqt` so owner hardware testing does not require a local compiler/Qt install.
- Added CI syntax/runtime validation for PowerShell qualification scripts before packaging.
- Physical testing on Windows 11 / Core i7-14650HX / RTX 4070 Laptop / 144 Hz verified English/LTR, Arabic/RTL, mixed script, light/dark, 100%/200% scale and clean startup/shutdown.
- Initial physical measurements exposed a `WaitForInputIdle` sampler defect and empty-shell startup around 1.8–2.2 seconds, so N1 remained open while the issue was attributed instead of normalized.
- Reworked the physical harness to wait for Atlas's own first-frame metric, reject dead-process samples, capture power/storage/DPI context, preserve packaged commit identity, and report startup p50/p95.
- Added staged startup instrumentation around application, QML engine/load and first frame.
- Switched the N1 shell to compile-time `QtQuick.Controls.Basic` while retaining Atlas palette/RTL behavior.
- Isolated first meaningful text/font initialization as the dominant Windows startup cost and compared Windows font engines on a temporary diagnostic branch.
- Adopted `fontengine=gdi` through packaged `qt.conf` for the N1 Windows shell after measured comparison; documented it as a qualified Windows decision with later re-evaluation conditions rather than a universal permanent claim.
- Final Arabic warm first-frame p95 measured `772.875 ms`.
- English 22-run confirmation measured warm p50 `365.941 ms`, p95 `1014.827 ms`, with a temporary system-wide slow cluster and recovery; owner explicitly accepted this measured English startup tradeoff.
- Fixed a focused keyboard activation defect discovered before acceptance by handling Enter/Return on the N1 buttons; owner physically retested and passed the correction.
- Accepted user-qualified runtime commit: `73f567cf2c557f185371d7f944ebf6d69453105a`, artifact digest `sha256:0fa2b638c5e17e90a30f43c117f4c5f74b509fade31108cfe9119e7a86c17d88`.
- Owner explicitly recorded `N1 PASS` on 2026-09-22.
- Added the repository rule: **a passed checkpoint cannot be reopened without new evidence of a user-facing regression.**
- Merged N1 PR #3 into `native-v2-bootstrap` at `f8bdc2e5bc74ccb94d593e7a7e5307ae6163afe2`.
- PDF engines, qpdf, SQLite/FTS5, scanner, production Library/Reader/Bookmarks, annotations, migration, and installer implementation remained outside N1.

### N0: Native 2.0 bootstrap program (`2.0.0-alpha.0`) (Accepted)

- Established C++23 + Qt Quick/QML + CMake successor architecture.
- Added pure C++ contracts for document capabilities, PDF engine, filesystem, and library index.
- Added minimal Qt Quick application shell and native smoke test.
- Added Windows CI and corrected its public Qt/toolchain configuration after early bootstrap runs exposed reproducibility issues.
- Added project-local CodeGraph and GitHub connector/MCP configuration.
- Defined the native release line through `2.0.0`: N0–N2 alphas, N3–N9 betas, N10 RC, N11 stable Windows 2.0.
- Expanded `CHECKPOINTS.md` into explicit subgates, owner evidence, and release mapping.
- Added complete Windows 2.0 product scope with P0/P1/P2/deferred boundaries.
- Added open-source dependency/tool/plugin policy including vcpkg manifest direction, PDF-engine qualification, testing/profiling/accessibility tooling, AI-agent guardrails, and a concrete upstream project catalog.
- Added quality/testing/preservation/failure-injection strategy.
- Added security/privacy threat model and vulnerability-reporting policy.
- Added UX/accessibility/Arabic/RTL design contract.
- Added competitive baseline/differentiation strategy covering mature PDF readers/editors without turning feature-count parity into the product goal.
- Added release strategy, ADR process, vcpkg dependency ADR, and development workflow documentation.
- Expanded licensing/third-party/SBOM guardrails.
- Added measurable provisional performance budgets and benchmark hygiene.
- Added Atlas-owned data/format contracts covering document identity, destinations, bookmark overlay states, versioned interchange, backups, and migration boundaries.
- Added a product/engineering success scorecard so beta progression is measured by safety, correctness, responsiveness, accessibility, interoperability, and resource use rather than feature count.
- Added a living risk register for engine, corruption, licensing, C++ safety, portability, accessibility, migration, packaging, scope, and performance risks.
- Added `docs/N0_HANDOFF.md` as the explicit owner-review/acceptance checklist.
- Explicitly kept production PDF engines, SQLite, scanning, reader features, bookmarks, annotations, migration, and installer code out of N0.

### N0 CI findings and verification

Early CI runs exposed two useful setup defects:

1. Public `aqtinstall` could resolve Qt 6.11.2 but could not locate its Windows repository XML, so public CI moved to a reproducibly installable Qt 6.10.3 pin.
2. `CMakeLists.txt` incorrectly hard-required the exact Qt 6.11.2 patch while CI intentionally used a compatible patch. Application source now states the Qt 6.10 API floor while exact patch selection belongs to the toolchain policy.

The Windows runner was pinned to Windows 2022 with the Visual Studio 17 2022 x64 generator to match the MSVC 2022 Qt kit instead of inheriting changing `windows-latest` toolchains.

N0 passed branch-head Windows Qt installation → CMake Configure → Release Build → CTest and was explicitly Accepted by the owner on 2026-09-22.

## Versioning

The native successor belongs to the `2.0.0` release line.

- `2.0.0-alpha.0` (N0 bootstrap) **Accepted**
- `2.0.0-alpha.1` (N1 Windows/toolchain baseline) **Accepted**
- `2.0.0-alpha.2` (N2 PDF-engine qualification) **Accepted**
- `2.0.0-beta.1` onward, usable feature checkpoints from N3
- `2.0.0-rc.N`: release qualification
- `2.0.0`: accepted stable Windows release

The rules are in [WORKFLOW.md](docs/WORKFLOW.md#5-versions-and-releases).

A failed operating-system replacement is now hash-checked before clearing its
journal: if the destination differs from the original, the result is recovery
required and the backup/journal remain. A regression simulates a destination change
at this failure boundary. This avoids treating the OS error code as proof that
nothing changed.

N5 language review in progress: simplified Urdu import/export and bookmark-destination labels, standardized Arabic bookmark wording, corrected the font contract, and added explicit language/rendering/menu-size closure gates. Runtime qualification remains open.

- N5 UI repair: keep an explicit system font for Latin text, preserve the bundled Arabic/Urdu fonts, and size bookmark-menu rows from shaped text instead of the Basic style background minimum. Constrain overflow to the window with a visible scrollbar; wider language/size qualification remains open.

- Clarified N7 library scope after owner feedback: covers, selectable title/filename display (book-title default), separate local/PDF metadata editing, and extension-safe file rename now have explicit N7-LIB-01–04 requirements and tests. These are planned, not features in the N5 build.

- Repair library grid card height using Arabic/Urdu/Latin font metrics so the action row has reserved space; add a grid QA entry point. Load Preferences on request to reduce startup work, preserving its window-relative placement. Startup remains above target. Urdu Preferences now uses the familiar سیٹنگز label.

- Startup: the bundled Arabic/Urdu fonts are registered once before the interface loads, instead of from QML after text had already used the font list (which made Windows re-read every installed font). Windows startup is now measured in CI.
- Safe save: a full backup drive no longer locks the book behind a false "interrupted save"; a save cut off by an unplugged drive settles by itself when the drive comes back unchanged.
- Screen readers: bookmark rows are announced as a tree (level, open/closed, page, state); option buttons, check boxes and every menu command are reachable. A new automated accessibility check covers ten screens in three languages.
- Arabic and Urdu wording made consistent (zoom vs window size, "protected" vs "saved", one spelling of PDF and bookmark).
- Urdu library sidebar rows no longer overlap.
