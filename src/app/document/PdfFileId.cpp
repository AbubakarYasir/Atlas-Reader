#include "app/document/PdfFileId.h"

#include <QByteArray>
#include <QFile>

#include <algorithm>

namespace atlas::app {
namespace {

bool isSpace(char c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f' || c == '\0'; }

// The bytes of the string that starts at `at`: <hex> or (literal).
QByteArray stringAt(const QByteArray& bytes, qsizetype at) {
    if (at >= bytes.size()) return {};
    if (bytes[at] == '<') {
        const qsizetype end = bytes.indexOf('>', at);
        return end < 0 ? QByteArray{} : QByteArray::fromHex(bytes.sliced(at + 1, end - at - 1));
    }
    if (bytes[at] != '(') return {};
    QByteArray out;
    int depth = 1;
    for (qsizetype i = at + 1; i < bytes.size(); ++i) {
        char c = bytes[i];
        if (c == '\\' && i + 1 < bytes.size()) {
            c = bytes[++i];
            if (c >= '0' && c <= '7') {
                int value = 0;
                for (int digits = 0; digits < 3 && i < bytes.size() && bytes[i] >= '0' && bytes[i] <= '7'; ++digits, ++i)
                    value = value * 8 + (bytes[i] - '0');
                --i;
                out += static_cast<char>(value);
                continue;
            }
            switch (c) {
            case 'n': out += '\n'; continue;
            case 'r': out += '\r'; continue;
            case 't': out += '\t'; continue;
            case 'b': out += '\b'; continue;
            case 'f': out += '\f'; continue;
            case '\n': continue;
            default: out += c; continue;
            }
        }
        if (c == '(') ++depth;
        if (c == ')' && --depth == 0) return out;
        out += c;
    }
    return {};
}

QByteArray idIn(const QByteArray& bytes) {
    for (qsizetype at = bytes.indexOf("/ID"); at >= 0; at = bytes.indexOf("/ID", at + 3)) {
        qsizetype next = at + 3;
        while (next < bytes.size() && isSpace(bytes[next])) ++next;
        if (next >= bytes.size() || bytes[next] != '[') continue;
        ++next;
        while (next < bytes.size() && isSpace(bytes[next])) ++next;
        if (const QByteArray id = stringAt(bytes, next); !id.isEmpty()) return id;
    }
    return {};
}

} // namespace

std::string pdfFileId(const QString& path) {
    QFile file{path};
    if (!file.open(QIODevice::ReadOnly)) return {};
    // The newest cross-reference section is where startxref points: a table followed by
    // the trailer, or a stream whose dictionary is the trailer. Neither is compressed.
    constexpr qint64 tailBytes = 2048;
    constexpr qint64 sectionBytes = 8 << 20;
    file.seek(std::max<qint64>(0, file.size() - tailBytes));
    const QByteArray tail = file.read(tailBytes);
    const qsizetype mark = tail.lastIndexOf("startxref");
    if (mark < 0) return {};
    qsizetype digit = mark + 9;
    while (digit < tail.size() && isSpace(tail[digit])) ++digit;
    qsizetype end = digit;
    while (end < tail.size() && tail[end] >= '0' && tail[end] <= '9') ++end;
    bool ok = false;
    const qint64 offset = tail.sliced(digit, end - digit).toLongLong(&ok);
    if (!ok || offset < 0 || offset >= file.size() || !file.seek(offset)) return {};
    const bool table = file.peek(4) == "xref";
    QByteArray section = file.read(table ? sectionBytes : 4096);
    if (table) {
        const qsizetype trailer = section.indexOf("trailer");
        if (trailer < 0) return {};
        section = section.sliced(trailer, std::min<qsizetype>(section.size() - trailer, 8192));
    }
    return idIn(section).toHex().toStdString();
}

} // namespace atlas::app
