# Atlas Reader terminology (English · العربية · اردو)

<!-- atlas-status: N6|in-progress -->

One word per concept, in every screen, tooltip, menu and message. English follows Foxit PDF Reader and Windows wording; Arabic is clear modern professional Arabic; Urdu is everyday software Urdu with the loanwords people already use (فائل, ٹیب, زوم). A new string uses the term below or adds it here first. Owner directive, 2026-12-10 ([PLAN.md decision log](../PLAN.md#9-decision-log)).

## Rules

- **Follow Foxit's English** for its commands and settings ("Restore last session when application starts", "Restore last view settings when reopening", "Page Display", "Identity"). Where Foxit's own label is unclear out of context, use the plain Windows word and note it here.
- **Arabic and Urdu readers get the word they know** (owner, 2026-12-22): "even if it's like roman version of english but something common to urdu readers and same for arabic". The measure is Windows, Edge, Chrome, Android, Office and Firefox in that language. So ہائی لائٹ کریں and ان ڈو کریں, but محفوظ کریں and حذف کریں, which all of them write. A new text goes through the same test.
- **Use the word other software uses** (owner, 2026-12-22). Before writing a new label, find what Foxit, Acrobat, Office or Windows calls the same thing and use it. A button that opens the file window is "Save As…", never "Choose Name…".
- **No invented headings.** A heading names what its settings do. "Basic Tools" over one Touch mode check box was wrong; it is now "Interface".
- **No chatty sentences in controls.** Labels are short noun phrases or commands. Explanations go in one muted hint line, only when it changes a decision.
- **Title Case** for English command names, window titles and headings; sentence case for check boxes, options and hints.
- **No sentence built from pieces.** Every message is one string with numbered placeholders (`%1`), translated whole.
- **Same term, same thing.** A bookmark is never also a "mark"; Preferences is never also "Settings".
- **Numbers** follow the interface language; page numbers in a document keep the document's own labels.

## Approved terms

| Concept | English | العربية | اردو |
|---|---|---|---|
| Application name | Atlas Reader | أطلس ريدر | اٹلس ریڈر |
| Settings window | Preferences | التفضيلات | سیٹنگز |
| Settings category | category | فئة | زمرہ |
| Confirm / cancel / apply | OK · Cancel · Apply | موافق · إلغاء · تطبيق | ٹھیک ہے · منسوخ کریں · لاگو کریں |
| Session restore | Restore last session when Atlas starts | استعادة الجلسة الأخيرة عند بدء تشغيل أطلس | اٹلس شروع ہونے پر پچھلا سیشن بحال کریں |
| Reading position | Restore last view settings when reopening | استعادة إعدادات العرض الأخيرة عند إعادة الفتح | دوبارہ کھولنے پر آخری منظر کی سیٹنگز بحال کریں |
| Bookmark (one / many) | Bookmark · Bookmarks | إشارة مرجعية · الإشارات المرجعية | بُک مارک · بُک مارکس |
| Outline from the PDF | bookmarks in the PDF | الإشارات المرجعية في ملف PDF | پی ڈی ایف کے بُک مارکس |
| Side panel | panel | لوحة | پینل |
| Pages from right to left | Reverse View | العرض من اليمين إلى اليسار | دائیں سے بائیں |
| Page thumbnails panel | Pages | الصفحات | صفحات |
| Find in this document (Ctrl+F) | Find | بحث | تلاش |
| Search across documents | Search (opens Advanced Search) | البحث المتقدم | اعلیٰ تلاش |
| Library | Library | المكتبة | لائبریری |
| Screen capture tool | Snapshot | لقطة | اسنیپ شاٹ |
| Document tab | tab | علامة تبويب | ٹیب |
| Zoom choices | Fit Width · Fit Page · Actual Size | ملاءمة مع العرض · ملاءمة مع الصفحة · الحجم الفعلي | چوڑائی کے مطابق · پورا صفحہ · اصل سائز |
| Page layouts | Single Page · Continuous · Facing · Continuous Facing | صفحة واحدة · تمرير مستمر · صفحتان متقابلتان · صفحتان متقابلتان بتمرير مستمر | ایک صفحہ · مسلسل · آمنے سامنے · مسلسل آمنے سامنے |
| Annotation (N6) | Comment | تعليق | تبصرہ |
| Highlight (N6) | Highlight | تمييز | ہائی لائٹ کریں |
| Note (N6) | Note | ملاحظة | نوٹ |
| Save (Ctrl+S) | Save | حفظ | محفوظ کریں |
| Button that opens the file window | Save As… | حفظ باسم… | محفوظ کریں بطور… |
| New PDF, the open book unchanged | Save a Copy… | حفظ نسخة… | کاپی محفوظ کریں… |
| Bookmark level | Promote · Demote | رفع المستوى · خفض المستوى | درجہ بڑھائیں · درجہ گھٹائیں |
| Highlight, underline, strikeout together | Text Markup | ترميز النص | متن کا مارک اپ |
| What a PDF allows | Document Restrictions | قيود المستند | دستاویز کی پابندیاں |
| Text box with a pointer | Callout | وسيلة شرح | کال آؤٹ |
| Wavy line under words | Squiggly | تسطير متموج | لہردار انڈر لائن |
| Words struck out, with new ones in their place | Replace Text | استبدال النص | متن تبدیل کریں |
| New words between old ones | Insert Text | إدراج نص | متن داخل کریں |
| Shape with a cloudy border | Cloud | سحابة | بادل |
| What became of a comment | Set Status | تعيين الحالة | اسٹیٹس منتخب کریں |
| Looks kept for a tool | My Styles | أنماطي | میرے اسٹائلز |
| Copy with comments in the page | Flattened Copy | نسخة بتعليقات مدمجة | ضم شدہ کاپی |
| Arrow keys go through the text (F7) | Text Cursor | مؤشر النص | متن کا کرسر |
| The file format | PDF | PDF · ملف PDF | پی ڈی ایف |
| Pen settings | Pressure sensitivity · Stroke smoothing | حساسية الضغط · تنعيم خطوط القلم | دباؤ کی حساسیت · لکیروں کی ہمواری |
| A question that can be turned off | Don't show this again | عدم إظهار هذا مرة أخرى | یہ دوبارہ نہ دکھائیں |
| Updates | Check for Updates | التحقق من التحديثات | اپ ڈیٹس چیک کریں |
| Default reader | Default PDF Reader | قارئ PDF الافتراضي | ڈیفالٹ پی ڈی ایف ریڈر |
| Protection | Security | الأمان | سیکیورٹی |
| Digital signature | Digital Signatures | التوقيعات الرقمية | ڈیجیٹل دستخط |

## Departures fixed on 2026-12-10

- Urdu Preferences is سیٹنگز everywhere. It was ترجیحات until 22 December 2026, a word few readers meet in software.
- Urdu Find was ڈھونڈیں on the ribbon and تلاش elsewhere, and Search was also تلاش, so two ribbon buttons looked alike. Find is تلاش and Search is اعلیٰ تلاش, matching Arabic بحث / البحث المتقدم.
- "SnapShot" (Foxit's capital S) is "Snapshot", as Windows writes it and as Atlas's own message already did.
- The Library was "My library" on one screen and "Library" on the tab; it is "Library" (المكتبة, لائبریری) everywhere.
- Urdu uses بُک مارکس for the plural everywhere.
