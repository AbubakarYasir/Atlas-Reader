#pragma once

// qpdf's list of a book's objects can be many times the size of the PDF (157 MB
// for a tagged book of 6 MB). This keeps only the objects that pages, bookmarks, links
// and named places are made of, as the text arrives. qpdf writes each object from a
// line of its own.

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QStringList>

#include <utility>

namespace atlas::app {

class OutlineObjects final {
public:
    void add(const QByteArray& piece);
    [[nodiscard]] qsizetype size() const { return rest_.size() + kept_.size() + entry_.size() + pending_.size() + longSize_; }
    // The document without its objects, and the objects kept.
    [[nodiscard]] QJsonObject rest() const;
    [[nodiscard]] QJsonObject objects() const;
    // The maps of the fonts, see ReadingCopy.h.
    [[nodiscard]] QStringList letterMaps() const { return QStringList{maps_.begin(), maps_.end()}; }

private:
    void line(QByteArrayView text);

    QByteArray pending_, entry_, rest_, kept_;
    // Long lists wait until it is known whether a page or a tree names them: a tagged book
    // has one for every page that only its structure needs.
    QList<std::pair<QByteArray, QByteArray>> long_; // reference and object
    qsizetype longSize_{};
    QSet<QString> maps_;
};

} // namespace atlas::app
