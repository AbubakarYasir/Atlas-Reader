// Interface font contracts (src/app/fonts): the bundled Arabic and Urdu fonts
// exist under their own family names in exactly the two weights the interface
// uses, and carry Latin text and direction marks themselves; user content is
// shown without the characters its font lacks until looking them up is cheap.
// Anything less makes Qt on Windows read every installed font before the
// first frame.
#include "app/fonts/InterfaceFonts.h"

#include <QElapsedTimer>
#include <QFont>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QRawFont>

#include <iostream>
#include <stdexcept>
#include <string>
#include <initializer_list>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void bundledFamiliesHaveBothWeights() {
    const QString directory = QStringLiteral(ATLAS_FONT_DIRECTORY);
    for (const char* file : {"AtlasSansArabic-Regular.ttf", "AtlasSansArabic-SemiBold.ttf"}) {
        const int id = QFontDatabase::addApplicationFont(directory + QLatin1Char('/') + QLatin1String(file));
        require(id >= 0, std::string("font not registered: ") + file);
    }
    for (const char* name : {atlas::fonts::arabicFamily, atlas::fonts::urduFamily}) {
        const QString family = QString::fromLatin1(name);
        require(QFontDatabase::hasFamily(family), std::string("family missing: ") + name);
        bool regular = false;
        bool semibold = false;
        for (const QString& style : QFontDatabase::styles(family)) {
            const int weight = QFontDatabase::weight(family, style);
            require(!QFontDatabase::italic(family, style), std::string("unexpected italic style in ") + name);
            regular = regular || weight == QFont::Normal;
            semibold = semibold || weight == QFont::DemiBold;
        }
        require(regular, std::string("no weight 400 in ") + name);
        require(semibold, std::string("no weight 600 in ") + name);
        require(atlas::fonts::attachSystemSemibold(family), std::string("weight 600 is not exact for ") + name);
    }
}

void bundledFontsCarryLatinAndDirectionMarks() {
    // Latin, punctuation, the direction marks I18n.qml inserts, Arabic beh, Urdu yeh.
    const char32_t needed[] = {0x41,   0x7A,   0x30,   0x25,   0x28,   0x2F,   0x2B,   0x2D,   0xB7,   0x2014,
                               0x2026, 0x203A, 0x2022, 0x200E, 0x200F, 0x202A, 0x202B, 0x202C, 0x0628, 0x06CC};
    for (const char* name : {atlas::fonts::arabicFamily, atlas::fonts::urduFamily}) {
        for (const int weight : {QFont::Normal, QFont::DemiBold}) {
            QFont font(QString::fromLatin1(name));
            font.setWeight(static_cast<QFont::Weight>(weight));
            font.setStyleStrategy(QFont::NoFontMerging);
            const QRawFont raw = QRawFont::fromFont(font);
            require(raw.isValid(), std::string("no raw font for ") + name);
            require(raw.familyName().startsWith(QString::fromLatin1(name)),
                    std::string("another font answered for ") + name + ": " + raw.familyName().toStdString());
            for (const char32_t character : needed) {
                require(raw.supportsCharacter(static_cast<uint>(character)),
                        std::string(name) + " lacks U+" + QString::number(static_cast<uint>(character), 16).toStdString());
            }
        }
    }
}

// The Arabic-script interface font keeps a line close to Segoe UI's: the source
// font's 2.1 em line made every Urdu row a third taller than English.
void bundledFontHasCompactLines() {
    QFont font(QString::fromLatin1(atlas::fonts::arabicFamily));
    font.setPixelSize(100);
    const QFontMetricsF metrics(font);
    require(metrics.height() <= 150.0, "Atlas Sans Arabic line is taller than 1.5 em");
    require(metrics.height() >= 140.0, "Atlas Sans Arabic line lost room for its letters");
}

// Arabic and Urdu use the Windows interface font when it is complete, as in
// Foxit; otherwise the bundled font, which must itself be complete.
void arabicScriptFamilyMatchesFoxit() {
    const QString bundled = QString::fromLatin1(atlas::fonts::arabicFamily);
    // Urdu letters, final heh and yeh barree, Urdu full stop, Arabic digits.
    const QString urdu = QString::fromUtf8("ٹڈڑںھہےۓ۔؟،٠١٢ آخری بات اللہ فہرست");
    require(atlas::fonts::familyCovers(bundled, urdu), "Atlas Sans Arabic lacks an Urdu character");
#ifdef Q_OS_WIN
    // Report, not a gate: which family Windows gets and what Segoe UI and Tahoma
    // lack, so the choice can be checked against Foxit on real PCs.
    const QString needed = atlas::fonts::arabicScriptInterfaceCharacters();
    for (const QString& family : {QStringLiteral("Segoe UI"), QStringLiteral("Tahoma")}) {
        for (const int weight : {int(QFont::Normal), int(QFont::DemiBold)}) {
            const QStringList missing = atlas::fonts::missingCharacters(family, weight, needed);
            std::cout << "ARABIC-SCRIPT " << family.toStdString() << ' ' << weight << ": "
                      << (missing.isEmpty() ? std::string("complete") : missing.join(QLatin1Char(' ')).toStdString()) << '\n';
        }
    }
    std::cout << "ARABIC-SCRIPT chosen: " << atlas::fonts::arabicScriptFamily(QStringLiteral("Segoe UI")).toStdString() << '\n';
#else
    require(atlas::fonts::arabicScriptFamily(QStringLiteral("DejaVu Sans")) == bundled,
            "off Windows the bundled font draws Arabic and Urdu");
#endif
    require(!atlas::fonts::familyCovers(QStringLiteral("No Such Family 1234"), urdu), "a missing family covers nothing");
}

QString fromCodePoints(std::initializer_list<char32_t> codePoints) {
    QString text;
    for (const char32_t codePoint : codePoints) text.append(QChar::fromUcs4(codePoint));
    return text;
}

void contentIsShownWithoutCharactersItsFontLacks() {
    using atlas::fonts::ContentFonts;
    const QString naskh = QString::fromLatin1(atlas::fonts::arabicFamily);
    // Arabic "kitab", space, CJK angle brackets around a Han character, space, "x".
    const QString arabic = fromCodePoints({0x0643, 0x062A, 0x0627, 0x0628});
    const QString mixed = arabic + fromCodePoints({0x20, 0x300A, 0x6E2C, 0x300B, 0x20, 0x78});
    const QString han = fromCodePoints({0x6E2C, 0x8A66});
    const QString isolated = fromCodePoints({0x2068}) + arabic + fromCodePoints({0x2069});
    const QString emoji = fromCodePoints({0x41, 0x1F600, 0x42});
    const QString emojiForm = fromCodePoints({0x41, 0x00A9, 0xFE0F, 0x42});

    ContentFonts held(ContentFonts::Mode::Hold);
    require(!held.ready(), "hold mode must not be ready");
    held.start(); // no effect in hold mode
    require(!held.ready(), "hold mode became ready");
    require(held.covers(QStringLiteral("Plain title 12 (v2).pdf"), naskh), "ASCII must be covered");
    require(held.covers(arabic, naskh), "Arabic must be covered by the Arabic font");
    require(held.covers(isolated, naskh), "the bundled font carries the isolate marks");
    require(!held.covers(mixed, naskh), "CJK is not in the Arabic font");
    require(!held.covers(emoji, naskh), "emoji always come from another font");
    require(!held.covers(emojiForm, naskh), "a character asked for in emoji form comes from another font");
    require(held.shown(QStringLiteral("Plain title"), naskh) == QStringLiteral("Plain title"), "ASCII changed");
    require(held.shown(arabic, naskh) == arabic, "covered Arabic changed");
    require(held.shown(mixed, naskh) == arabic + fromCodePoints({0x20, 0x20, 0x78}), "uncovered characters were not left out");
    require(held.shown(han, naskh) == QStringLiteral("..."), "a title with nothing drawable must not be empty");
    require(held.shown(emoji, naskh) == QStringLiteral("AB"), "emoji was not left out");
    require(held.shown(emojiForm, naskh) == fromCodePoints({0x41, 0xFE0F, 0x42}), "emoji-form character was not left out");

    // A text item may still be in another interface family when its text
    // changes: a character is kept only if all of them have it.
    ContentFonts strict(ContentFonts::Mode::Hold);
    strict.setInterfaceFamilies({naskh, QString::fromLatin1(atlas::fonts::urduFamily)});
    require(strict.shown(arabic, naskh) == arabic, "Arabic is in both bundled fonts and must stay");
    require(strict.shown(mixed, QString::fromLatin1(atlas::fonts::urduFamily)) == arabic + fromCodePoints({0x20, 0x20, 0x78}),
            "a character missing from one interface family was kept");

    ContentFonts off(ContentFonts::Mode::Off);
    require(off.ready(), "off mode is ready at once");
    require(off.shown(mixed, naskh) == mixed, "ready content must be shown unchanged");

    // Idle mode: ready at once where no read is needed, otherwise after the read.
    ContentFonts idle(ContentFonts::Mode::Idle);
    idle.start();
    QElapsedTimer timer;
    timer.start();
    while (!idle.ready() && timer.elapsed() < 60000) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    require(idle.ready(), "idle mode never became ready");
    require(idle.shown(mixed, naskh) == mixed, "content was not restored when ready");
}

void fallbackProbeReturnsADuration() {
    require(atlas::fonts::measureFallbackLookupMs(QString::fromLatin1(atlas::fonts::arabicFamily)) >= 0.0,
            "the fallback probe returned a negative duration");
}

} // namespace

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    try {
        bundledFamiliesHaveBothWeights();
        bundledFontHasCompactLines();
        arabicScriptFamilyMatchesFoxit();
        bundledFontsCarryLatinAndDirectionMarks();
        contentIsShownWithoutCharactersItsFontLacks();
        fallbackProbeReturnsADuration();
    } catch (const std::exception& error) {
        std::cerr << "interface_fonts_tests FAILED: " << error.what() << '\n';
        return 1;
    }
    std::cout << "interface_fonts_tests passed\n";
    return 0;
}
