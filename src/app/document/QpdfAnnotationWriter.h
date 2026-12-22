#pragma once

// N6.5: annotations into a PDF, as qpdf objects for `--update-from-json`
// (ADR-0012 §6). A new annotation becomes a new object, a changed one keeps every
// key Atlas does not set, a deleted one leaves the page's /Annots with its pop-up.
// Each one drawn by Atlas gets an appearance stream.
//
// Nothing here writes a file: OutlineSafeSave does, together with the bookmarks,
// and proves the result with annotationsDiffer() before it replaces anything.

#include "app/document/QpdfAnnotationReader.h"
#include "app/document/QpdfOutlineWriter.h"
#include "core/annotations/AnnotationEditor.h"
#include "core/annotations/PageGeometry.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace atlas::app {

// One entry of a page's /Annots after the save.
struct PlannedAnnotation final {
    std::optional<std::uint32_t> before;              // its place in /Annots now; empty: new
    const annotations::Annotation* atlas{nullptr};    // what to write; null: stays as it is
    const annotations::Annotation* reviewed{nullptr}; // a new hidden note with this comment's status or tick
    bool tick{false};
    const annotations::Annotation* struck{nullptr};   // the words this one replaces, an object of their own in a PDF
    [[nodiscard]] bool stays() const noexcept { return atlas == nullptr && reviewed == nullptr && struck == nullptr; }
};

struct AnnotationSavePlan final {
    QString refusal;          // "annotationMismatch": the PDF is not the one Atlas read
    int added{};
    int changed{};
    int removed{};
    std::map<std::uint32_t, std::vector<PlannedAnnotation>> pages; // only pages that change
    // Where each written annotation, and each one a new reply answers, will be.
    std::map<std::string, std::pair<std::uint32_t, std::size_t>> places; // ID -> page, place
    [[nodiscard]] bool hasChanges() const noexcept { return added + changed + removed > 0; }
};

// Annotations by themselves, without their PDF.
struct StandaloneAnnotations final {
    QJsonObject objects;
    std::vector<std::pair<QString, const annotations::Annotation*>> list; // reference, and what it was made from
    std::deque<annotations::Annotation> struck; // words that are replaced, as strikeouts; `list` points here too
    QStringList reviews; // references of the hidden notes with a status or a tick
};

class QpdfAnnotationWriter final {
public:
    // For a file of comments (FDF): each has its page number in /Page, and a reply
    // names the one it answers. Kind `other` is left out. The result points into `list`.
    // `pdf` gives the page sizes, and the looks only the PDF's own keys describe.
    [[nodiscard]] static StandaloneAnnotations standalone(const std::vector<annotations::Annotation>& list,
                                                          const PdfAnnotations& pdf, int& next);
    // The plan points into `work`, which must outlive it.
    [[nodiscard]] static AnnotationSavePlan plan(const PdfSourceOutline& source, const PdfAnnotations& reading,
                                                 const annotations::SaveSnapshot& work);
    // The objects to write. `next` is the first free object number, and moves on.
    [[nodiscard]] static QJsonObject objects(const PdfSourceOutline& source, const PdfAnnotations& reading,
                                             const AnnotationSavePlan& plan, int& next);

    // The parts of /Annots a save may change, for QpdfOutlineWriter::preservationOf.
    [[nodiscard]] static AnnotsMask maskBefore(const AnnotationSavePlan& plan);
    [[nodiscard]] static AnnotsMask maskAfter(const AnnotationSavePlan& plan);

    // The written file has every annotation it should, looking as it should, in its
    // place, and none that was deleted. Empty when it does, else what is wrong.
    [[nodiscard]] static QString annotationsDiffer(const AnnotationSavePlan& plan, const PdfAnnotations& before,
                                                   const PdfAnnotations& after);

    // Draws every comment that has a look into its page and takes the comments out.
    // Links, form fields, attached files and media stay.
    struct Flattened final {
        QJsonObject objects;
        AnnotsMask before;
        AnnotsMask after;
        int count{}; // comments taken out
    };
    [[nodiscard]] static Flattened flatten(const PdfSourceOutline& source, const PdfAnnotations& reading, int& next);
};

} // namespace atlas::app
