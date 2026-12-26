pragma Singleton
import QtQuick
import "i18n/Strings.js" as Strings

// Interface language (ADR-0006). English is the default; Arabic and Urdu are
// complete translations. Every binding that calls t() re-evaluates when
// `language` changes, so switching is instant.
QtObject {
    id: i18n

    property string language: "en"
    readonly property bool rtl: language === "ar" || language === "ur"
    // For dates and counts. Plain "ar" writes ١٢٣ beside the 123 of page numbers and settings.
    readonly property var locale: Qt.locale(language === "ar" ? "ar_AE" : language)
    readonly property var languages: [
        { code: "en", name: "English", english: "English" },
        { code: "ar", name: "العربية", english: "Arabic" },
        { code: "ur", name: "اردو", english: "Urdu" }
    ]

    // Arabic and Urdu use one bundled sans font (Atlas Sans Arabic) everywhere.
    readonly property string systemFamily: atlasSystemFontFamily
    readonly property string arabicFamily: atlasArabicFontFamily
    readonly property string urduFamily: atlasUrduFontFamily
    readonly property string listArabicFamily: atlasListArabicFontFamily
    readonly property string uiFamily: language === "ur" ? urduFamily : language === "ar" ? arabicFamily : systemFamily

    // Font for user content (titles, names), chosen by the text's own script so
    // Arabic and Urdu share one font, so a tree never switches fonts row by row.
    function contentFamily(text) {
        // Letters Urdu uses and Arabic does not: ٹ ڈ ڑ ں ھ ہ ے ۓ, and the Persian
        // forms Urdu writes with (ک گ ی پ چ ژ). "کربلاء کا دن" and "آخری بات" are
        // Urdu; drawing them in the Arabic font made one tree switch fonts row by row.
        if (/[\u0679\u0688\u0691\u06BA\u06BE\u06C1\u06D2\u06D3\u06A9\u06AF\u06CC\u067E\u0686\u0698]/.test(text)) return urduFamily
        if (/[\u0600-\u06FF\u0750-\u077F\u08A0-\u08FF\uFB50-\uFDFF\uFE70-\uFEFF]/.test(text)) return arabicFamily
        return systemFamily  // other scripts: the system interface font and its fallbacks
    }

    // Font for user content in compact lists and trees (bookmarks, tabs,
    // results), as Foxit draws them: one plain sans font for every script.
    // Arabic and Urdu titles use the bundled Atlas Sans Arabic (Noto Sans
    // Arabic), which shapes ہ ے ں ٹ correctly on every PC; Nastaliq needs about
    // twice the line height and stays for running text and the Urdu interface.
    function listFamily(text) {
        return /[\u0600-\u06FF\u0750-\u077F\u08A0-\u08FF\uFB50-\uFDFF\uFE70-\uFEFF]/.test(String(text))
            ? listArabicFamily : systemFamily
    }

    // User content as it can be drawn right now. For a moment after startup,
    // characters that the text's font lacks (another script, emoji) are left
    // out, because looking them up makes Qt read every installed font; they
    // appear as soon as that has been done in the background
    // (src/app/fonts/InterfaceFonts.h). Use for titles, names and paths.
    // For comparing what is typed: case and Arabic/Urdu marks do not count.
    function fold(text) {
        return String(text).toLowerCase()
            .replace(/[ً-ٰٟۖ-ۭـ‌‍]/g, "")   // harakat, tatweel, joiners
            .replace(/[آأإٱ]/g, "ا")                         // alef forms
            .replace(/[ىیي]/g, "ي")                               // yeh forms
            .replace(/ک/g, "ك").replace(/ة/g, "ه")
    }
    // What was typed as a number, in the digits of any keyboard; NaN when it is none.
    function number(text) {
        return parseFloat(text.replace(/[\u0660-\u0669]/g, d => d.charCodeAt(0) - 0x660).replace(/[\u06F0-\u06F9]/g, d => d.charCodeAt(0) - 0x6F0)
                              .replace(/[,\u066B]/, "."))
    }
    // A place found in a text (snippetMap in SearchSnippet.h) with the words found in bold, or
    // underlined where the text is bold itself, for Text.StyledText. Bold splits a word into
    // separately shaped runs; a joiner on both sides keeps Arabic and Urdu letters connected.
    function marked(found, underline) {
        const plain = (text) => String(text || "").replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
        const tag = underline ? "u" : "b"
        const before = found.joinsBefore ? "\u200D" : ""
        const after = found.joinsAfter ? "\u200D" : ""
        return plain(found.before) + before + "<" + tag + ">" + before + plain(found.match) + after + "</" + tag + ">" + after + plain(found.after)
    }
    function content(text) {
        const value = String(text)
        return atlasContentFonts.ready ? value : atlasContentFonts.shown(value, contentFamily(value))
    }

    function contentIn(text, family) {
        const value = String(text)
        return atlasContentFonts.ready ? value : atlasContentFonts.shown(value, family)
    }

    function t(key) {
        const table = Strings.tables[language] || Strings.tables.en
        let text = table[key]
        if (text === undefined || text === "") text = Strings.tables.en[key]
        if (text === undefined) {
            console.warn("I18n: missing key", key)
            return key
        }
        for (let i = 1; i < arguments.length; ++i) {
            text = text.split("%" + i).join(String(arguments[i]))
        }
        return text
    }

    // Plural-aware helper: picks key + ".one" or key + ".other".
    // The English label, for finding a command by its English name in any language.
    function english(key) { return Strings.tables.en[key] || "" }
    function n(key, count) {
        return t(count === 1 ? key + ".one" : key + ".other", count)
    }

    // Direction marks for text placed inside a sentence (file names, paths,
    // numbers), so it never reorders the words around it. Embedding marks
    // (U+202A-U+202C) are used, not the newer isolates (U+2066-U+2069): the
    // Windows interface font has no isolates, and one missing character makes
    // Qt read every installed font (see src/app/fonts/InterfaceFonts.h).

    // Left to right: paths, versions, addresses.
    function ltr(text) {
        return "\u202A" + text + "\u202C"
    }

    // A file's address as Windows writes it, and the same in the font for any script.
    function nativePath(path) { return String(path).replace(/\//g, "\\") }
    function path(path) { return ltr(contentIn(nativePath(path), systemFamily)) }

    // In the text's own direction: its first Arabic-script or Hebrew letter
    // makes it right to left; numbers and Latin text stay left to right.
    function isolate(text) {
        const value = String(text)
        const strong = /[A-Za-z\u00C0-\u024F\u0370-\u03FF\u0400-\u04FF\u0590-\u08FF\uFB1D-\uFDFF\uFE70-\uFEFC]/.exec(value)
        const rightToLeft = strong !== null && /[\u0590-\u08FF\uFB1D-\uFDFF\uFE70-\uFEFC]/.test(strong[0])
        return (rightToLeft ? "\u202B" : "\u202A") + value + "\u202C"
    }
}
