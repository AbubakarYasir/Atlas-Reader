#pragma once

// A PDF can draw several letters as one sign, such as لا, and says in a map which
// letters it stands for. The page engine turns a line of Arabic or Urdu round letter
// by letter, and the letters of such a sign with it: لأ was read as أل, and a book in
// Nastaliq as nonsense. It also passes over a space that is drawn by itself, and the
// words of a line run into one. So the text is read from a copy, in memory, that is
// written the way the engine needs it. The book itself and its pages are not touched.

#include <QByteArray>
#include <QBuffer>
#include <QByteArrayView>
#include <QPdfDocument>
#include <QString>
#include <QStringList>

#include <memory>

namespace atlas::app {

// The map a font names on this line of qpdf's list ("12 0 R"), or empty.
[[nodiscard]] QByteArray letterMapOn(QByteArrayView line);

// All maps of a book.
[[nodiscard]] QStringList letterMaps(const QString& qpdf, const QString& path, const QString& password);

// A map with the letters of every right-to-left sign turned round; other signs stay.
[[nodiscard]] QByteArray turnedMap(const QByteArray& map);

struct LoadedPdf final {
    QBuffer bytes;
    QPdfDocument document;
};
// Null when it cannot be read.
[[nodiscard]] std::unique_ptr<LoadedPdf> loadPdf(const QByteArray& bytes, const QString& password);

// What to read the text of `book` from. Null when the book itself is as good.
[[nodiscard]] std::unique_ptr<LoadedPdf> readingCopy(QPdfDocument& book, const QString& path, const QString& password, const QStringList& maps);

} // namespace atlas::app
