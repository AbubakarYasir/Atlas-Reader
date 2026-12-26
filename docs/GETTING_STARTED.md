# Getting started with Atlas Reader

This guide is for readers, not developers. It takes about five minutes.

Lines marked **next beta** are finished in the code but not in the current download, `2.0.0-beta.3.1`.

## 1. Install

1. Get the file that ends in `setup-x64.exe` from the [download page](https://github.com/AbubakarYasir/Atlas-Reader/releases/tag/v2.0.0-beta.3.1).
2. Run it. If Windows says "Windows protected your PC", choose **More info**, then **Run anyway**. The setup is not signed yet, so Windows doesn't know its maker.
3. Choose who it is for. For yourself alone, no administrator password is needed.

The ZIP file on the same page is a copy that runs without setup. Unpack all of it into a folder, then start `atlas_reader.exe`.

A newer setup goes over the old one. Your books, bookmarks and settings stay.

## 2. Choose your language

Press the button with two letters beside the search, at the top right. Choose English, Arabic (العربية) or Urdu (اردو), and the whole app changes. In beta 3.1, which has no such button, press **Ctrl+K** and go to **Languages**.

## 3. Add your books

![The Library](images/library.png)

- Press **Add Folder** and choose the folder where your PDFs are. Atlas reads the list and leaves the files where they are.
- Type a title, an author or a file name in the search box.
- The star puts a book in **Favorites**.
- To read one PDF without adding a folder, press **Ctrl+O**.
- After you add or move files, press **Rescan** (F5).

## 4. Read

| To do this | Press |
|---|---|
| Go to a page | **Ctrl+G** |
| Find a word in the book | **Ctrl+F**, then **Enter** for the next one |
| See all results in a list | **Ctrl+Shift+F** |
| Make the page larger or smaller | **Ctrl++** and **Ctrl+-**, or Ctrl with the mouse wheel |
| Fit the page, or its width | **Ctrl+0**, **Ctrl+2** |
| Go back to where you were | **Alt+Left** |
| Hide the toolbars | **Ctrl+H** |
| Fill the screen | **F11** |

Search finds Arabic and Urdu words with or without vowel signs. A scanned book has pictures of words, not words, so search can't look inside it. Atlas tells you when a book is like that.

## 5. Make bookmarks

![Bookmarks beside a page](images/bookmarks.png)

1. Go to the page and press **Ctrl+B**.
2. Type a name that says what is there.
3. To put it under the bookmark above it, right-click it and choose **Nest Under Bookmark Above**. In the **next beta** this is **Move**, then **Demote**.

The **next beta** also has notes and tags for each bookmark, in **Properties**. They stay in Atlas and are not written into the PDF.

## 6. Mark and write (next beta)

![Comments on a page](images/comments.png)

Select words, then press **Shift+H** to highlight or **Ctrl+U** to underline. **Ctrl+Shift+N** adds a note, **Shift+P** is the pencil and **Shift+X** the eraser. All the tools are on the **Comment** tab, and the Comments panel lists everything you marked.

## 7. Save

Your work is kept in Atlas as you make it. It goes into the PDF only when you press **Ctrl+S**.

- Atlas writes a new file, checks it, keeps a backup of the old one, and only then puts the new one in its place.
- If the PDF is locked, signed or read-only, Atlas says so. Your work stays in Atlas.
- If another program changed the PDF, Atlas stops and tells you. It doesn't write over the change.

## Common questions

**Where is my work kept?** In `%APPDATA%\Atlas Reader\Atlas Reader Native`. Paste that into the address bar of File Explorer to see it.

**Does Atlas send anything about me?** No. It only asks GitHub whether there is a newer version, and you can turn that off in Preferences, General.

**A book says Missing or Folder offline.** The file was moved, or its drive is not connected. Connect the drive and press Rescan. Atlas doesn't delete your work on that book.

**What if I remove Atlas?** Your books and your work stay on the computer.

**How do I open PDFs with Atlas by default?** Preferences, General, **Set as Default**. Windows then asks you to confirm.

**Something is wrong.** [Open an issue](https://github.com/AbubakarYasir/Atlas-Reader/issues) and say what you did, what happened and which version you have (Help, About Atlas Reader). Please don't attach private books.
