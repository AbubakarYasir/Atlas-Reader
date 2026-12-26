<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/branding/atlas-reader-name-dark.svg">
  <img src="assets/branding/atlas-reader-name-light.svg" alt="Atlas Reader" width="380">
</picture>

### Less searching. More understanding.

Atlas Reader is a PDF reader and book library for Windows. It is made for people who read many long books. The whole app is in English, Arabic (العربية) and Urdu (اردو).

<!-- atlas-status: N7|planned -->

**[Download the current beta](https://github.com/AbubakarYasir/Atlas-Reader/releases/tag/v2.0.0-beta.4)** · [Getting started](docs/GETTING_STARTED.md) · [What's new](CHANGELOG.md) · [What comes next](#where-it-stands)

![A book open in Atlas Reader, with its bookmarks beside the page](docs/images/bookmarks.png)

## What you can do with it

| | In the beta now |
|---|---|
| **Keep your books together** | Add your folders and find any book by title, author or file name. Books you move, or keep on a drive that is not plugged in, are not forgotten. |
| **Read** | Tabs, page thumbnails, zoom, reading colours, and search that understands Arabic and Urdu spelling. |
| **Build bookmarks** | Nest them as deep as you like, find them again, and save them into the PDF. If a PDF can't be changed, Atlas keeps your bookmarks beside it. |
| **Use your own language** | The whole app in English, Arabic or Urdu, laid out from the right where it should be. Your notes can be in any language. |
| **Keep it private** | No account and no tracking. Your books and notes stay on your computer. |

### Coming in the next beta

Highlights, notes, shapes, typed text and a pen. They are saved as normal PDF comments, so other PDF readers show them too.

![Highlights and notes on a page, listed in the Comments panel](docs/images/comments.png)

<details>
<summary>More pictures: Library, Search, Urdu, Arabic and dark mode</summary>

**Library**

![The Library with a list of books](docs/images/library.png)

**Search**

![Search results beside the page](docs/images/search.png)

**Urdu**

![Atlas Reader in Urdu with an Urdu book](docs/images/urdu.png)

**Arabic**

![Atlas Reader in Arabic with an Arabic book](docs/images/arabic.png)

**Dark mode**

![Atlas Reader in dark mode](docs/images/comments-dark.png)

</details>

The pictures show the version being built now, with sample books made for them.

## Install

1. Open the [download page](https://github.com/AbubakarYasir/Atlas-Reader/releases/tag/v2.0.0-beta.4) and get the file that ends in `setup-x64.exe`.
2. Run it. Windows may say "Windows protected your PC", because the setup is not signed yet. Choose **More info**, then **Run anyway**.
3. Press **Add Folder** and choose the folder where your books are.

It is a beta, so keep a copy of PDFs that matter to you. The [getting started guide](docs/GETTING_STARTED.md) goes on from here.

## Where it stands

| Step | What it brings | Status |
|---|---|---|
| Foundation (N0 to N2) | The Windows app and its PDF engine | Done |
| Library (N3) | Folders, search, Favorites, recent books | Released in [beta 1](https://github.com/AbubakarYasir/Atlas-Reader/releases/tag/v2.0.0-beta.1) |
| Reader (N4) | Reading, find and search, page thumbnails, links | Released in [beta 2](https://github.com/AbubakarYasir/Atlas-Reader/releases/tag/v2.0.0-beta.2) |
| Bookmarks (N5) | Editing bookmarks, safe saving, the installer | Released in [beta 3](https://github.com/AbubakarYasir/Atlas-Reader/releases/tag/v2.0.0-beta.3) and [3.1](https://github.com/AbubakarYasir/Atlas-Reader/releases/tag/v2.0.0-beta.3.1) |
| Pen and comments (N6) | Highlights, notes, shapes, pen | Released in [beta 4](https://github.com/AbubakarYasir/Atlas-Reader/releases/tag/v2.0.0-beta.4) |
| **Everyday tools (N7)** | Printing, covers, sorting, collections, tags | **Next** |
| Backup (N8) | Back up, restore, move from the old app | Planned |
| Finish (N9 to N11) | Language, accessibility and speed checks, then 2.0 | Planned |

There is no release date yet. After 2.0 come e-books, comics, PDF editing and other systems than Windows: see [after 2.0](docs/AFTER_2_0.md).

## Questions and problems

[Open an issue](https://github.com/AbubakarYasir/Atlas-Reader/issues). Please don't attach private books. For a security problem, read [SECURITY.md](SECURITY.md) first.

## For developers

Atlas is written in C++23 with Qt. Start with the [documentation index](docs/README.md): it leads to the [plan](PLAN.md), the [progress page](CHECKPOINTS.md), [building](docs/BUILDING.md) and [contributing](CONTRIBUTING.md).

The earlier Flutter app is no longer developed. It is kept on the [`legacy/flutter`](https://github.com/AbubakarYasir/Atlas-Reader/tree/legacy/flutter) branch.

---

Atlas Reader is made by [DerekSol](https://dereksol.com). Write to info@dereksol.com for software, websites and branding.

Its own code is under the [MIT license](LICENSE). Other parts keep their own licenses: see [what Atlas is built with](docs/DEPENDENCIES.md).
