#pragma once

// The links of a PDF and what its links and bookmarks do, read from the objects
// themselves. Qt's own list leaves out targets that give only a height, the asked
// zoom, commands such as Next Page, other PDFs, and all but the first line of a
// link that runs over several.

#include "app/document/QpdfJson.h"
#include "core/annotations/PageGeometry.h"

#include <QHash>
#include <QJsonArray>
#include <QList>
#include <QRectF>
#include <QSet>
#include <QString>
#include <QVariantMap>

#include <vector>

namespace atlas::app {

struct PdfLink final {
    QList<QRectF> pieces; // points from the top left of the page as shown; one for each line
    // {page, fx, fy, fit, zoom} for a place in the book (see PdfPlaces::place), or
    // {kind: "uri" | "named" | "file" | "other", target, page}.
    QVariantMap action;
};

// What stands in a PDF for places: its pages and its names.
class PdfPlaces final {
public:
    PdfPlaces(qpdfjson::Objects objects, const QJsonObject& catalog, const QJsonArray& pages);

    // A destination, written out or by name: {page, fx, fy, hasTop, fit, zoom, box}. fx and fy
    // are fractions of the page as shown; `fit` is "", "page", "width", "height" or "box"; `zoom`
    // 0 keeps the present one. Empty when it leads nowhere.
    [[nodiscard]] QVariantMap place(const QJsonValue& destination) const;
    // What an entry with /Dest or /A does; empty when it does nothing.
    [[nodiscard]] QVariantMap actionOf(const QJsonObject& entry) const;
    [[nodiscard]] QList<PdfLink> linksOn(int page) const;
    // Where the book asks to be opened, as place(); empty when it does not say.
    [[nodiscard]] const QVariantMap& openingPlace() const { return opening_; }
    [[nodiscard]] int pageCount() const { return static_cast<int>(frames_.size()); }

private:
    void readNames(const QJsonValue& node, QSet<QString>& seen, int depth);
    [[nodiscard]] QJsonValue value(const QJsonObject& dict, const char* key) const { return objects_.resolve(dict.value(QLatin1String(key))); }

    qpdfjson::Objects objects_;
    std::vector<annotations::PageFrame> frames_;
    QList<QJsonObject> pages_;
    QHash<QString, int> pageOf_;          // by reference
    QHash<QString, QJsonValue> names_;
    QVariantMap opening_;
};

// What following it needs: {kind: "place", ...} as above, {kind: "uri", target}, {kind: "named", target},
// {kind: "pdf", target, page} or {kind: "blocked", target}. Whether the file is there is not looked at: its place may be slow.
[[nodiscard]] QVariantMap checkedAction(const QVariantMap& action, const QString& bookPath);

} // namespace atlas::app
