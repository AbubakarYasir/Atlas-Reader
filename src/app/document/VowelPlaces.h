#pragma once

// Word draws a vowel sign by itself, a little above or below the line. The page engine
// takes the step for the end of the text, and the sign and the letter beside it land
// elsewhere: بعرفاتٍ was read as بعرفا, with the rest on another line. For the reading copy
// such a sign is put on the line right beside its letter, and drawn small.

#include <QByteArray>
#include <QByteArrayList>
#include <QHash>
#include <QString>

#include <memory>

namespace atlas::app {

enum class SignKind : unsigned char { letter, vowel, point, space };
[[nodiscard]] SignKind kindOf(const QString& letters);

struct PageFont final {
    QHash<int, SignKind> kinds; // by code; letters may be left out
    bool twoBytes{};
};
using PageFonts = QHash<QByteArray, std::shared_ptr<const PageFont>>; // by plainName("/F1")

// Any sign of a name can also be written as its number: /F1 is /#461.
[[nodiscard]] QByteArray plainName(QByteArrayView name);

inline constexpr qsizetype kLongestPage = 32 * 1024 * 1024; // all its streams together
// The streams a page is drawn with, one after the other. Empty when there is nothing to move.
[[nodiscard]] QByteArrayList withPlacedVowels(const QByteArrayList& streams, const PageFonts& fonts);

} // namespace atlas::app
