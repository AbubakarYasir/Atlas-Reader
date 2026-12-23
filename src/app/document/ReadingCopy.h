#pragma once

// A PDF can draw several letters as one sign, such as لا, and says in a map which
// letters it stands for. The page engine turns a line of Arabic or Urdu round letter
// by letter, and the letters of such a sign with it: لأ was read as أل, and a book in
// Nastaliq as nonsense. So the text is read from a copy, in memory, whose maps
// hold these letters the other way round. The book itself and its pages are not touched.

#include <QByteArray>
#include <QByteArrayView>
#include <QString>
#include <QStringList>

namespace atlas::app {

// The map a font names on this line of qpdf's list ("12 0 R"), or empty.
[[nodiscard]] QByteArray letterMapOn(QByteArrayView line);

// All maps of a book.
[[nodiscard]] QStringList letterMaps(const QString& qpdf, const QString& path, const QString& password);

// A map with the letters of every right-to-left sign turned round; other signs stay.
[[nodiscard]] QByteArray turnedMap(const QByteArray& map);

// The book to read the text from. Empty when the book itself is as good.
[[nodiscard]] QByteArray readingCopy(const QString& qpdf, const QString& path, const QString& password, const QStringList& maps);

} // namespace atlas::app
