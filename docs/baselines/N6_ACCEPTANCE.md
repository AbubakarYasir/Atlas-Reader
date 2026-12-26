# N6 Ink and Annotations Acceptance

**Checkpoint:** N6, Ink + annotations

**Version:** `2.0.0-beta.4`

**Accepted:** 2026-12-26

**Owner decision:** tied to the checks, in the owner's words (below), treated as `N6 PASS`

## Accepted result

Atlas marks, writes and draws on PDF pages, and saves that into the PDF as standard comments that Foxit, Acrobat and other readers show and change. The Comments panel sorts, filters, searches, answers and exports them. Everything stays in Atlas when a PDF may not be changed. On the owner's wish of 2026-12-22 the features of N1 to N5 were also raised to the level of Foxit or better.

The owner followed the work every day from 2026-12-22, named faults and chose from pictures. On 2026-12-26 he wrote: "i pass the n6 when you pass it", and then: "you have to do qa first, when all qa is finished and checks then you do that". So the checks below decided. He did not fill in the form of the [review guide](../N6_REVIEW.md). He also said to leave out one more review by a second tool for now.

## What was checked

The [evidence ledger](N6_INK_ANNOTATIONS_EVIDENCE.md) has the numbers.

- All 132 tests, Debug and Release, and the text, link, font and string checks. The release is merged only when Windows CI and the N2 workflows are green on its exact commit.
- The whole program, used by name as a person would: 34 sittings, also on a very slow computer, and users who press at random in three languages.
- 236 real Arabic and Urdu books read again; 212 real books saved; saved books opened in Foxit, MuPDF and PDF4QT.
- 300 sudden endings and 1,000 harmed PDFs: nothing stored was lost, no crash.
- A library of 4,585 books and 778 bookmarks from beta 3.1: all of it is there after the upgrade, and the copy from before the upgrade opens in beta 3.1.
- Three independent readings of the code; every finding repaired or refused with a reason.
- Every screen looked at in English and Urdu, light and dark, at 200% in all three languages, and beside Foxit.
- Accepted with the stage: [ADR-0012](../decisions/ADR-0012-annotation-model-and-pdf-route.md) and [ADR-0013](../decisions/ADR-0013-one-arabic-script-font.md).

## Not tested by anyone yet

- A real pen, a real touch screen, and how Narrator sounds. Their parts are tested by machine only. → N9 and N10
- Windows contrast themes and 200% on a real screen, two screens of different scaling, sleep and wake. → N10

## Open items carried forward (not blocking)

- A benchmark program for the reader, a recorded run with a library of 10,000 books, clang-tidy and a nightly run. → N10
- "Unknown publisher" until a DerekSol certificate signs the setup. → N11
- Beta 3.1 and earlier cannot open a library that beta 4 has used; they end without a message. Beta 4 keeps a copy from before the upgrade and the guide says how to use it.
- Features that belong to later stages are listed in [CHECKPOINTS.md](../../CHECKPOINTS.md) and [FOXIT_PARITY.md](../FOXIT_PARITY.md).

## Frozen boundaries

- The library format is version 6. A change needs version 7 and a new step.
- The comments file stays `1.0.0`; the bookmark file stays `1.0.0`.
- Atlas writes a PDF only when the user saves, always checked and with a backup.
