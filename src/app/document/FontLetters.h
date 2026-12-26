#pragma once

// Which letters the signs of a font stand for, from the font file itself. Word leaves
// that out of many Arabic and Urdu PDFs, or names a wrong letter: a long book was full of
// spaces inside its words, and the stroke that stretches a line was read as a letter.
// The font file in the PDF often still knows: its own table of letters, and its rules
// for the shapes they take in a word.

#include <QByteArray>
#include <QByteArrayView>
#include <QHash>
#include <QString>
#include <QStringList>

namespace atlas::app {

class FontLetters final {
public:
    // A TrueType file. One that cannot be read knows nothing.
    explicit FontLetters(const QByteArray& file);

    [[nodiscard]] bool isEmpty() const { return letters_.isEmpty(); }
    // A sign with something to see.
    [[nodiscard]] bool drawn(int sign) const;
    // What the sign can stand for, in the order it is read; plain letters, never their shapes.
    [[nodiscard]] QStringList letters(int sign) const { return letters_.value(sign); }

private:
    void readTable(QByteArrayView table);
    void readRules(QByteArrayView table);

    QHash<int, QStringList> letters_;
    QByteArray places_; // where the drawing of each sign begins
    int signs_{};
    bool longPlaces_{};
};

enum class Mend : bool {
    gaps, // only signs that have no letter, and stretching strokes
    all,  // every Arabic or Urdu letter and vowel sign the font knows otherwise
};

// A map of a font ("ToUnicode") with the letters the font itself knows. The same map when
// nothing changes.
[[nodiscard]] QByteArray mendedMap(const QByteArray& map, const FontLetters& font, Mend how);

} // namespace atlas::app
