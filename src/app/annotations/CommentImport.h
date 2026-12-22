#pragma once

// Comments out of a file: FDF and XFDF as other PDF programs write them, Atlas's own
// comments file, or another copy of the PDF. FDF and XFDF are put into the form qpdf
// gives a PDF's annotations, so one reader understands all of them alike.

#include "core/annotations/Annotation.h"
#include "core/annotations/PageGeometry.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>

#include <vector>

namespace atlas::app {

struct ImportedComments final {
    QString error;  // "", "unreadable", "password", "nothing" or "pages" (none of them for a page of the book)
    std::vector<annotations::Annotation> comments; // `replyTo` is the `id` of another one in the list
    int leftOut{};    // of a kind Atlas cannot draw, hidden, damaged, or for a page the book does not have
    int offPage{};    // the last of these
    int simplified{}; // drawn by Atlas a little differently than by the program that made them
};

struct ImportedFile final {
    QString name;
    ImportedComments found;
};

// `frames`: the pages of the book the comments are for. `path` is only opened again for a PDF.
[[nodiscard]] ImportedComments readCommentFile(const QByteArray& bytes, const QString& path, const QString& password,
                                               const std::vector<annotations::PageFrame>& frames);

// What a list of comments calls the PDF it was made for, without a folder; empty when it does not say.
[[nodiscard]] QString bookOfComments(const QByteArray& bytes);

// The parts of it, tested on their own. Both give {"annots": [...], "objects": {...}, "book": name}, empty for a damaged file.
[[nodiscard]] QJsonObject fdfObjects(const QByteArray& bytes);
[[nodiscard]] QJsonObject xfdfObjects(const QByteArray& bytes);

} // namespace atlas::app
