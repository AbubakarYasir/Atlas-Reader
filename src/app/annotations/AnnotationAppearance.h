#pragma once

// N6.5: an annotation's look as PDF drawing commands, from the same shapes the
// screen shows (AnnotationPainter), so every reader draws it the same way.

#include "core/annotations/Annotation.h"
#include "core/annotations/PageGeometry.h"

#include <QByteArray>

namespace atlas::app {

struct AnnotationAppearance final {
    QByteArray content;          // in PDF user space; draws with the graphics state "/Look"
    annotations::PdfRect box;    // covers everything drawn: the annotation's /Rect
    double opacity{1};           // for /Look
    bool multiply{false};        // for /Look: a marker, blended with the page
};

// A reply is only listed, so it gets an empty look (`content` empty).
[[nodiscard]] AnnotationAppearance appearanceOf(const annotations::Annotation& annotation, const annotations::PageFrame& frame);

} // namespace atlas::app
