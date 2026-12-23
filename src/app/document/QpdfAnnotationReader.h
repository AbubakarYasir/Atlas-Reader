#pragma once

// N6.2: reads a PDF's annotations with `qpdf --json=2` (ADR-0012). Everything a
// reader would call a comment is returned; links, form fields and pop-up windows
// belong to the document itself and are left out.
//
// Atlas edits an annotation only when it can write back everything that shows on
// the page. One that uses something Atlas does not model (a dashed or cloudy
// border, a fill, mixed text formatting, ...) is returned read-only, with
// `editable` false, so opening it in Atlas can never flatten its look.

#include "core/annotations/Annotation.h"
#include "core/annotations/PageGeometry.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>

#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace atlas::app {

// The keys that make a border, fill, callout or mixed text (see PdfAnnotations::unknownLooks).
inline constexpr const char* unknownLookKeys[]{"/BS", "/Border", "/BE", "/IC", "/C", "/CL", "/LE", "/IT", "/RC", "/DS", "/DA", "/RD", "/LL", "/LLE", "/LLO", "/Cap", "/CP", "/CO", "/Measure", "/Path"};

// One thing a reviewer said of a comment: a hidden note that answers it, or the last such note.
struct PdfReviewMark final {
    std::string ref;      // of the hidden note, or empty
    std::string comment;  // the annotation it is about
    bool tick{false};     // a checkmark, not a status
    std::string state;    // "accepted", "marked" … in small letters
    std::string by;
    std::string date;     // ISO 8601 UTC, or empty
};

struct PdfAnnotations final {
    bool ok{false};
    QString error;       // stable reason when !ok: "qpdfUnavailable", "unreadable"
    std::string fileId;  // the permanent half of the trailer's /ID in hex, or empty
    std::uint32_t pageCount{};
    std::vector<annotations::PageFrame> frames; // one for each page
    // Embedded, in page then drawing order; `id` is empty until Atlas knows them.
    std::vector<annotations::Annotation> annotations;
    // The PDF's own keys for a border, fill or callout Atlas does not draw, by pdfRef.
    std::unordered_map<std::string, QJsonObject> unknownLooks;
    // Words struck out to be replaced are one comment with the mark for the new ones, and not listed:
    // page and place of the mark, and the strikeout.
    struct Struck final { std::uint32_t place{}; std::uint32_t color{}; float opacity{1.0f}; };
    std::map<std::pair<std::uint32_t, std::uint32_t>, Struck> struck;
    std::vector<PdfReviewMark> reviewMarks; // the later one counts; Annotation::review has the outcome
};

class QpdfAnnotationReader final {
public:
    // Raised when the reader learns to read more, so books read before are read again.
    static constexpr std::uint32_t version = 2;
    [[nodiscard]] static PdfAnnotations read(const QString& qpdf, const QString& path, const QString& password);
    // Pure: parses qpdf's output. Tested without qpdf.
    [[nodiscard]] static PdfAnnotations parse(const QByteArray& json);
    [[nodiscard]] static PdfAnnotations parse(const QJsonObject& root); // qpdf's output, read once for several uses
    // "D:20261222093000+05'00'" as "2026-12-22T04:30:00Z"; empty when it is not a date.
    [[nodiscard]] static std::string isoDate(const QString& pdfDate);
};

} // namespace atlas::app
