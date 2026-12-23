#include "app/document/QpdfOutlineWriter.h"

#include "app/document/QpdfJson.h"
#include "core/bookmarks/LocationEnvelope.h"

#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonValue>
#include <QFile>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <QThread>

#include <algorithm>
#include <cmath>
#include <functional>
#include <unordered_map>

namespace atlas::app {
namespace {

using qpdfjson::inherited;
using qpdfjson::isRef;
using qpdfjson::Objects;
using qpdfjson::Run;
using qpdfjson::runQpdf;

// Object references are renumbered when qpdf writes; compare structure, not
// numbers. Page references become their page index so destinations compare.
QJsonValue normalized(const QJsonValue& value, const QHash<QString, int>& pageIndex) {
    if (value.isDouble()) return std::round(value.toDouble() * 1000.0) / 1000.0; // 72 and 72.0 are one number
    if (isRef(value)) {
        const auto found = pageIndex.find(value.toString());
        return found == pageIndex.end() ? QJsonValue{QStringLiteral("<ref>")}
                                        : QJsonValue{QStringLiteral("<page %1>").arg(found.value())};
    }
    if (value.isArray()) {
        QJsonArray out;
        for (const auto& item : value.toArray()) out.append(normalized(item, pageIndex));
        return out;
    }
    if (value.isObject()) {
        QJsonObject out;
        const QJsonObject in = value.toObject();
        for (auto it = in.begin(); it != in.end(); ++it) out.insert(it.key(), normalized(it.value(), pageIndex));
        return out;
    }
    return value;
}

const QStringList& linkKeys() {
    static const QStringList keys{QStringLiteral("/Parent"), QStringLiteral("/First"), QStringLiteral("/Last"),
                                  QStringLiteral("/Next"), QStringLiteral("/Prev"), QStringLiteral("/Count")};
    return keys;
}

QJsonObject withoutLinks(QJsonObject dict) {
    for (const auto& key : linkKeys()) dict.remove(key);
    return dict;
}

// qpdf writes AES where a PDF with these settings used the older RC4. The password
// and the permissions stay; the other way round would be a weaker file.
QJsonObject withStrongerCipher(QJsonObject preservation) {
    QJsonObject encrypt = preservation.value(QStringLiteral("encrypt")).toObject();
    QJsonObject filters = encrypt.value(QStringLiteral("/CF")).toObject();
    for (const QString& name : filters.keys()) {
        QJsonObject filter = filters.value(name).toObject();
        if (filter.value(QStringLiteral("/CFM")).toString() != QStringLiteral("/V2")) continue;
        filter.insert(QStringLiteral("/CFM"), QStringLiteral("/AESV2"));
        filters.insert(name, filter);
    }
    encrypt.insert(QStringLiteral("/CF"), filters);
    preservation.insert(QStringLiteral("encrypt"), encrypt);
    return preservation;
}

// What a bookmark points to besides other bookmarks. The structure tree (/SE) is
// compared with the rest of the document.
QJsonObject objectsBehind(QJsonObject dict) {
    dict = withoutLinks(dict);
    for (const auto* key : {"/Title", "/C", "/F"}) dict.remove(QLatin1String(key)); // compared by themselves
    dict.remove(QStringLiteral("/SE"));
    return dict;
}

// A fingerprint of everything reachable from the roots it is given, whatever
// numbers the objects have: each object is numbered in the order it is met, so
// two files give the same fingerprint only when the same objects refer to each
// other in the same way. Pages count as themselves (their dictionaries are
// roots). How a stream is packed (/Length, /Filter, /DecodeParms) is qpdf's
// business; what its dictionary says otherwise is not.
class GraphFingerprint final {
public:
    GraphFingerprint(const Objects& objects, const QHash<QString, int>& pages, const QHash<QString, QByteArray>& named)
        : objects_{objects}, pages_{pages}, named_{named} {}

    void addRoot(const QJsonValue& value) {
        write(value, 0);
        while (next_ < queue_.size()) {
            const QString ref = queue_.at(next_++);
            const QJsonObject wrapper = objects_.map.value(QStringLiteral("obj:") + ref).toObject();
            if (wrapper.contains(QStringLiteral("stream"))) {
                QJsonObject dict = objects_.dict(ref);
                for (const auto* key : {"/Length", "/Filter", "/DecodeParms"}) dict.remove(QLatin1String(key));
                hash_.addData("stream");
                write(dict, 0);
            } else {
                write(wrapper.value(QStringLiteral("value")), 0);
            }
        }
    }
    [[nodiscard]] QString result() const { return QString::fromLatin1(hash_.result().toHex()); }

private:
    [[nodiscard]] bool isNull(const QJsonValue& value) const {
        const QJsonValue resolved = isReference(value) ? objects_.resolve(value) : value;
        return resolved.isNull() || resolved.isUndefined();
    }
    static bool isReference(const QJsonValue& value) {
        return value.isString() && value.toString().endsWith(QStringLiteral(" R")) && isRef(value);
    }
    void write(const QJsonValue& value, int depth) {
        if (depth > 256) {
            hash_.addData("deep");
        } else if (isNull(value)) {
            hash_.addData("null;"); // a reference to nothing means null
        } else if (isReference(value)) {
            const QString ref = value.toString();
            if (const auto page = pages_.find(ref); page != pages_.end()) {
                hash_.addData("page" + QByteArray::number(page.value()) + ';');
                return;
            }
            if (const auto name = named_.find(ref); name != named_.end()) {
                hash_.addData(name.value()); // a comment the save may have changed
                return;
            }
            auto known = numbers_.find(ref);
            if (known == numbers_.end()) {
                known = numbers_.insert(ref, static_cast<int>(numbers_.size()));
                queue_.push_back(ref);
            }
            hash_.addData("obj" + QByteArray::number(known.value()) + ';');
        } else if (value.isArray()) {
            hash_.addData("[");
            for (const auto& item : value.toArray()) write(item, depth + 1);
            hash_.addData("]");
        } else if (value.isObject()) {
            const QJsonObject dict = value.toObject();
            hash_.addData("{");
            for (auto it = dict.begin(); it != dict.end(); ++it) {
                if (isNull(it.value())) continue; // a null entry is the same as no entry
                text(it.key());
                write(it.value(), depth + 1);
            }
            hash_.addData("}");
        } else if (value.isString()) {
            text(value.toString());
        } else if (value.isBool()) {
            hash_.addData(value.toBool() ? "true;" : "false;");
        } else {
            hash_.addData(QByteArray::number(std::round(value.toDouble() * 1000.0), 'f', 0) + ';');
        }
    }
    void text(const QString& string) {
        const QByteArray bytes = string.toUtf8();
        hash_.addData("s" + QByteArray::number(bytes.size()) + ':');
        hash_.addData(bytes);
    }

    const Objects& objects_;
    const QHash<QString, int>& pages_;
    const QHash<QString, QByteArray>& named_;
    QHash<QString, int> numbers_;
    QStringList queue_;
    qsizetype next_{0};
    QCryptographicHash hash_{QCryptographicHash::Sha256};
};

std::optional<bookmarks::PageGeometry> geometryOf(const QJsonValue& box, const QJsonValue& rotate) {
    const QJsonArray numbers = box.toArray();
    if (numbers.size() != 4) return std::nullopt;
    double v[4];
    for (int i = 0; i < 4; ++i) {
        if (!numbers.at(i).isDouble()) return std::nullopt;
        v[i] = numbers.at(i).toDouble();
    }
    bookmarks::PageGeometry page;
    page.left = std::min(v[0], v[2]);
    page.right = std::max(v[0], v[2]);
    page.bottom = std::min(v[1], v[3]);
    page.top = std::max(v[1], v[3]);
    page.rotate = rotate.isDouble() ? static_cast<int>(rotate.toDouble()) : 0;
    if (!(page.right > page.left) || !(page.top > page.bottom)) return std::nullopt;
    return page;
}

// A page's content streams, however the page names them.
QJsonArray contentsOf(const Objects& objects, const QJsonObject& page) {
    const QJsonValue value = page.value(QStringLiteral("/Contents"));
    const QJsonValue resolved = objects.resolve(value);
    if (resolved.isArray()) return resolved.toArray();
    return isRef(value) ? QJsonArray{value} : QJsonArray{};
}

void collectItems(const QJsonArray& list, const QString& parentKey, const Objects& objects,
                  QVector<PdfOutlineItem>& out, int depth) {
    for (int i = 0; i < list.size(); ++i) {
        const QJsonObject entry = list.at(i).toObject();
        PdfOutlineItem item;
        item.key = parentKey.isEmpty() ? QString::number(i) : parentKey + u'/' + QString::number(i);
        item.parentKey = parentKey;
        item.title = entry.value(QStringLiteral("title")).toString();
        for (QChar& c : item.title) if (c < QChar::Space) c = QChar::Space; // as Qt PDF, and so Atlas, shows it
        item.objectRef = entry.value(QStringLiteral("object")).toString();
        item.dict = objects.dict(item.objectRef);
        item.destPage = entry.value(QStringLiteral("destpageposfrom1")).toInt(0) - 1;
        item.open = entry.value(QStringLiteral("open")).toBool(false);
        out.push_back(item);
        if (depth < 256) collectItems(entry.value(QStringLiteral("kids")).toArray(), item.key, objects, out, depth + 1);
    }
}

QString utf8(const std::string& text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

double rounded(double value) { return std::round(value * 1000.0) / 1000.0; }

// The entry that opens a web or mail address.
QJsonObject uriAction(const std::string& uri) {
    return {{QStringLiteral("/S"), QStringLiteral("/URI")}, {QStringLiteral("/URI"), QStringLiteral("u:") + utf8(uri)}};
}

void writeLook(QJsonObject& dict, const bookmarks::TitleLook& was, const bookmarks::TitleLook& look) {
    if (look.color != was.color) {
        if (look.color == 0) dict.remove(QStringLiteral("/C"));
        else dict.insert(QStringLiteral("/C"), QJsonArray{rounded((look.color >> 16) / 255.0), rounded((look.color >> 8 & 0xFF) / 255.0),
                                                          rounded((look.color & 0xFF) / 255.0)});
    }
    if (look.bold != was.bold || look.italic != was.italic) {
        const int flags = (dict.value(QStringLiteral("/F")).toInt() & ~3) | (look.italic ? 1 : 0) | (look.bold ? 2 : 0);
        if (flags == 0) dict.remove(QStringLiteral("/F"));
        else dict.insert(QStringLiteral("/F"), flags);
    }
}

// An Atlas destination as a PDF destination array on `pageRef`.
std::optional<QJsonArray> destinationArray(const std::string& location, const PdfSourceOutline& source) {
    const auto place = bookmarks::placeOf(location);
    if (!place) return std::nullopt;
    const auto& dest = *place;
    if (dest.pageIndex >= static_cast<std::uint32_t>(source.pageRefs.size())) return std::nullopt;
    const QString ref = source.pageRefs.at(static_cast<qsizetype>(dest.pageIndex));
    const auto& page = source.pages.at(static_cast<qsizetype>(dest.pageIndex));
    using K = bookmarks::DestinationKind;
    const bool upright = ((page.rotate % 360) + 360) % 360 == 0;
    const auto point = bookmarks::pdfPointFromFractions(page, dest.left.value_or(0.0), dest.top.value_or(0.0));
    switch (dest.kind) {
    case K::fit: return QJsonArray{ref, QStringLiteral("/Fit")};
    case K::fitB: return QJsonArray{ref, QStringLiteral("/FitB")};
    case K::fitH:
    case K::fitBH:
        if (upright) return QJsonArray{ref, dest.kind == K::fitH ? QStringLiteral("/FitH") : QStringLiteral("/FitBH"),
                                      dest.top ? QJsonValue{rounded(point.y)} : QJsonValue{}};
        break;
    case K::fitV:
    case K::fitBV:
        if (upright) return QJsonArray{ref, dest.kind == K::fitV ? QStringLiteral("/FitV") : QStringLiteral("/FitBV"),
                                      dest.left ? QJsonValue{rounded(point.x)} : QJsonValue{}};
        break;
    case K::fitR:
        if (upright && dest.right && dest.bottom) {
            const auto corner = bookmarks::pdfPointFromFractions(page, *dest.right, *dest.bottom);
            return QJsonArray{ref, QStringLiteral("/FitR"), rounded(point.x), rounded(corner.y), rounded(corner.x),
                              rounded(point.y)};
        }
        break;
    case K::xyz: break;
    }
    // XYZ (also the faithful form of the other kinds on a rotated page).
    return QJsonArray{ref, QStringLiteral("/XYZ"), dest.left ? QJsonValue{rounded(point.x)} : QJsonValue{},
                      dest.top ? QJsonValue{rounded(point.y)} : QJsonValue{},
                      dest.zoom ? QJsonValue{*dest.zoom} : QJsonValue{}};
}

} // namespace

bookmarks::TitleLook titleLookOf(const Objects& objects, const QJsonObject& item) {
    bookmarks::TitleLook look;
    const QJsonArray color = objects.resolve(item.value(QStringLiteral("/C"))).toArray();
    if (color.size() == 3) {
        for (const auto& part : color) {
            const double value = objects.resolve(part).toDouble(0.0);
            look.color = look.color << 8 | static_cast<std::uint32_t>(std::lround(std::clamp(value, 0.0, 1.0) * 255.0));
        }
    }
    const int flags = objects.resolve(item.value(QStringLiteral("/F"))).toInt(0);
    look.italic = (flags & 1) != 0;
    look.bold = (flags & 2) != 0;
    return look;
}

PdfSourceOutline QpdfOutlineWriter::parse(const QByteArray& json) {
    PdfSourceOutline out;
    QJsonParseError error;
    const QJsonObject root = QJsonDocument::fromJson(json, &error).object();
    if (error.error != QJsonParseError::NoError || !root.contains(QStringLiteral("qpdf"))) {
        out.error = QStringLiteral("unreadable");
        return out;
    }
    const QJsonArray qpdf = root.value(QStringLiteral("qpdf")).toArray();
    if (qpdf.size() < 2) {
        out.error = QStringLiteral("unreadable");
        return out;
    }
    out.maxObjectId = qpdf.at(0).toObject().value(QStringLiteral("maxobjectid")).toInt();
    Objects objects{qpdf.at(1).toObject()};
    const QJsonObject trailer = objects.map.value(QStringLiteral("trailer")).toObject().value(QStringLiteral("value")).toObject();
    out.rootRef = trailer.value(QStringLiteral("/Root")).toString();
    out.rootDict = objects.dict(out.rootRef);
    if (out.rootRef.isEmpty() || out.rootDict.isEmpty()) {
        out.error = QStringLiteral("unreadable");
        return out;
    }
    out.outlinesDict = objects.resolve(out.rootDict.value(QStringLiteral("/Outlines"))).toObject();

    for (const auto& value : root.value(QStringLiteral("pages")).toArray()) {
        const QString ref = value.toObject().value(QStringLiteral("object")).toString();
        const QJsonObject dict = objects.dict(ref);
        const auto geometry = geometryOf(qpdfjson::pageBox(objects, dict), inherited(objects, dict, QStringLiteral("/Rotate")));
        if (!geometry) {
            out.error = QStringLiteral("pageGeometry");
            return out;
        }
        out.pageRefs.push_back(ref);
        out.pages.push_back(*geometry);
    }
    collectItems(root.value(QStringLiteral("outlines")).toArray(), {}, objects, out.items, 0);
    out.json = root;
    out.objects = objects;
    out.trailer = trailer;
    out.preservation = preservationOf(out);
    out.ok = true;
    return out;
}

QJsonObject QpdfOutlineWriter::preservationOf(const PdfSourceOutline& source, const AnnotsMask& mask) {
    const Objects& objects = source.objects;
    QHash<QString, int> pageIndex;
    QHash<QString, QByteArray> named;
    QJsonArray pages;
    QHash<QString, int> uses; // pages that list the same annotation
    for (qsizetype i = 0; i < source.pageRefs.size(); ++i) {
        pageIndex.insert(source.pageRefs[i], static_cast<int>(i));
        if (mask.pages.isEmpty()) continue;
        for (const auto& value : objects.resolve(objects.dict(source.pageRefs[i]).value(QStringLiteral("/Annots"))).toArray()) {
            if (isRef(value)) ++uses[value.toString()];
        }
    }
    for (qsizetype i = 0; i < source.pageRefs.size(); ++i) {
        const int page = static_cast<int>(i);
        const QJsonObject dict = objects.dict(source.pageRefs[i]);
        const QJsonValue media = inherited(objects, dict, QStringLiteral("/MediaBox"));
        QJsonValue box = inherited(objects, dict, QStringLiteral("/CropBox"));
        if (!box.isArray()) box = media;
        QJsonValue resources = inherited(objects, dict, QStringLiteral("/Resources"));
        QJsonObject summary = dict;
        summary.remove(QStringLiteral("/Parent"));
        if (const auto entries = mask.pages.find(page); entries != mask.pages.end()) {
            const QJsonArray annots = objects.resolve(dict.value(QStringLiteral("/Annots"))).toArray();
            QJsonArray compared;
            int place = 0;
            for (const AnnotsMask::Entry& entry : entries.value()) {
                const QByteArray name = "comment" + QByteArray::number(page) + '.' + QByteArray::number(place++) + ';';
                if (entry.index < 0) continue;
                const QJsonValue value = annots.at(entry.index);
                // On another page too: that page must still have it as it was.
                if (isRef(value) && uses.value(value.toString()) == 1) named.insert(value.toString(), name);
                if (entry.compare) compared.append(objects.resolve(value));
            }
            summary.remove(QStringLiteral("/Annots"));
            if (!compared.isEmpty()) summary.insert(QStringLiteral("=Annots"), compared);
        }
        if (const auto drawn = mask.drawnInto.find(page); drawn != mask.drawnInto.end()) {
            // The page's own content stays, between two pieces Atlas adds, and its
            // resources gain only the drawings.
            QJsonArray contents = contentsOf(objects, dict);
            QJsonObject own = resources.toObject();
            QJsonObject pictures = objects.resolve(own.value(QStringLiteral("/XObject"))).toObject();
            if (drawn.value()) {
                if (!contents.isEmpty()) contents.removeFirst();
                if (!contents.isEmpty()) contents.removeLast();
                for (const QString& key : pictures.keys()) {
                    if (key.startsWith(QpdfOutlineWriter::flattenedName())) pictures.remove(key);
                }
            }
            own.remove(QStringLiteral("/XObject"));
            resources = own;
            summary.remove(QStringLiteral("/Resources"));
            summary.insert(QStringLiteral("/Contents"), contents);
            summary.insert(QStringLiteral("=XObject"), pictures);
        }
        summary.insert(QStringLiteral("=MediaBox"), media);
        summary.insert(QStringLiteral("=CropBox"), box);
        summary.insert(QStringLiteral("=Rotate"), inherited(objects, dict, QStringLiteral("/Rotate")));
        summary.insert(QStringLiteral("=Resources"), resources);
        pages.append(summary);
    }

    // What a save must leave alone (references normalized).
    const auto entry = [&](const char* key) { return objects.resolve(source.rootDict.value(QLatin1String(key))); };
    const QJsonValue info = source.trailer.value(QStringLiteral("/Info"));
    QJsonObject rootRest = source.rootDict;
    rootRest.remove(QStringLiteral("/Outlines"));
    QJsonObject preservation;
    preservation.insert(QStringLiteral("pages"), normalized(pages, pageIndex));
    preservation.insert(QStringLiteral("root"), normalized(rootRest, pageIndex));
    preservation.insert(QStringLiteral("info"), normalized(objects.resolve(info), pageIndex));
    // Encryption compared by what it means: qpdf writes the implicit /Length 40
    // of V1 explicitly, which changes nothing.
    QJsonObject encrypt = objects.resolve(source.trailer.value(QStringLiteral("/Encrypt"))).toObject();
    if (encrypt.value(QStringLiteral("/V")).toInt(0) <= 1 && encrypt.value(QStringLiteral("/Length")).toInt(40) == 40)
        encrypt.remove(QStringLiteral("/Length"));
    for (const auto* key : {"/OE", "/UE"}) { // written empty where the PDF had none
        if (encrypt.value(QLatin1String(key)).toString() == QStringLiteral("u:")) encrypt.remove(QLatin1String(key));
    }
    preservation.insert(QStringLiteral("encrypt"), normalized(encrypt, pageIndex));
    preservation.insert(QStringLiteral("acroform"), normalized(entry("/AcroForm"), pageIndex));
    preservation.insert(QStringLiteral("names"), normalized(entry("/Names"), pageIndex));
    // The lines above compare one level; this follows every reference, so a
    // changed annotation, form field or layer behind one is noticed too.
    rootRest.remove(QStringLiteral("/Pages")); // the pages are compared one by one
    GraphFingerprint graph{objects, pageIndex, named};
    graph.addRoot(pages);
    graph.addRoot(rootRest);
    graph.addRoot(info);
    preservation.insert(QStringLiteral("graph"), graph.result());
    return preservation;
}

namespace {
// qpdf keeps five decimals of a number written as 1.5e-07, so none is.
QByteArray plainNumbers(const QByteArray& json) {
    QByteArray out;
    out.reserve(json.size());
    bool inString = false;
    for (qsizetype i = 0; i < json.size(); ++i) {
        const char c = json[i];
        if (inString || !(c == '-' || (c >= '0' && c <= '9'))) {
            out += c;
            if (inString && c == '\\') out += json[++i];
            else if (c == '"') inString = !inString;
            continue;
        }
        const qsizetype start = i;
        while (i + 1 < json.size() && QByteArrayView("0123456789+-.eE").contains(json[i + 1])) ++i;
        const QByteArray number = json.mid(start, i + 1 - start);
        out += number.contains('e') || number.contains('E')
            ? QByteArray::number(number.toDouble(), 'f', QLocale::FloatingPointShortest) : number;
    }
    return out;
}
} // namespace

PdfSourceOutline QpdfOutlineWriter::read(const QString& qpdf, const QString& path, const QString& password) {
    const Run run = runQpdf(qpdf,
                            {QStringLiteral("--json=2"), QStringLiteral("--json-key=outlines"),
                             QStringLiteral("--json-key=pages"), QStringLiteral("--json-key=qpdf")},
                            {path}, password);
    if (run.exitCode != 0 && run.exitCode != 3) {
        PdfSourceOutline out;
        out.error = run.exitCode < 0 ? QStringLiteral("qpdfUnavailable") : QStringLiteral("unreadable");
        return out;
    }
    PdfSourceOutline out = parse(run.output);
    const bool packed = std::any_of(out.objects.map.begin(), out.objects.map.end(), [](const QJsonValue& object) {
        return object.toObject().value(QStringLiteral("stream")).toObject().value(QStringLiteral("dict")).toObject()
                   .value(QStringLiteral("/Type")).toString() == QStringLiteral("/ObjStm");
    });
    if (out.ok && packed) {
        static const QRegularExpression entry{QStringLiteral("(\\d+)/0: compressed; stream = (\\d+)")};
        const QString table = QString::fromLatin1(runQpdf(qpdf, {QStringLiteral("--show-xref")}, {path}, password).output);
        for (auto match = entry.globalMatch(table); match.hasNext();) {
            const auto found = match.next();
            out.packedIn.insert(QStringLiteral("obj:%1 0 R").arg(found.captured(1)), found.captured(2).toInt());
        }
    }
    return out;
}

QString QpdfOutlineWriter::flattenedName() { return QStringLiteral("/AtlasComment"); }

QJsonArray QpdfOutlineWriter::pageContents(const PdfSourceOutline& source, const QJsonObject& page) {
    return contentsOf(source.objects, page);
}

QByteArray QpdfOutlineWriter::updateDocument(const PdfSourceOutline& source, const QJsonObject& objects) {
    const QJsonObject header{{QStringLiteral("jsonversion"), 2}, {QStringLiteral("maxobjectid"), source.maxObjectId}};
    QSet<int> touched;
    for (auto it = objects.begin(); it != objects.end(); ++it) {
        if (const auto home = source.packedIn.find(it.key()); home != source.packedIn.end()) touched.insert(home.value());
    }
    QJsonObject all = objects;
    QJsonObject reads;
    for (auto it = source.packedIn.begin(); it != source.packedIn.end(); ++it) {
        if (!touched.contains(it.value())) continue;
        reads.insert(QStringLiteral("/Pack%1").arg(it.value()), it.key().sliced(4));
        if (all.contains(it.key())) continue;
        if (const auto unchanged = source.objects.map.find(it.key()); unchanged != source.objects.map.end())
            all.insert(it.key(), unchanged.value());
    }
    QByteArray changes = QJsonDocument{all}.toJson(QJsonDocument::Compact);
    if (!reads.isEmpty()) {
        int free = source.maxObjectId;
        for (const QString& key : all.keys()) free = std::max(free, key.sliced(4).section(u' ', 0, 0).toInt());
        // QJsonObject sorts its keys, and this one must be the first.
        changes.insert(1, "\"obj:" + QByteArray::number(free + 1) + " 0 R\":"
                              + QJsonDocument{QJsonObject{{QStringLiteral("value"), reads}}}.toJson(QJsonDocument::Compact) + ',');
    }
    return plainNumbers("{\"qpdf\":[" + QJsonDocument{header}.toJson(QJsonDocument::Compact) + ',' + changes + "]}");
}

std::optional<QByteArray> QpdfOutlineWriter::buildUpdate(const PdfSourceOutline& source,
                                                         const bookmarks::BaseSnapshot& base,
                                                         const bookmarks::SavePlan& plan, QString* reason) {
    int next = source.maxObjectId + 1;
    const auto objects = buildObjects(source, base, plan, next, reason);
    if (!objects) return std::nullopt;
    return updateDocument(source, *objects);
}

std::optional<QJsonObject> QpdfOutlineWriter::buildObjects(const PdfSourceOutline& source,
                                                           const bookmarks::BaseSnapshot& base,
                                                           const bookmarks::SavePlan& plan, int& next, QString* reason) {
    const auto fail = [reason](const char* why) -> std::optional<QJsonObject> {
        if (reason) *reason = QString::fromLatin1(why);
        return std::nullopt;
    };
    // The PDF must be the one the base snapshot was read from, item for item.
    if (!source.ok || source.items.size() != static_cast<qsizetype>(base.nodes.size())) return fail("outlineMismatch");
    QHash<QString, const PdfOutlineItem*> byKey;
    for (const auto& item : source.items) byKey.insert(item.key, &item);
    for (const auto& node : base.nodes) {
        const auto found = byKey.find(utf8(node.key));
        if (found == byKey.end() || found.value()->title != utf8(node.title) ||
            found.value()->parentKey != (node.parentKey ? utf8(*node.parentKey) : QString{}))
            return fail("outlineMismatch");
    }

    const QString outlinesRef = QStringLiteral("%1 0 R").arg(next++);
    QVector<QString> refs;
    QVector<QJsonObject> dicts;
    QVector<QVector<int>> children(plan.items.size());
    QVector<int> tops;
    QVector<bool> open;
    for (qsizetype i = 0; i < static_cast<qsizetype>(plan.items.size()); ++i) {
        const auto& item = plan.items[static_cast<std::size_t>(i)];
        refs.push_back(QStringLiteral("%1 0 R").arg(next++));
        QJsonObject dict;
        bool isOpen = false;
        bookmarks::TitleLook look;
        if (item.baseKey) {
            const PdfOutlineItem* original = byKey.value(utf8(*item.baseKey));
            dict = withoutLinks(original->dict);
            isOpen = original->open;
            look = titleLookOf(source.objects, original->dict);
        }
        if (item.lookChanged) writeLook(dict, look, item.look);
        if (item.titleChanged) dict.insert(QStringLiteral("/Title"), QStringLiteral("u:") + utf8(item.title));
        if (item.locationChanged) {
            dict.remove(QStringLiteral("/Dest"));
            dict.remove(QStringLiteral("/A"));
            if (const auto uri = bookmarks::uriOf(item.location)) {
                dict.insert(QStringLiteral("/A"), uriAction(*uri));
            } else if (!item.location.empty()) {
                const auto dest = destinationArray(item.location, source);
                if (!dest) return fail("unreadableLocation");
                dict.insert(QStringLiteral("/Dest"), *dest);
            }
        }
        dicts.push_back(dict);
        open.push_back(isOpen);
        if (item.parent >= 0) children[item.parent].push_back(static_cast<int>(i));
        else tops.push_back(static_cast<int>(i));
    }
    // /Count: descendants visible when this item's ancestors are open.
    std::function<int(int)> visible = [&](int index) {
        int count = 0;
        for (const int child : children[index]) count += 1 + (open[child] ? visible(child) : 0);
        return count;
    };
    const auto link = [&](const QVector<int>& list, const QString& parentRef) {
        for (qsizetype k = 0; k < list.size(); ++k) {
            QJsonObject& dict = dicts[list[k]];
            dict.insert(QStringLiteral("/Parent"), parentRef);
            if (k > 0) dict.insert(QStringLiteral("/Prev"), refs[list[k - 1]]);
            if (k + 1 < list.size()) dict.insert(QStringLiteral("/Next"), refs[list[k + 1]]);
        }
    };
    link(tops, outlinesRef);
    for (qsizetype i = 0; i < children.size(); ++i) {
        const auto& kids = children[i];
        link(kids, refs[i]);
        if (kids.isEmpty()) continue;
        dicts[i].insert(QStringLiteral("/First"), refs[kids.front()]);
        dicts[i].insert(QStringLiteral("/Last"), refs[kids.back()]);
        const int count = visible(static_cast<int>(i));
        dicts[i].insert(QStringLiteral("/Count"), open[i] ? count : -count);
    }

    QJsonObject objects;
    QJsonObject rootDict = source.rootDict;
    if (tops.isEmpty()) {
        rootDict.remove(QStringLiteral("/Outlines"));
    } else {
        QJsonObject outlines = withoutLinks(source.outlinesDict);
        outlines.insert(QStringLiteral("/Type"), QStringLiteral("/Outlines"));
        outlines.insert(QStringLiteral("/First"), refs[tops.front()]);
        outlines.insert(QStringLiteral("/Last"), refs[tops.back()]);
        int total = 0;
        for (const int top : tops) total += 1 + (open[top] ? visible(top) : 0);
        outlines.insert(QStringLiteral("/Count"), total);
        objects.insert(QStringLiteral("obj:") + outlinesRef, QJsonObject{{QStringLiteral("value"), outlines}});
        rootDict.insert(QStringLiteral("/Outlines"), outlinesRef);
    }
    for (qsizetype i = 0; i < refs.size(); ++i)
        objects.insert(QStringLiteral("obj:") + refs[i], QJsonObject{{QStringLiteral("value"), dicts[i]}});
    objects.insert(QStringLiteral("obj:") + source.rootRef, QJsonObject{{QStringLiteral("value"), rootDict}});
    return objects;
}

namespace {

QString writeOnce(const QString& qpdf, const QString& source, const QString& password, const QByteArray& update,
                  const QString& output, QString* detail) {
    // The update document sits beside the output (same folder, plain file)
    // and is removed afterwards.
    const QString jsonPath = output + QStringLiteral(".update.json");
    struct Remove final {
        QString path;
        ~Remove() { QFile::remove(path); }
    } cleanup{jsonPath};
    {
        QFile json{jsonPath};
        if (!json.open(QIODevice::WriteOnly | QIODevice::Truncate) || json.write(update) != update.size()) {
            if (detail) *detail = json.errorString();
            return QStringLiteral("tempFile");
        }
    }
    const Run written = runQpdf(qpdf, {QStringLiteral("--update-from-json=") + qpdfjson::pathForQpdf(jsonPath)},
                                {source, output}, password);
    if (detail) *detail = QString::fromUtf8(written.errors.left(800));
    if (written.exitCode < 0) return QStringLiteral("qpdfUnavailable");
    if (written.exitCode != 0 && written.exitCode != 3) return QStringLiteral("writeFailed");
    const Run check = runQpdf(qpdf, {QStringLiteral("--check")}, {output}, password);
    if (check.exitCode == 0) return {};
    if (detail) *detail = QString::fromUtf8((check.output.right(400) + check.errors.left(400)));
    if (check.exitCode == 3) { // warnings: acceptable only if the source has them too
        const Run sourceCheck = runQpdf(qpdf, {QStringLiteral("--check")}, {source}, password);
        if (sourceCheck.exitCode == 3) return {};
    }
    return QStringLiteral("validation");
}

} // namespace

QString QpdfOutlineWriter::write(const QString& qpdf, const QString& source, const QString& password,
                                 const QByteArray& update, const QString& output, QString* detail) {
    // A virus scanner may hold a new file for a moment, and a busy PC may start qpdf late.
    // The output is a file of our own, so a second try is safe.
    QElapsedTimer timer;
    timer.start();
    for (int attempt = 1;; ++attempt) {
        const QString reason = writeOnce(qpdf, source, password, update, output, detail);
        if (reason.isEmpty()) return {};
        qWarning("Atlas: writing the new PDF failed (%s), try %d", qPrintable(reason), attempt);
        if (attempt == 3 || timer.elapsed() > 10000 || QThread::currentThread()->isInterruptionRequested()) return reason;
        QThread::msleep(300 * attempt);
    }
}

QString QpdfOutlineWriter::verify(const PdfSourceOutline& before, const PdfSourceOutline& after,
                                  const bookmarks::SavePlan& plan) {
    if (!after.ok) return QStringLiteral("validation");
    if (after.preservation != before.preservation && after.preservation != withStrongerCipher(before.preservation)) return QStringLiteral("preservation");
    if (after.items.size() != static_cast<qsizetype>(plan.items.size())) return QStringLiteral("outlineDiffers");

    QHash<QString, int> beforePages;
    for (qsizetype i = 0; i < before.pageRefs.size(); ++i) beforePages.insert(before.pageRefs[i], static_cast<int>(i));
    QHash<QString, int> afterPages;
    for (qsizetype i = 0; i < after.pageRefs.size(); ++i) afterPages.insert(after.pageRefs[i], static_cast<int>(i));
    QHash<QString, const PdfOutlineItem*> beforeByKey;
    for (const auto& item : before.items) beforeByKey.insert(item.key, &item);

    // Keys the plan's tree should have, in the same depth-first order.
    QVector<QString> keys;
    QVector<int> childCount(static_cast<qsizetype>(plan.items.size()), 0);
    int topCount = 0;
    // The comparison below sees one level; these follow each kept bookmark's action too.
    const QHash<QString, QByteArray> none;
    GraphFingerprint keptBefore{before.objects, beforePages, none};
    GraphFingerprint keptAfter{after.objects, afterPages, none};
    for (const auto& item : plan.items) {
        const int position = item.parent >= 0 ? childCount[item.parent]++ : topCount++;
        keys.push_back(item.parent >= 0 ? keys[item.parent] + u'/' + QString::number(position) : QString::number(position));
    }
    for (qsizetype i = 0; i < keys.size(); ++i) {
        const auto& planned = plan.items[static_cast<std::size_t>(i)];
        const auto& written = after.items[i];
        if (written.key != keys[i] || written.title != utf8(planned.title)) return QStringLiteral("outlineDiffers");
        const PdfOutlineItem* source = planned.baseKey ? beforeByKey.value(utf8(*planned.baseKey)) : nullptr;
        const auto look = source && !planned.lookChanged ? titleLookOf(before.objects, source->dict) : planned.look;
        if (titleLookOf(after.objects, written.dict) != look) return QStringLiteral("outlineDiffers");
        const QJsonObject writtenDict = withoutLinks(written.dict);
        if (planned.baseKey && !planned.locationChanged) {
            const PdfOutlineItem* original = beforeByKey.value(utf8(*planned.baseKey));
            if (!original) return QStringLiteral("outlineDiffers");
            keptBefore.addRoot(objectsBehind(original->dict));
            keptAfter.addRoot(objectsBehind(written.dict));
        }
        if (planned.baseKey && !planned.titleChanged && !planned.locationChanged && !planned.lookChanged) {
            // Unchanged items keep every key exactly (references compared by page).
            const PdfOutlineItem* original = beforeByKey.value(utf8(*planned.baseKey));
            if (!original || normalized(withoutLinks(original->dict), beforePages) != normalized(writtenDict, afterPages))
                return QStringLiteral("outlineDiffers");
        }
        if (planned.locationChanged) {
            if (planned.location.empty()) {
                if (writtenDict.contains(QStringLiteral("/Dest")) || writtenDict.contains(QStringLiteral("/A")))
                    return QStringLiteral("outlineDiffers");
                continue;
            }
            if (const auto uri = bookmarks::uriOf(planned.location)) {
                if (writtenDict.contains(QStringLiteral("/Dest")) || after.objects.resolve(writtenDict.value(QStringLiteral("/A"))).toObject() != uriAction(*uri))
                    return QStringLiteral("outlineDiffers");
                continue;
            }
            const auto expected = destinationArray(planned.location, before);
            const QJsonArray actual = writtenDict.value(QStringLiteral("/Dest")).toArray();
            if (!expected || normalized(*expected, beforePages) != normalized(actual, afterPages))
                return QStringLiteral("outlineDiffers");
        }
    }
    if (keptBefore.result() != keptAfter.result()) return QStringLiteral("outlineDiffers");
    return {};
}

} // namespace atlas::app
