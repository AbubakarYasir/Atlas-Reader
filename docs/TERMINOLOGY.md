# Atlas Reader terminology (English · العربية · اردو)

<!-- atlas-status: N6|in-progress -->

One word per concept, in every screen, tooltip, menu and message. English follows Foxit PDF Reader and Windows wording; Arabic is clear modern professional Arabic; Urdu is everyday software Urdu with the loanwords people already use (فائل, ٹیب, زوم). A new string uses the term below or adds it here first. Owner directive, 2026-12-10 ([PLAN.md decision log](../PLAN.md#9-decision-log)).

## Rules

- **Follow Foxit's English** for its commands and settings ("Restore last session when application starts", "Restore last view settings when reopening", "Page Display", "Identity"). Where Foxit's own label is unclear out of context, use the plain Windows word and note it here.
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
| Settings window | Preferences | التفضيلات | ترجیحات |
| Settings category | category | فئة | زمرہ |
| Confirm / cancel / apply | OK · Cancel · Apply | موافق · إلغاء · تطبيق | ٹھیک ہے · منسوخ کریں · لاگو کریں |
| Session restore | Restore last session when Atlas starts | استعادة الجلسة الأخيرة عند بدء تشغيل أطلس | اٹلس شروع ہونے پر پچھلا سیشن بحال کریں |
| Reading position | Restore last view settings when reopening | استعادة إعدادات العرض الأخيرة عند إعادة الفتح | دوبارہ کھولنے پر آخری منظر کی ترتیبات بحال کریں |
| Bookmark (one / many) | Bookmark · Bookmarks | إشارة مرجعية · الإشارات المرجعية | بُک مارک · بُک مارکس |
| Outline from the PDF | bookmarks in the PDF | الإشارات المرجعية في ملف PDF | پی ڈی ایف کے بُک مارکس |
| Page thumbnails panel | Pages | الصفحات | صفحات |
| Find in this document (Ctrl+F) | Find | بحث | تلاش |
| Search across documents | Search | البحث المتقدم | تلاش |
| Library | Library | المكتبة | لائبریری |
| Document tab | tab | تبويب | ٹیب |
| Zoom choices | Fit Width · Fit Page · Actual Size | ملاءمة العرض · ملاءمة الصفحة · الحجم الفعلي | چوڑائی کے مطابق · پورا صفحہ · اصل سائز |
| Page layouts | Single Page · Continuous · Facing · Continuous Facing | صفحة واحدة · مستمر · متقابلة · متقابلة مستمرة | ایک صفحہ · مسلسل · آمنے سامنے · مسلسل آمنے سامنے |
| Annotation (N6) | Comment | تعليق | تبصرہ |
| Highlight (N6) | Highlight | تمييز | نمایاں کریں |
| Note (N6) | Note | ملاحظة | نوٹ |
| Updates | Check for Updates | التحقق من التحديثات | اپ ڈیٹس چیک کریں |
| Default reader | Default PDF Reader | قارئ PDF الافتراضي | ڈیفالٹ پی ڈی ایف ریڈر |
| Protection | Security | الأمان | سیکیورٹی |
| Digital signature | Digital Signatures | التوقيعات الرقمية | ڈیجیٹل دستخط |

## Known departures still to fix

Found while writing this list; each is fixed in the product-wide pass ([design audit](baselines/DESIGN_AUDIT.md)).

- Urdu uses both سیٹنگز and ترتیبات for Preferences; the approved word is ترجیحات (window title) and ترتیب (one setting).
- Urdu uses both بُک مارک and بُک مارکس in running text for the plural.
- Urdu "Find" is ڈھونڈیں in the Find bar and تلاش elsewhere.
- "SnapShot" keeps Foxit's capital S; Windows writes "Snapshot".
- Library tab: "My library" on one screen, "Library" on the tab.
