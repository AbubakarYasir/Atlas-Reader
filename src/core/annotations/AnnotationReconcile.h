#pragma once

// N6.2: the PDF was read, for the first time or again after something changed it
// (pure C++). Atlas follows the PDF where the reader did nothing, keeps every
// piece of the reader's own work, and marks a conflict where both changed the
// same annotation (docs/DATA_AND_SAFETY.md).

#include "core/annotations/AnnotationEditor.h"

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace atlas::annotations {

struct ReconcileResult final {
    std::vector<Annotation> annotations; // everything the document has now
    std::vector<Annotation> pdfVersions; // of changed, deleted and conflicting ones
    std::size_t added{};     // new in the PDF
    std::size_t updated{};   // changed in the PDF, followed
    std::size_t removed{};   // gone from the PDF, nothing local lost
    std::size_t returned{};  // deleted in Atlas but changed in the PDF since: shown again
    std::size_t conflicts{}; // both changed: the reader decides
    std::size_t matched{};   // of the PDF's earlier annotations, still there
};

// The same annotation to the eye: programs round coordinates and colours when
// they save, so those are compared with a small tolerance.
[[nodiscard]] bool sameLook(const Annotation& a, const Annotation& b);

// `reading` is what the PDF has now, in page and drawing order, without IDs.
[[nodiscard]] ReconcileResult reconcile(const StoredAnnotations& stored, const std::vector<Annotation>& reading,
                                        const std::function<std::string()>& newId);

} // namespace atlas::annotations
