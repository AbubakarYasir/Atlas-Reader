#pragma once

// N6.4: comments as FDF and XFDF, the two files other PDF programs import
// (ISO 32000-1 §12.7.8 and ISO 19444-1). Both are made from the same objects a
// save writes into the PDF, so a comment looks the same whichever way it travels.

#include "app/document/QpdfAnnotationReader.h"
#include "core/annotations/Annotation.h"

#include <QByteArray>
#include <QString>

#include <vector>

namespace atlas::app {

// `pdf`: the book as it is on disk, for its page sizes and the looks only it describes. `other` kinds are left out.
[[nodiscard]] QByteArray commentsToFdf(const std::vector<annotations::Annotation>& comments,
                                       const PdfAnnotations& pdf, const QString& fileName);
[[nodiscard]] QByteArray commentsToXfdf(const std::vector<annotations::Annotation>& comments,
                                        const PdfAnnotations& pdf, const QString& fileName);

} // namespace atlas::app
