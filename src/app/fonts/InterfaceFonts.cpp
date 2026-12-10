#include "app/fonts/InterfaceFonts.h"

#include <QFont>
#include <QElapsedTimer>
#include <QFontDatabase>
#include <QTextLayout>


namespace atlas::fonts {

QStringList registerBundledFonts() {
    static const char* const files[] = {"AtlasSansArabic-Regular.ttf", "AtlasSansArabic-SemiBold.ttf"};
    QStringList failed;
    for (const char* name : files) {
        const QString file = QString::fromLatin1(name);
        int id = QFontDatabase::addApplicationFont(QStringLiteral(":/qt/qml/AtlasReader/assets/fonts/") + file);
        if (id < 0) id = QFontDatabase::addApplicationFont(QStringLiteral(":/AtlasReader/assets/fonts/") + file);
        if (id < 0) failed.append(file);
    }
    return failed;
}

namespace {

// Every Arabic-script and other non-ASCII character in the Arabic and Urdu
// interface strings, plus the Arabic and Urdu letters, marks and digits a
// book title can use. Regenerate when Strings.js gains a new character.
constexpr char16_t kArabicScriptInterface[] = u"\u00ab\u00b7\u00bb\u060c\u061b\u061f\u0621\u0622\u0623\u0624\u0625\u0626\u0627\u0628\u0629\u062a\u062b\u062c\u062d\u062e\u062f\u0630\u0631\u0632\u0633\u0634\u0635\u0636\u0637\u0638\u0639\u063a\u0640\u0641\u0642\u0643\u0644\u0645\u0646\u0647\u0648\u0649\u064a\u064b\u064c\u064d\u064e\u064f\u0650\u0651\u0652\u0660\u0661\u0662\u0663\u0664\u0665\u0666\u0667\u0668\u0669\u066a\u066b\u066c\u0670\u0679\u067e\u0686\u0688\u0691\u0698\u06a9\u06af\u06ba\u06be\u06c1\u06c2\u06c3\u06cc\u06d2\u06d3\u06d4\u06f0\u06f1\u06f2\u06f3\u06f4\u06f5\u06f6\u06f7\u06f8\u06f9\u2014\u2026\u2068\u2069";

} // namespace

QStringList missingCharacters(const QString& family, int weight, const QString& text) {
    QFont font(family);
    font.setWeight(static_cast<QFont::Weight>(weight));
    font.setStyleStrategy(QFont::NoFontMerging);
    const QRawFont raw = QRawFont::fromFont(font);
    if (!raw.isValid() || !raw.familyName().startsWith(family, Qt::CaseInsensitive))
        return {QStringLiteral("family not found (got %1)").arg(raw.familyName())};
    QStringList missing;
    for (const QChar character : text) {
        if (!raw.supportsCharacter(character))
            missing.append(QStringLiteral("U+%1").arg(static_cast<uint>(character.unicode()), 4, 16, QLatin1Char('0')).toUpper());
    }
    return missing;
}

QString arabicScriptInterfaceCharacters() { return QString::fromUtf16(kArabicScriptInterface); }

bool familyCovers(const QString& family, const QString& text) {
    if (family.isEmpty()) return false;
    // Both weights the interface uses; a semibold face without Arabic would
    // send every Arabic heading to the slow lookup.
    for (const QFont::Weight weight : {QFont::Normal, QFont::DemiBold}) {
        QFont font(family);
        font.setWeight(weight);
        font.setStyleStrategy(QFont::NoFontMerging);
        const QRawFont raw = QRawFont::fromFont(font);
        if (!raw.isValid() || !raw.familyName().startsWith(family, Qt::CaseInsensitive)) return false;
        for (const QChar character : text) {
            if (!raw.supportsCharacter(character)) return false;
        }
    }
    return true;
}

QString arabicScriptFamily(const QString& systemFamily) {
#ifdef Q_OS_WIN
    // Segoe UI is the Windows interface font for Urdu (ur-PK) and what Foxit
    // shows; Tahoma has very similar Arabic-script letters.
    const QString needed = QString::fromUtf16(kArabicScriptInterface);
    if (familyCovers(systemFamily, needed)) return systemFamily;
    if (familyCovers(QStringLiteral("Tahoma"), needed)) return QStringLiteral("Tahoma");
#else
    static_cast<void>(systemFamily);
#endif
    return QString::fromLatin1(arabicFamily);
}

namespace {

bool hasExactWeight(const QString& family, int weight) {
    const QStringList styles = QFontDatabase::styles(family);
    for (const QString& style : styles) {
        if (QFontDatabase::weight(family, style) == weight && !QFontDatabase::italic(family, style)) return true;
    }
    return false;
}

} // namespace

bool attachSystemSemibold(const QString& family) {
    if (family.isEmpty()) return false;
    // Reading the family's own styles first matters: a face attached to a
    // family Qt has not read yet would mark it as read and hide its regular face.
    if (hasExactWeight(family, QFont::DemiBold)) return true;
#ifdef Q_OS_WIN
    for (const char* suffix : {" Semibold", " SemiBold", " Demibold", " DemiBold"}) {
        const QString sibling = family + QLatin1String(suffix);
        if (!QFontDatabase::hasFamily(sibling)) continue;
        static_cast<void>(QFontDatabase::styles(sibling)); // reads that one family
        if (hasExactWeight(family, QFont::DemiBold)) return true;
    }
#endif
    return false;
}

double measureFallbackLookupMs(const QString& family) {
    QFont font(family);
    font.setPixelSize(13);
    // Hangul, Devanagari and Thai: three scripts the interface fonts do not carry.
    const char16_t sample[] = {0xD55C, 0xAE00, 0x20, 0x0939, 0x093F, 0x0928, 0x20, 0x0E44, 0x0E17, 0x0E22, 0};
    QElapsedTimer timer;
    timer.start();
    QTextLayout layout(QString::fromUtf16(sample), font);
    layout.beginLayout();
    static_cast<void>(layout.createLine());
    layout.endLayout();
    return static_cast<double>(timer.nsecsElapsed()) / 1.0e6;
}

ContentFonts::ContentFonts(Mode mode, QObject* parent) : QObject(parent), mode_(mode) {
#ifndef Q_OS_WIN
    // Other platforms resolve missing characters without reading every font.
    if (mode_ == Mode::Idle) mode_ = Mode::Off;
#endif
    ready_ = mode_ == Mode::Off;
    timer_.setInterval(0);
    connect(&timer_, &QTimer::timeout, this, &ContentFonts::step);
}

void ContentFonts::start() {
    if (started_ || mode_ != Mode::Idle) return;
    started_ = true;
    families_ = QFontDatabase::families();
    timer_.start();
}

void ContentFonts::step() {
    // A few milliseconds at a time, between events, so input and animation
    // are never held up for longer than one slice.
    QElapsedTimer slice;
    slice.start();
    while (next_ < families_.size() && slice.nsecsElapsed() < 2'000'000) {
        static_cast<void>(QFontDatabase::styles(families_.at(next_))); // reads that one family
        ++next_;
        ++familiesRead_;
    }
    if (next_ < families_.size()) return;
    timer_.stop();
    families_.clear();
    ready_ = true;
    emit readyChanged();
}

bool ContentFonts::needsOtherFont(char32_t character, const QString& family) {
    // Characters Qt never looks up in another font (QFontEngine::isIgnorableChar).
    if (character == 0x2028 || character == 0x2029 || (character & 0xFFFFFFF0U) == 0xFE00
        || QChar::category(character) == QChar::Other_Control) {
        return false;
    }
    // Emoji are drawn from a colour font whatever the family has.
    if (character >= 0x1F000 || (character >= 0x2600 && character <= 0x27BF) || (character >= 0x2B00 && character <= 0x2BFF)
        || character == 0x20E3) {
        return true;
    }
    auto& known = needsOther_[family];
    if (const auto it = known.constFind(character); it != known.constEnd()) return it.value();
    auto fontIt = rawFonts_.find(family);
    if (fontIt == rawFonts_.end()) {
        QFont font(family);
        font.setPixelSize(13);
        font.setStyleStrategy(QFont::NoFontMerging); // the family's own font, nothing else
        fontIt = rawFonts_.insert(family, QRawFont::fromFont(font));
    }
    const bool needs = !fontIt->isValid() || !fontIt->supportsCharacter(static_cast<uint>(character));
    known.insert(character, needs);
    return needs;
}

bool ContentFonts::covers(const QString& text, const QString& family) {
    const QList<uint> characters = text.toUcs4();
    for (qsizetype i = 0; i < characters.size(); ++i) {
        // U+FE0F asks for the emoji form of the character before it.
        const bool emojiForm = i + 1 < characters.size() && characters.at(i + 1) == 0xFE0F;
        if (emojiForm || needsOtherFont(static_cast<char32_t>(characters.at(i)), family)) return false;
    }
    return true;
}

QString ContentFonts::shown(const QString& text, const QString& family) {
    if (ready_ || text.isEmpty() || family.isEmpty()) return text;
    bool allAscii = true;
    for (const QChar unit : text) {
        if (unit.unicode() < 0x20 || unit.unicode() > 0x7E) {
            allAscii = false;
            break;
        }
    }
    if (allAscii) return text; // every interface font has printable ASCII
    QString kept;
    kept.reserve(text.size());
    bool dropped = false;
    const QList<uint> characters = text.toUcs4();
    for (qsizetype i = 0; i < characters.size(); ++i) {
        const bool emojiForm = i + 1 < characters.size() && characters.at(i + 1) == 0xFE0F;
        bool needs = emojiForm || needsOtherFont(static_cast<char32_t>(characters.at(i)), family);
        for (qsizetype f = 0; !needs && f < interfaceFamilies_.size(); ++f) {
            needs = needsOtherFont(static_cast<char32_t>(characters.at(i)), interfaceFamilies_.at(f));
        }
        if (needs) {
            dropped = true;
        } else {
            kept.append(QChar::fromUcs4(static_cast<char32_t>(characters.at(i))));
        }
    }
    if (!dropped) return text;
    if (kept.trimmed().isEmpty()) return QStringLiteral("...");
    return kept;
}

} // namespace atlas::fonts
