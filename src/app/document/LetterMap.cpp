#include "app/document/LetterMap.h"

#include <algorithm>

namespace atlas::app::lettermap {
namespace {

bool isSpace(char c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f' || c == '\0'; }

QString lettersOf(const QByteArray& part) {
    const QByteArray digits = digitsOf(part);
    QString text;
    for (qsizetype at = 0; at + 4 <= digits.size(); at += 4) text += QChar{digits.sliced(at, 4).toUShort(nullptr, 16)};
    return text;
}

QByteArray hex(int value) { return QByteArray::number(value, 16).rightJustified(4, '0'); }

} // namespace

std::vector<QByteArray> partsOf(QByteArrayView section) {
    std::vector<QByteArray> parts;
    for (qsizetype at = 0; at < section.size(); ++at) {
        const char close = section[at] == '<' ? '>' : section[at] == '[' ? ']' : '\0';
        if (close == '\0') continue;
        const qsizetype end = section.indexOf(close, at);
        if (end < 0) break;
        parts.push_back(section.sliced(at, end + 1 - at).toByteArray());
        at = end;
    }
    return parts;
}

QByteArray digitsOf(const QByteArray& part) {
    QByteArray digits;
    for (const char c : part) if (c != '<' && c != '>' && !isSpace(c)) digits += c;
    return digits;
}

std::optional<Section> Sections::next() {
    const auto look = [this](qsizetype& at, QByteArrayView word) {
        if (at != -1 && at < done_) at = map_.indexOf(word, done_);
    };
    look(chars_, "beginbfchar");
    look(ranges_, "beginbfrange");
    if (chars_ < 0 && ranges_ < 0) return std::nullopt;
    const bool range = chars_ < 0 || (ranges_ >= 0 && ranges_ < chars_);
    const qsizetype start = range ? ranges_ : chars_;
    const qsizetype body = start + (range ? 12 : 11);
    const qsizetype end = map_.indexOf(range ? "endbfrange" : "endbfchar", body);
    if (end < 0) return std::nullopt;
    done_ = end;
    return Section{start, body, end, range};
}

QMap<int, QString> read(const QByteArray& map) {
    constexpr int mostSteps = 300'000; // a font has 65,536 signs at most
    constexpr qsizetype longest = 256; // letters of one sign, as the format asks
    QMap<int, QString> entries;
    int steps = 0;
    Sections sections{map};
    while (const auto section = sections.next()) {
        const auto parts = partsOf(QByteArrayView{map}.sliced(section->body, section->end - section->body));
        const std::size_t step = section->range ? 3 : 2;
        for (std::size_t i = 0; i + step <= parts.size(); i += step) {
            if (++steps > mostSteps) return {};
            const int first = digitsOf(parts[i]).toInt(nullptr, 16) & 0xffff;
            const QByteArray& letters = parts[i + step - 1];
            const int last = section->range ? std::min(digitsOf(parts[i + 1]).toInt(nullptr, 16), 0xffff) : first;
            if (section->range && letters.startsWith('[')) {
                const auto each = partsOf(QByteArrayView{letters}.sliced(1));
                for (int code = first; code <= last && static_cast<std::size_t>(code - first) < each.size(); ++code) {
                    const QString text = lettersOf(each[static_cast<std::size_t>(code - first)]);
                    if (++steps > mostSteps || text.size() > longest) return {};
                    entries.insert(code, text);
                }
                continue;
            }
            QString text = lettersOf(letters);
            if (text.size() > longest) return {};
            for (int code = first; code <= last && (!section->range || !text.isEmpty()); ++code) {
                if (++steps > mostSteps) return {};
                entries.insert(code, text);
                if (section->range) text.back() = QChar{static_cast<char16_t>(text.back().unicode() + 1)};
            }
        }
    }
    return entries;
}

QByteArray write(const QMap<int, QString>& entries) {
    constexpr qsizetype mostInSection = 100; // as the format asks
    QByteArrayList rows;
    for (auto it = entries.begin(); it != entries.end(); ++it) {
        QByteArray letters;
        for (const QChar c : it.value()) letters += hex(c.unicode());
        rows << '<' + hex(it.key()) + "><" + letters + '>';
    }
    QByteArray out{"/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n/CMapName /Atlas def\n/CMapType 2 def\n"
                   "1 begincodespacerange\n<0000><FFFF>\nendcodespacerange\n"};
    for (qsizetype i = 0; i < rows.size(); i += mostInSection) {
        const auto some = rows.mid(i, mostInSection);
        out += QByteArray::number(some.size()) + " beginbfchar\n" + some.join('\n') + "\nendbfchar\n";
    }
    return out + "endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n";
}

} // namespace atlas::app::lettermap
