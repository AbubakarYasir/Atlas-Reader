# N6 Ink + Annotations: Owner Review Guide

<!-- atlas-status: N6|in-progress -->

Ten checks, about 45 minutes. The machine tests are done and listed in the [evidence ledger](baselines/N6_INK_ANNOTATIONS_EVIDENCE.md). This review is for what only you can judge: how writing feels, whether the words and screens are right, and your own pen, screen and books.

## Before you start

- Extract the whole review ZIP into a new folder and run `atlas_reader.exe`, or run the setup, which updates the Atlas you have.
- **Work on copies of your PDFs.** Save writes comments into the PDF. Atlas keeps a backup each time, but copies let you try anything.
- Have ready: an Arabic book and an Urdu book with selectable text, a long book, and a locked PDF (`A015_encrypted_outline_rc4_40.pdf` in `samples`, password **atlas-user**).

## Checks

1. **Mark while you read** (5 min). Select a line of Arabic, then a line of Urdu. Highlight one (**Shift+H**), underline the other (**Ctrl+U**). The colour covers whole words, vowel marks included. After one mark the Hand is back; *Keep Tool Selected* changes that: Comment tab, Manage Comments.
2. **Hand and Select Text** (3 min). The Hand moves the page. *Select Text* shows an arrow, and an I only over words. Neither should ever surprise you.
3. **Notes** (5 min). Right-click a page, *Add Note Here*, and write in Arabic, Urdu and English. Open the Comments panel and reply to it. Set a status and tick it. Close Atlas without saving and open the book again: everything is there.
4. **Write by hand** (5 min, best with your pen). Pencil, highlighter pen, eraser. Draw fast, slow, long and short; zoom and turn the page in between. Hold still at the end of a rough line or circle and it becomes a neat one. Is there any delay you can feel?
5. **Shapes and typed text** (5 min). Arrow, rectangle, cloud, text box with Urdu in it. Move, resize and turn them. Change colour and thickness in the Format panel, or the colour with **Shift+1** to **Shift+0**, as in Foxit. **Ctrl+Z** takes back one step at a time.
6. **Save, then another reader** (7 min). **Ctrl+S**, then open the same file in Foxit. The comments are there, look the same, and can be changed. Change one in Foxit, save there, and open it again in Atlas.
7. **Files Atlas must not change** (3 min). Open the locked sample and `A018_self_signed.pdf`. You can write in both. Save says plainly why it cannot change the file and offers a copy.
8. **Find and export** (4 min). Search a word with *bookmarks* and *comments* included. Then Comment tab, Export: all comments as a PDF summary, and the highlighted text.
9. **Look and words** (5 min). Go through the menus, Preferences and the File page in English, Arabic and Urdu, light and dark (the language button is beside the search in the title bar), beside Foxit. Write down every word or shape that looks wrong.
10. **Your eyes and ears** (3 min). Turn on Narrator (**Win+Ctrl+Enter**), go through the ribbon and one comment, and listen. If you have a touch screen, scroll and pinch with your fingers.

## Not checked by anyone yet

A real pen, a touch screen, the sound of Narrator, and the contrast themes on a real Windows desktop (their pictures were looked at). They need your hands, so a skipped check 4 or 10 stays open.

## Your reply

```text
N6 REVIEW · build commit: <from BUILD-INFO.json>
1 Mark while you read: PASS / FAIL / SKIPPED (why)
2 Hand and Select Text: …
3 Notes: …
4 Write by hand: …
5 Shapes and typed text: …
6 Save, then Foxit: …
7 Files Atlas must not change: …
8 Find and export: …
9 Look and words: …
10 Narrator and touch: …
Overall: N6 PASS / FAIL
Notes and pictures:
```

A skipped check is not a pass, so say why it was skipped. A problem is fixed and gets its own test, and then only the failed checks are repeated. Writing **N6 PASS** approves the stage, its merge into `main` and the release of `2.0.0-beta.4`.
