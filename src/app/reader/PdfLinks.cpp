#include "app/reader/PdfLinks.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QStringList>
#include <QUrl>

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace atlas::app {
namespace {

using annotations::PageFrame;
using annotations::PdfPoint;
using annotations::PdfRect;

constexpr int maxNames = 200'000;

QString textOf(const QJsonValue& value) {
    const QString raw = value.toString();
    if (raw.startsWith(QStringLiteral("u:"))) return raw.mid(2);
    if (!raw.startsWith(QStringLiteral("b:"))) return {};
    // An address with Arabic or Urdu letters written straight into the file.
    const QByteArray bytes = QByteArray::fromHex(raw.mid(2).toLatin1());
    QStringDecoder utf8{QStringDecoder::Utf8, QStringDecoder::Flag::Stateless};
    const QString text = utf8(bytes);
    return utf8.hasError() ? QString::fromLatin1(bytes) : text;
}

std::optional<double> number(const QJsonValue& value) {
    return value.isDouble() && std::isfinite(value.toDouble()) ? std::optional{value.toDouble()} : std::nullopt;
}

QVariantMap made(const char* kind, const QString& target) {
    return {{QStringLiteral("kind"), QString::fromLatin1(kind)}, {QStringLiteral("target"), target}};
}

} // namespace

PdfPlaces::PdfPlaces(qpdfjson::Objects objects, const QJsonObject& catalog, const QJsonArray& pages) : objects_{std::move(objects)} {
    for (const auto& entry : pages) {
        const QString ref = entry.toObject().value(QStringLiteral("object")).toString();
        const QJsonObject dict = objects_.dict(ref);
        const QJsonArray box = qpdfjson::pageBox(objects_, dict);
        PageFrame frame;
        if (!box.isEmpty()) frame.box = {box.at(0).toDouble(), box.at(1).toDouble(), box.at(2).toDouble(), box.at(3).toDouble()};
        frame.rotate = annotations::normalizedRotation(qpdfjson::inherited(objects_, dict, QStringLiteral("/Rotate")).toInt(0));
        pageOf_.insert(ref, static_cast<int>(frames_.size()));
        frames_.push_back(frame);
        pages_.append(dict);
    }
    QSet<QString> seen;
    readNames(objects_.resolve(catalog.value(QStringLiteral("/Names"))).toObject().value(QStringLiteral("/Dests")), seen, 0);
    const QJsonObject old = value(catalog, "/Dests").toObject();
    for (auto name = old.begin(); name != old.end(); ++name) names_.insert(name.key(), name.value());
    // A place, or an action of which only "go to" counts: a book does nothing else by being opened.
    const QJsonValue opening = value(catalog, "/OpenAction");
    const QJsonObject action = opening.toObject();
    if (opening.isArray()) opening_ = place(opening);
    else if (value(action, "/S").toString() == QStringLiteral("/GoTo")) opening_ = place(action.value(QStringLiteral("/D")));
}

void PdfPlaces::readNames(const QJsonValue& node, QSet<QString>& seen, int depth) {
    if (node.isString()) {
        if (seen.contains(node.toString())) return;
        seen.insert(node.toString());
    }
    const QJsonObject dict = objects_.resolve(node).toObject();
    const QJsonArray pairs = value(dict, "/Names").toArray();
    for (qsizetype i = 0; i + 1 < pairs.size() && names_.size() < maxNames; i += 2) names_.insert(objects_.resolve(pairs.at(i)).toString(), pairs.at(i + 1));
    if (depth > 40) return;
    for (const auto& kid : value(dict, "/Kids").toArray()) readNames(kid, seen, depth + 1);
}

QVariantMap PdfPlaces::place(const QJsonValue& destination) const {
    QJsonValue found = objects_.resolve(destination);
    if (found.isString()) found = objects_.resolve(names_.value(found.toString()));
    if (found.isObject()) found = value(found.toObject(), "/D");
    const QJsonArray parts = found.toArray();
    const QJsonValue first = parts.at(0);
    // A page of its own book is pointed to; some programs write its number.
    const int page = first.isDouble() ? first.toInt(-1) : pageOf_.value(first.toString(), -1);
    if (page < 0 || page >= pageCount()) return {};
    const PageFrame& frame = frames_[static_cast<std::size_t>(page)];
    const auto part = [&](int i) { return number(objects_.resolve(parts.at(i))); };
    const QString type = parts.at(1).toString();
    std::optional<double> left;
    std::optional<double> top;
    double zoom = 0;
    QString fit;
    QVariantMap out{{QStringLiteral("page"), page}};
    if (type == QStringLiteral("/XYZ")) {
        left = part(2);
        top = part(3);
        zoom = std::max(0.0, part(4).value_or(0));
    } else if (type == QStringLiteral("/FitH") || type == QStringLiteral("/FitBH")) {
        top = part(2);
        fit = type == QStringLiteral("/FitH") ? QStringLiteral("width") : QStringLiteral("visible");
    } else if (type == QStringLiteral("/FitV") || type == QStringLiteral("/FitBV")) {
        left = part(2);
        fit = QStringLiteral("height");
    } else if (type == QStringLiteral("/FitR") && part(2) && part(3) && part(4) && part(5)) {
        const auto r = frame.fromPdf(PdfRect{std::min(*part(2), *part(4)), std::min(*part(3), *part(5)), std::max(*part(2), *part(4)), std::max(*part(3), *part(5))});
        out.insert(QStringLiteral("box"), QRectF{QPointF{r.left, r.top}, QPointF{r.right, r.bottom}});
        left = std::min(*part(2), *part(4));
        top = std::max(*part(3), *part(5));
        fit = QStringLiteral("box");
    } else if (type == QStringLiteral("/Fit") || type == QStringLiteral("/FitB")) fit = QStringLiteral("page");
    // A side that is not given is the page's own edge. On a page that is turned, its left is the height shown.
    const auto at = frame.fromPdf(PdfPoint{left.value_or(frame.box.x0), top.value_or(frame.box.y1)});
    const bool turned = frame.rotate % 180 != 0;
    const bool hasTop = (turned ? left : top).has_value() && at.y > 0 && at.y <= 1; // some files carry places off the page
    out.insert(QStringLiteral("fx"), at.x > 0 && at.x <= 1 ? at.x : 0.0);
    out.insert(QStringLiteral("fy"), hasTop ? at.y : 0.0);
    out.insert(QStringLiteral("hasTop"), hasTop);
    out.insert(QStringLiteral("fit"), fit);
    out.insert(QStringLiteral("zoom"), zoom);
    return out;
}

QVariantMap PdfPlaces::actionOf(const QJsonObject& entry) const {
    if (entry.contains(QStringLiteral("/Dest"))) return place(entry.value(QStringLiteral("/Dest")));
    const QJsonObject action = value(entry, "/A").toObject();
    const QString type = value(action, "/S").toString();
    if (type.isEmpty()) return {};
    if (type == QStringLiteral("/GoTo")) return place(action.value(QStringLiteral("/D")));
    if (type == QStringLiteral("/URI")) return made("uri", textOf(value(action, "/URI")));
    if (type == QStringLiteral("/Named")) return made("named", value(action, "/N").toString().mid(1));
    if (type != QStringLiteral("/GoToR") && type != QStringLiteral("/Launch")) return made("other", {});
    const QJsonValue file = value(action, "/F");
    QString name = textOf(file);
    if (name.isEmpty()) name = textOf(value(file.toObject(), "/UF"));
    if (name.isEmpty()) name = textOf(value(file.toObject(), "/F"));
    if (name.isEmpty()) name = textOf(value(value(action, "/Win").toObject(), "/F"));
    QVariantMap open = made("file", name);
    const QJsonValue target = value(action, "/D").toArray().at(0); // a page number in that file, from 0
    if (target.isDouble()) open.insert(QStringLiteral("page"), target.toInt());
    return open;
}

QList<PdfLink> PdfPlaces::linksOn(int page) const {
    QList<PdfLink> out;
    if (page < 0 || page >= pageCount()) return out;
    const PageFrame& frame = frames_[static_cast<std::size_t>(page)];
    const double width = frame.displayedWidth();
    const double height = frame.displayedHeight();
    const auto shown = [&](double x0, double y0, double x1, double y1) {
        const auto r = frame.fromPdf(PdfRect{std::min(x0, x1), std::min(y0, y1), std::max(x0, x1), std::max(y0, y1)});
        return QRectF{QPointF{r.left * width, r.top * height}, QPointF{r.right * width, r.bottom * height}};
    };
    for (const auto& entry : value(pages_.at(page), "/Annots").toArray()) {
        const QJsonObject link = objects_.resolve(entry).toObject();
        constexpr int unseen = 1 << 1 | 1 << 5; // hidden, not on the screen
        if (value(link, "/Subtype").toString() != QStringLiteral("/Link") || (value(link, "/F").toInt() & unseen) != 0) continue;
        PdfLink one;
        one.action = actionOf(link);
        if (one.action.isEmpty()) continue;
        const auto numbers = [&](const char* key) {
            std::vector<double> list;
            for (const auto& item : value(link, key).toArray()) list.push_back(objects_.resolve(item).toDouble());
            return list;
        };
        const auto q = numbers("/QuadPoints");
        for (std::size_t i = 0; i + 8 <= q.size(); i += 8) {
            one.pieces << shown(std::min({q[i], q[i + 2], q[i + 4], q[i + 6]}), std::min({q[i + 1], q[i + 3], q[i + 5], q[i + 7]}),
                                std::max({q[i], q[i + 2], q[i + 4], q[i + 6]}), std::max({q[i + 1], q[i + 3], q[i + 5], q[i + 7]}));
        }
        const auto r = numbers("/Rect");
        const QRectF whole = r.size() == 4 ? shown(r[0], r[1], r[2], r[3]) : QRectF{};
        // Pieces outside the link's own box are damage: then the box counts.
        const QRectF room = whole.adjusted(-2, -2, 2, 2);
        if (one.pieces.isEmpty() || !std::ranges::all_of(one.pieces, [&room](const QRectF& piece) { return !piece.isEmpty() && room.contains(piece); })) one.pieces = {whole};
        if (!one.pieces.first().isEmpty()) out << one;
    }
    return out;
}

QVariantMap checkedAction(const QVariantMap& action, const QString& bookPath) {
    const QString kind = action.value(QStringLiteral("kind")).toString();
    const QString target = action.value(QStringLiteral("target")).toString();
    if (action.isEmpty()) return {};
    if (action.contains(QStringLiteral("fx"))) {
        QVariantMap place = action;
        place.insert(QStringLiteral("kind"), QStringLiteral("place"));
        return place;
    }
    if (kind == QStringLiteral("uri")) {
        const QString scheme = QUrl{target}.scheme().toLower();
        const bool open = scheme == QStringLiteral("http") || scheme == QStringLiteral("https") || scheme == QStringLiteral("mailto");
        return open ? action : made("blocked", target);
    }
    if (kind == QStringLiteral("named")) {
        static const QStringList known{QStringLiteral("NextPage"), QStringLiteral("PrevPage"), QStringLiteral("FirstPage"), QStringLiteral("LastPage"),
                                       QStringLiteral("GoBack"), QStringLiteral("GoForward"), QStringLiteral("GoToPage"), QStringLiteral("Find"),
                                       QStringLiteral("FullScreen"), QStringLiteral("FitPage"), QStringLiteral("FitWidth"), QStringLiteral("ActualSize")};
        return known.contains(target) ? action : made("blocked", target);
    }
    if (kind != QStringLiteral("file")) return made("blocked", {});
    // Only a PDF, opened by Atlas itself and never run. A server named by the PDF
    // is not contacted: that alone would tell it who is reading. A drive letter is
    // fine even for a network drive: the reader connected that one.
    QString name = QDir::fromNativeSeparators(target);
    if (name.startsWith(QStringLiteral("//")) || !name.endsWith(QStringLiteral(".pdf"), Qt::CaseInsensitive)) return made("blocked", name);
    static const QRegularExpression drive{QStringLiteral("^/([A-Za-z])/")}; // the PDF way to write C:/
    name.replace(drive, QStringLiteral("\\1:/"));
    const QString file = QDir::cleanPath(QFileInfo{bookPath}.absoluteDir().absoluteFilePath(name));
    if (!QFileInfo{file}.isFile()) return made("missing", QFileInfo{name}.fileName());
    QVariantMap open = made("pdf", file);
    open.insert(QStringLiteral("page"), action.value(QStringLiteral("page"), -1));
    return open;
}

} // namespace atlas::app
