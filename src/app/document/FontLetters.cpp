#include "app/document/FontLetters.h"

#include "app/document/LetterMap.h"

#include <QSet>
#include <QtEndian>

#include <algorithm>
#include <vector>

namespace atlas::app {
namespace {

constexpr char16_t kStroke = 0x0640; // stretches a word
// More than any real font has. A file can be made to keep a reader busy.
constexpr int kMostLetters = 300'000;
constexpr int kMostSteps = 4'000'000;
constexpr qsizetype kMostOfSign = 8;     // letters that share one drawing
constexpr qsizetype kLongestSign = 32;   // letters drawn as one; the longest known has 18

// Numbers of a font file; beyond its end there are only zeros.
int number(QByteArrayView data, qsizetype at) {
    return at >= 0 && at + 2 <= data.size() ? qFromBigEndian<quint16>(data.data() + at) : 0;
}

quint32 longNumber(QByteArrayView data, qsizetype at) {
    return at >= 0 && at + 4 <= data.size() ? qFromBigEndian<quint32>(data.data() + at) : 0;
}

QByteArrayView from(QByteArrayView data, qsizetype at) { return at > 0 && at < data.size() ? data.sliced(at) : QByteArrayView{}; }

QByteArrayView tableOf(QByteArrayView file, QByteArrayView name) {
    const int tables = number(file, 4);
    for (int i = 0; i < tables; ++i) {
        const qsizetype row = 12 + 16 * i;
        if (row + 16 > file.size()) break;
        if (file.sliced(row, 4) != name) continue;
        const qsizetype at = longNumber(file, row + 8);
        const qsizetype size = longNumber(file, row + 12);
        return at < file.size() ? file.sliced(at, std::min(size, file.size() - at)) : QByteArrayView{};
    }
    return {};
}

// The signs a rule begins with, in the order of its other lists.
std::vector<int> covered(QByteArrayView list, int& steps) {
    std::vector<int> signs;
    const int count = number(list, 2);
    steps += count;
    if (number(list, 0) == 1) {
        for (int i = 0; i < count && 4 + 2 * i + 2 <= list.size(); ++i) signs.push_back(number(list, 4 + 2 * i));
    } else if (number(list, 0) == 2) {
        for (int i = 0; i < count && 4 + 6 * i + 6 <= list.size(); ++i)
            for (int sign = number(list, 4 + 6 * i); sign <= number(list, 6 + 6 * i) && signs.size() < 65536; ++sign) signs.push_back(sign);
    }
    return signs;
}

bool arabicLetter(char16_t c) { return (c >= 0x620 && c <= 0x64a && c != kStroke) || (c >= 0x66e && c <= 0x6d3); }

bool arabic(char16_t c) { return (c >= 0x600 && c <= 0x6ff) || c >= 0xfb50; }

bool vowelSign(char16_t c) { return (c >= 0x64b && c <= 0x652) || c == 0x670; }

bool privateUse(char32_t c) { return c >= 0xe000 && c <= 0xf8ff; }

// Plain letters without spaces, or nothing when a sign is not a letter at all.
QString plain(const QString& text) {
    QString out = text.normalized(QString::NormalizationForm_KC);
    out.removeIf([](QChar c) { return c == u' ' || c == u'\0' || c == QChar::Nbsp; });
    const bool unknown = std::ranges::any_of(out, [](QChar c) { return privateUse(c.unicode()) || c == u'\u25cc' || c == u'\ufffd'; });
    return unknown ? QString{} : out;
}

// Arabic and Urdu write some letters with codes of their own.
QString folded(QString text) {
    for (QChar& c : text) {
        switch (c.unicode()) {
        case 0x06cc: case 0x0649: case 0x06d2: c = u'\u064a'; break;
        case 0x06a9: c = u'\u0643'; break;
        case 0x06c1: case 0x06be: case 0x06d5: c = u'\u0647'; break;
        case 0x06c3: c = u'\u0629'; break;
        default: break;
        }
    }
    return text;
}

} // namespace

FontLetters::FontLetters(const QByteArray& file) {
    signs_ = number(tableOf(file, "maxp"), 4);
    longPlaces_ = number(tableOf(file, "head"), 50) != 0;
    places_ = tableOf(file, "loca").toByteArray();
    readTable(tableOf(file, "cmap"));
    if (!letters_.isEmpty()) readRules(tableOf(file, "GSUB"));
    for (auto it = letters_.begin(); it != letters_.end();) {
        QStringList own;
        for (const QString& one : std::as_const(it.value()))
            if (const QString text = plain(one); !text.isEmpty() && !own.contains(text)) own << text;
        if (own.isEmpty()) {
            it = letters_.erase(it);
        } else {
            it.value() = own;
            ++it;
        }
    }
}

bool FontLetters::drawn(int sign) const {
    if (sign < 0 || sign >= signs_) return false;
    return longPlaces_ ? longNumber(places_, 4 * (sign + 1)) > longNumber(places_, 4 * sign)
                       : number(places_, 2 * (sign + 1)) > number(places_, 2 * sign);
}

void FontLetters::readTable(QByteArrayView table) {
    QByteArrayView best;
    int rank = 0;
    for (int i = 0; i < number(table, 2) && 4 + 8 * i + 8 <= table.size(); ++i) {
        const int system = number(table, 4 + 8 * i);
        const int kind = number(table, 6 + 8 * i);
        const QByteArrayView one = from(table, longNumber(table, 8 + 8 * i));
        const int format = number(one, 0);
        const int here = system == 3 && kind == 10 && format == 12 ? 4
                         : system == 0 && format == 12            ? 3
                         : system == 3 && kind == 1 && format == 4 ? 2
                         : system == 0 && format == 4              ? 1
                                                                   : 0;
        if (here > rank) {
            rank = here;
            best = one;
        }
    }
    const auto add = [this](char32_t letter, int sign) {
        if (sign <= 0 || sign >= signs_ || privateUse(letter)) return;
        if (QStringList& own = letters_[sign]; own.size() < kMostOfSign) own << QString::fromUcs4(&letter, 1);
    };
    int steps = 0;
    if (number(best, 0) == 4) {
        const int half = number(best, 6); // twice the number of rows
        for (int at = 0; at < half; at += 2) {
            const int last = number(best, 14 + at);
            const int first = number(best, 16 + half + at);
            const int step = number(best, 16 + 2 * half + at);
            const int list = number(best, 16 + 3 * half + at);
            for (int letter = first; letter <= last && letter < 0xffff && ++steps < kMostLetters; ++letter) {
                int sign = letter;
                if (list != 0) sign = number(best, 16 + 3 * half + at + list + 2 * (letter - first));
                if (list == 0 || sign != 0) sign = (sign + step) & 0xffff;
                add(static_cast<char32_t>(letter), sign);
            }
        }
    } else if (number(best, 0) == 12) {
        const quint32 rows = longNumber(best, 12);
        for (quint32 i = 0; i < rows && 16 + 12 * (static_cast<qsizetype>(i) + 1) <= best.size(); ++i) {
            const quint32 first = longNumber(best, 16 + 12 * static_cast<qsizetype>(i));
            const quint32 last = longNumber(best, 20 + 12 * static_cast<qsizetype>(i));
            const quint32 sign = longNumber(best, 24 + 12 * static_cast<qsizetype>(i));
            for (quint32 k = 0; last >= first && last <= 0x10ffff && k <= last - first && sign + k < 65536 && ++steps < kMostLetters; ++k)
                add(first + k, static_cast<int>(sign + k));
        }
    }
}

// The shapes of a letter inside a word, and several letters drawn as one.
void FontLetters::readRules(QByteArrayView table) {
    const QByteArrayView list = from(table, number(table, 8));
    QSet<int> learnt;
    const auto learn = [&](int sign, const QString& text) {
        if (text.isEmpty() || text.size() > kLongestSign || sign <= 0 || sign >= signs_) return false;
        const bool first = !letters_.contains(sign);
        if (first) learnt.insert(sign);
        else if (!learnt.contains(sign)) return false;
        // Letters without their dots share a drawing.
        if (QStringList& own = letters_[sign]; own.size() < kMostOfSign && !own.contains(text)) own << text;
        return first;
    };
    int steps = 0;
    const auto known = [this](int sign) { return letters_.value(sign).value(0); };
    const auto rule = [&](int kind, QByteArrayView part) {
        bool more = false;
        const std::vector<int> begin = covered(from(part, number(part, 2)), steps);
        steps += static_cast<int>(begin.size());
        if (kind == 1) {
            for (std::size_t i = 0; i < begin.size(); ++i) {
                const int place = 6 + 2 * static_cast<int>(i);
                const int sign = number(part, 0) == 1 ? (begin[i] + number(part, 4)) & 0xffff : number(part, place);
                more = learn(sign, known(begin[i])) || more;
            }
        } else if (kind == 4) {
            for (std::size_t i = 0; i < begin.size(); ++i) {
                const QByteArrayView set = from(part, number(part, 6 + 2 * static_cast<int>(i)));
                for (int k = 0; k < number(set, 0) && 4 + 2 * k <= set.size() && ++steps < kMostSteps; ++k) {
                    const QByteArrayView one = from(set, number(set, 2 + 2 * k));
                    QString text = known(begin[i]);
                    for (int next = 1; next < number(one, 2) && !text.isEmpty() && text.size() <= kLongestSign && ++steps < kMostSteps; ++next) {
                        const QString letter = known(number(one, 2 + 2 * next));
                        text = letter.isEmpty() ? QString{} : text + letter;
                    }
                    more = learn(number(one, 0), text) || more;
                }
            }
        }
        return more;
    };
    // A shape can be made from another shape by a later rule.
    for (bool more = true; more;) {
        more = false;
        for (int i = 0; i < number(list, 0) && 4 + 2 * i <= list.size() && ++steps < kMostSteps; ++i) {
            const QByteArrayView lookup = from(list, number(list, 2 + 2 * i));
            for (int k = 0; k < number(lookup, 4) && 8 + 2 * k <= lookup.size() && (steps += 100) < kMostSteps; ++k) {
                const QByteArrayView part = from(lookup, number(lookup, 6 + 2 * k));
                const int kind = number(lookup, 0);
                more = (kind == 7 ? rule(number(part, 2), from(part, longNumber(part, 4))) : rule(kind, part)) || more;
            }
        }
    }
}

QByteArray mendedMap(const QByteArray& map, const FontLetters& font, Mend how) {
    auto entries = lettermap::read(map);
    bool changed = false;
    for (auto it = entries.begin(); it != entries.end(); ++it) {
        if (!font.drawn(it.key())) continue;
        const QStringList own = font.letters(it.key());
        if (own.isEmpty()) continue;
        const QString now = plain(it.value());
        const bool stroke = own.contains(QString{QChar{kStroke}});
        bool wrong = now.isEmpty() || (stroke && now != QString{QChar{kStroke}});
        if (!wrong && !stroke && how == Mend::all && (arabicLetter(own.first().front().unicode()) || vowelSign(own.first().front().unicode())) &&
            std::ranges::any_of(now, [](QChar c) { return arabic(c.unicode()); }))
            wrong = std::ranges::none_of(own, [&](const QString& one) { return folded(one) == folded(now); });
        if (!wrong) continue;
        it.value() = stroke ? QString{QChar{kStroke}} : own.first();
        changed = true;
    }
    return changed ? lettermap::write(entries) : map;
}

} // namespace atlas::app
