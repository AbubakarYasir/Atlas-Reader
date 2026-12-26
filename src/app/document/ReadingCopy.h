#pragma once

// A PDF can draw several letters as one sign, such as لا, and says in a map which
// letters it stands for. The page engine turns a line of Arabic or Urdu round letter
// by letter, and the letters of such a sign with it: لأ was read as أل, and a book in
// Nastaliq as nonsense. It also passes over a space that is drawn by itself, and the
// words of a line run into one. And many books made with Word name wrong letters or none,
// see FontLetters.h. So the text is read from a copy, in memory, that is written the way
// the engine needs it. The book itself and its pages are not touched.

#include <QByteArray>
#include <QBuffer>
#include <QByteArrayView>
#include <QHash>
#include <QPdfDocument>
#include <QString>
#include <QStringList>

#include <memory>

namespace atlas::app {

// The maps of the letters that the fonts of a book name ("12 0 R"), and for a map the file
// of its font when signs and codes are the same.
struct BookFonts final {
    QStringList maps;
    QHash<QString, QString> files;
    QByteArray objects; // what the pages are drawn with, as qpdf lists it. Empty when it is too much.
};

// Finds them in qpdf's list of all objects, line by line.
class FontFinder final {
public:
    void line(QByteArrayView text);
    [[nodiscard]] BookFonts fonts() const;

private:
    struct Object final {
        QByteArrayList maps;
        int kinds{}; // fonts and whatever else is written inside the object
        int below{}, descriptor{}, file{}; // numbers of objects
        bool signsAreCodes{};
        bool ownOrder{};
        [[nodiscard]] bool isEmpty() const { return maps.isEmpty() && descriptor == 0 && file == 0; }
    };
    void finish();
    void keep(QByteArrayView line, QByteArrayView part);

    QHash<int, Object> objects_;
    QHash<int, int> lists_; // those with one object in them
    Object now_;
    int number_{};
    int listed_{};
    int only_{};
    bool list_{};
    bool below_{};

    QByteArray kept_, text_; // all objects, and the one that is read now
    bool keeps_{true}, open_{}, stream_{}, row_{}, tagged_{}, parent_{};
};

[[nodiscard]] BookFonts bookFonts(const QString& qpdf, const QString& path, const QString& password);

// A map with the letters of every right-to-left sign turned round; other signs stay.
[[nodiscard]] QByteArray turnedMap(const QByteArray& map);

struct LoadedPdf final {
    QBuffer bytes;
    QPdfDocument document;
};
// Null when it cannot be read.
[[nodiscard]] std::unique_ptr<LoadedPdf> loadPdf(const QByteArray& bytes, const QString& password);

// What to read the text of `book` from, whose file has these bytes. Null when the book itself is as good.
[[nodiscard]] std::unique_ptr<LoadedPdf> readingCopy(QPdfDocument& book, const QByteArray& bytes, const QString& path, const QString& password, const BookFonts& fonts);

} // namespace atlas::app
