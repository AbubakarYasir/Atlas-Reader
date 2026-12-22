#pragma once

#include "core/annotations/AnnotationEditor.h"

#include <QColor>
#include <QString>
#include <QVariantMap>

#include <optional>

namespace atlas::app {

// How a comment looks, as the screens and the settings hold it. Every key is
// there only when it means something for that kind of comment:
//   color, opacity, width, fontSize
//   fill      a colour, transparent for none
//   dash      "4 4", "" for an unbroken line
//   cloud     0, 1 or 2
//   fromEnd, toEnd    names of line ends ("none", "openArrow", …)
//   frame     the colour of a text box's line, transparent for the colour of its words
//   family ("" for Atlas's choice), bold, italic, underline, strikeout,
//   align ("" where the script begins, "left", "center", "right")
[[nodiscard]] QVariantMap styleOf(const annotations::Annotation& annotation);
// Puts the known keys of `style` into a new comment.
void applyStyle(annotations::Annotation& annotation, const QVariantMap& style);
// The keys of `changes` for AnnotationEditor::setStyle.
[[nodiscard]] annotations::Style styleFrom(const QVariantMap& changes);
// `look` with what `changes` says about it.
[[nodiscard]] annotations::TextLook textLookFrom(annotations::TextLook look, const QVariantMap& changes);

// A comment as the tool of that name ("pencil", "cloud", "callout", …) first makes it, with
// no place yet. Nothing for a name no tool has.
[[nodiscard]] std::optional<annotations::Annotation> firstLookOf(const QString& tool);

[[nodiscard]] QColor colorFromRgba(std::uint32_t rgba); // transparent for 0
[[nodiscard]] std::uint32_t rgbaFromColor(const QColor& color); // 0 for a see-through one

} // namespace atlas::app
