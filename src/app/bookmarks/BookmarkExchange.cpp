#include "app/bookmarks/BookmarkExchange.h"

#include "app/storage/ExportFile.h"

#include "core/bookmarks/LocationEnvelope.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>
#include <QXmlStreamReader>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <unordered_map>
#include <unordered_set>

namespace atlas::app {
namespace {

using bookmarks::BookmarkNode;
using bookmarks::StorageState;

QString qs(const std::string& text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }
std::string utf8(const QString& text) {
    const QByteArray bytes = text.toUtf8();
    return {bytes.constData(), static_cast<std::size_t>(bytes.size())};
}

int pageOf(const std::string& location) {
    if (location.empty()) return -1;
    const auto place = bookmarks::placeOf(location);
    return place ? static_cast<int>(place->pageIndex) : -1;
}

QString pageText(int page, const QStringList& labels) {
    if (page < 0) return {};
    return page < labels.size() && !labels.at(page).isEmpty() ? labels.at(page) : QString::number(page + 1);
}

} // namespace

std::vector<ExportItem> exportSelection(const std::vector<const BookmarkNode*>& inOrder, ExportScope scope,
                                        const std::string& subtreeRoot) {
    std::vector<ExportItem> out;
    std::unordered_map<std::string, int> levelBelow; // the level a node's children get
    std::unordered_set<std::string> inSubtree;
    for (const auto* node : inOrder) {
        if (scope == ExportScope::subtree) {
            const bool member = node->id == subtreeRoot || (node->parentId && inSubtree.contains(*node->parentId));
            if (!member) continue;
            inSubtree.insert(node->id);
        }
        int level = 0;
        if (node->parentId) {
            if (const auto parent = levelBelow.find(*node->parentId); parent != levelBelow.end()) level = parent->second;
        }
        const bool leftOut = node->state == StorageState::locallyHidden ||
                             (scope == ExportScope::localOnly && node->state == StorageState::embedded);
        levelBelow.emplace(node->id, leftOut ? level : level + 1);
        if (!leftOut) out.push_back({node, level});
    }
    return out;
}

QByteArray exportJson(const std::vector<ExportItem>& selection, const DocumentHints& hints, ExportScope scope,
                      const QString& exporterVersion, const QString& exportedUtc) {
    // Build the nested arrays from the depth-first list.
    std::vector<QJsonArray> stack(1);
    std::vector<QJsonObject> open;
    const auto closeTo = [&](std::size_t depth) {
        while (open.size() > depth) {
            QJsonObject item = open.back();
            open.pop_back();
            item.insert(QStringLiteral("children"), stack.back());
            stack.pop_back();
            stack.back().append(item);
        }
    };
    for (std::size_t i = 0; i < selection.size(); ++i) {
        const auto* node = selection[i].node;
        closeTo(static_cast<std::size_t>(selection[i].level));
        QJsonObject item;
        item.insert(QStringLiteral("id"), qs(node->id));
        item.insert(QStringLiteral("title"), qs(node->title));
        if (!node->location.empty()) item.insert(QStringLiteral("location"), qs(node->location));
        if (node->look.color != 0) item.insert(QStringLiteral("color"), QStringLiteral("#%1").arg(node->look.color, 6, 16, QLatin1Char('0')));
        if (node->look.bold) item.insert(QStringLiteral("bold"), true);
        if (node->look.italic) item.insert(QStringLiteral("italic"), true);
        if (!node->description.empty()) item.insert(QStringLiteral("notes"), qs(node->description));
        if (!node->tags.empty()) {
            QJsonArray tags;
            for (const auto& tag : node->tags) tags.append(qs(tag));
            item.insert(QStringLiteral("tags"), tags);
        }
        item.insert(QStringLiteral("state"), qs(std::string{bookmarks::stateName(node->state)}));
        open.push_back(item);
        stack.emplace_back();
    }
    closeTo(0);
    QJsonObject document{{QStringLiteral("title"), hints.title},
                         {QStringLiteral("fileName"), hints.fileName},
                         {QStringLiteral("pageCount"), hints.pageCount}};
    QJsonObject root{
        {QStringLiteral("format"), QString::fromLatin1(kExchangeFormat)},
        {QStringLiteral("schemaVersion"), QString::fromLatin1(kExchangeSchemaVersion)},
        {QStringLiteral("exporter"), QJsonObject{{QStringLiteral("name"), QStringLiteral("Atlas Reader")},
                                                 {QStringLiteral("version"), exporterVersion},
                                                 {QStringLiteral("exportedUtc"), exportedUtc}}},
        {QStringLiteral("document"), document},
        {QStringLiteral("scope"), scope == ExportScope::all       ? QStringLiteral("all")
                                  : scope == ExportScope::subtree ? QStringLiteral("subtree")
                                                                  : QStringLiteral("localOnly")},
        {QStringLiteral("bookmarks"), stack.front()},
    };
    return QJsonDocument{root}.toJson(QJsonDocument::Indented);
}

QByteArray exportMarkdown(const std::vector<ExportItem>& selection, const DocumentHints& hints,
                          const QStringList& pageLabels) {
    QString out = QStringLiteral("# ") + markdownText(hints.title.isEmpty() ? hints.fileName : hints.title) + u'\n';
    out += u'\n';
    for (std::size_t i = 0; i < selection.size(); ++i) {
        const auto* node = selection[i].node;
        const QString indent(selection[i].level * 2, u' ');
        QString line = indent + QStringLiteral("- ") + markdownText(qs(node->title).simplified());
        const QString page = pageText(pageOf(node->location), pageLabels);
        if (!page.isEmpty()) line += QStringLiteral(" — p. ") + page;
        else if (const auto uri = bookmarks::uriOf(node->location)) line += QStringLiteral(" — ") + markdownText(qs(*uri));
        out += line + u'\n';
        if (!node->description.empty()) {
            for (const auto& noteLine : qs(node->description).split(u'\n'))
                out += indent + QStringLiteral("  > ") + markdownText(noteLine) + u'\n';
        }
        if (!node->tags.empty()) {
            QStringList tags;
            for (const auto& tag : node->tags) tags << QStringLiteral("`") + qs(tag).replace(u'`', u'\'') + u'`';
            out += indent + QStringLiteral("  ") + tags.join(u' ') + u'\n';
        }
    }
    return out.toUtf8();
}

QByteArray exportCsv(const std::vector<ExportItem>& selection, const QStringList& pageLabels) {
    QString out = QStringLiteral("level,path,title,page,state,notes,tags\r\n");
    std::vector<QString> path; // titles of the open ancestors
    for (std::size_t i = 0; i < selection.size(); ++i) {
        const auto* node = selection[i].node;
        path.resize(static_cast<std::size_t>(selection[i].level));
        QStringList crumbs;
        for (const auto& title : path) crumbs << title;
        const QString title = qs(node->title);
        QStringList tags;
        for (const auto& tag : node->tags) tags << qs(tag);
        out += QString::number(selection[i].level) + u',' + csvCell(crumbs.join(QStringLiteral(" › "))) + u',' + csvCell(title) + u',' +
               csvCell(pageText(pageOf(node->location), pageLabels)) + u',' +
               csvCell(QString::fromLatin1(bookmarks::stateName(node->state).data(),
                                        static_cast<qsizetype>(bookmarks::stateName(node->state).size()))) +
               u',' + csvCell(qs(node->description)) + u',' + csvCell(tags.join(u';')) + QStringLiteral("\r\n");
        path.push_back(title);
    }
    return QByteArray{"\xEF\xBB\xBF"} + out.toUtf8(); // BOM: spreadsheets then read UTF-8
}

QString writeExport(const std::vector<ExportItem>& selection, const QString& format, ExportScope scope,
                    const DocumentHints& hints, const QStringList& pageLabels, const QString& sourcePdf,
                    const QString& target, const std::atomic_bool* cancelled) {
    if (selection.empty()) return QStringLiteral("nothing");
    const auto stopped = [cancelled] { return cancelled != nullptr && cancelled->load(); };
    if (isPdfTarget(target, sourcePdf)) return QStringLiteral("isPdf");
    QByteArray bytes;
    if (format == QStringLiteral("markdown")) bytes = exportMarkdown(selection, hints, pageLabels);
    else if (format == QStringLiteral("csv")) bytes = exportCsv(selection, pageLabels);
    else {
        bytes = exportJson(selection, hints, scope, QCoreApplication::applicationVersion(),
                           QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
        if (bytes.size() > kMaxImportBytes) return QStringLiteral("tooLargeExport");
    }
    return stopped() ? QString{} : writeExportFile(target, sourcePdf, bytes, cancelled);
}

ImportResult importJson(const QByteArray& bytes) {
    ImportResult result;
    const auto fail = [&result](const char* error) {
        result.ok = false;
        result.error = QString::fromLatin1(error);
        result.items.clear();
        return result;
    };
    if (bytes.size() > kMaxImportBytes) return fail("tooLarge");
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) return fail("notJson");
    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("format")).toString() != QString::fromLatin1(kExchangeFormat)) return fail("wrongFormat");
    result.schemaVersion = root.value(QStringLiteral("schemaVersion")).toString();
    static const QRegularExpression version{QStringLiteral("^(\\d+)\\.(\\d+)\\.(\\d+)$")};
    const auto match = version.match(result.schemaVersion);
    if (!match.hasMatch()) return fail("badVersion");
    const int major = match.captured(1).toInt();
    if (major > 1) return fail("newerVersion");
    if (major < 1) return fail("badVersion");
    const QJsonObject hints = root.value(QStringLiteral("document")).toObject();
    result.hints = {hints.value(QStringLiteral("title")).toString(), hints.value(QStringLiteral("fileName")).toString(),
                    hints.value(QStringLiteral("pageCount")).toInt()};
    result.exportedUtc = root.value(QStringLiteral("exporter")).toObject().value(QStringLiteral("exportedUtc")).toString();
    if (!root.value(QStringLiteral("bookmarks")).isArray()) return fail("wrongFormat");

    bool bad = false;
    const char* why = "badItem";
    std::function<void(const QJsonArray&, std::uint32_t)> walk = [&](const QJsonArray& list, std::uint32_t level) {
        if (list.isEmpty()) return;
        if (level >= bookmarks::OverlayLimits::maxDepth) {
            bad = true;
            why = "tooDeep";
            return;
        }
        for (const auto& value : list) {
            if (bad) return;
            if (result.items.size() >= bookmarks::OverlayLimits::maxNodesPerDocument) {
                bad = true;
                why = "tooMany";
                return;
            }
            const QJsonObject item = value.toObject();
            if (!value.isObject() || !item.value(QStringLiteral("title")).isString()) {
                bad = true;
                return;
            }
            ImportedBookmark imported;
            imported.level = level;
            imported.title = utf8(item.value(QStringLiteral("title")).toString());
            if (item.contains(QStringLiteral("location"))) {
                const QJsonValue location = item.value(QStringLiteral("location"));
                if (!location.isString()) {
                    bad = true;
                    return;
                }
                imported.location = utf8(location.toString());
                // A location from a newer Atlas is kept as it is; a broken one refuses the file.
                if (!imported.location.empty() &&
                    bookmarks::decodeLocation(imported.location).status == bookmarks::LocationDecodeStatus::malformed) {
                    bad = true;
                    return;
                }
            }
            if (item.contains(QStringLiteral("notes"))) {
                if (!item.value(QStringLiteral("notes")).isString()) {
                    bad = true;
                    return;
                }
                imported.description = utf8(item.value(QStringLiteral("notes")).toString());
            }
            if (item.contains(QStringLiteral("color"))) {
                static const QRegularExpression color{QStringLiteral("^#([0-9A-Fa-f]{6})$")};
                const auto found = color.match(item.value(QStringLiteral("color")).toString());
                if (!found.hasMatch()) {
                    bad = true;
                    return;
                }
                imported.look.color = found.captured(1).toUInt(nullptr, 16);
            }
            for (const auto& [key, on] : {std::pair{"bold", &imported.look.bold}, std::pair{"italic", &imported.look.italic}}) {
                const QJsonValue given = item.value(QLatin1String(key));
                if (!given.isUndefined() && !given.isBool()) {
                    bad = true;
                    return;
                }
                *on = given.toBool(false);
            }
            if (item.contains(QStringLiteral("tags"))) {
                const QJsonValue tags = item.value(QStringLiteral("tags"));
                if (!tags.isArray()) {
                    bad = true;
                    return;
                }
                for (const auto& tag : tags.toArray()) {
                    if (!tag.isString()) {
                        bad = true;
                        return;
                    }
                    imported.tags.push_back(utf8(tag.toString()));
                }
            }
            BookmarkNode probe; // the overlay's own field rules
            probe.id = "probe";
            probe.documentId = "probe";
            probe.title = imported.title;
            probe.location = imported.location;
            probe.description = imported.description;
            probe.tags = imported.tags;
            if (!bookmarks::validateNode(probe).empty()) {
                bad = true;
                return;
            }
            result.items.push_back(std::move(imported));
            const QJsonValue children = item.value(QStringLiteral("children"));
            if (!children.isUndefined() && !children.isArray()) {
                bad = true;
                return;
            }
            walk(children.toArray(), level + 1);
        }
    };
    walk(root.value(QStringLiteral("bookmarks")).toArray(), 0);
    if (bad) return fail(why);
    result.ok = true;
    return result;
}

namespace {

// Where an ITEM leads, as a location envelope; empty when it leads nowhere Atlas knows.
std::string foxitPlace(const QXmlStreamAttributes& item, const std::vector<annotations::PageFrame>& frames) {
    const QUrl address{item.value(QLatin1String("ACTION")).toString().trimmed(), QUrl::StrictMode};
    if (address.isValid() && (address.scheme() == QLatin1String("https") || address.scheme() == QLatin1String("http") || address.scheme() == QLatin1String("mailto")))
        return bookmarks::encodeUri(utf8(address.toString(QUrl::FullyEncoded)));
    bool numbered = false;
    const int page = item.value(QLatin1String("PAGE")).toInt(&numbered);
    if (!numbered || page < 1 || page > static_cast<int>(frames.size())) return {};
    const annotations::PageFrame& frame = frames[static_cast<std::size_t>(page - 1)];

    std::map<QString, double> sides; // "Left=60.000000;Top=755.840027"
    for (const QString& part : item.value(QLatin1String("VIEWRECT")).toString().split(QLatin1Char(';'))) {
        bool number = false;
        const double value = part.section(QLatin1Char('='), 1).toDouble(&number);
        if (number && std::isfinite(value)) sides[part.section(QLatin1Char('='), 0, 0).trimmed().toLower()] = value;
    }
    const auto side = [&sides](const char* name, double otherwise) {
        const auto found = sides.find(QLatin1String(name));
        return found == sides.end() ? otherwise : found->second;
    };
    const bool hasLeft = sides.contains(QStringLiteral("left"));
    const bool hasTop = sides.contains(QStringLiteral("top"));
    const auto corner = frame.fromPdf(annotations::PdfPoint{side("left", frame.box.x0), side("top", frame.box.y1)});
    const auto inside = [](double value) { return std::clamp(value, 0.0, 1.0); };
    // On a page lying on its side the left of the PDF is the top of what is shown.
    const bool turned = frame.rotate % 180 != 0;

    using Kind = bookmarks::DestinationKind;
    bookmarks::LocationEnvelope envelope;
    bookmarks::PdfDestination& to = envelope.pdf;
    to.pageIndex = static_cast<std::uint32_t>(page - 1);
    const QString kind = item.value(QLatin1String("FITETYPE")).toString().toLower();
    if (kind == QLatin1String("fith") || kind == QLatin1String("fitbh")) to.kind = kind == QLatin1String("fith") ? Kind::fitH : Kind::fitBH;
    else if (kind == QLatin1String("fitv") || kind == QLatin1String("fitbv")) to.kind = kind == QLatin1String("fitv") ? Kind::fitV : Kind::fitBV;
    else if (kind == QLatin1String("fit") || kind == QLatin1String("fitb")) to.kind = kind == QLatin1String("fit") ? Kind::fit : Kind::fitB;
    else if (kind == QLatin1String("fitr") && sides.size() == 4) {
        const auto box = frame.fromPdf(annotations::PdfRect{std::min(side("left", 0), side("right", 0)), std::min(side("top", 0), side("bottom", 0)),
                                                            std::max(side("left", 0), side("right", 0)), std::max(side("top", 0), side("bottom", 0))});
        to.kind = Kind::fitR;
        to.left = inside(box.left);
        to.top = inside(box.top);
        to.right = inside(box.right);
        to.bottom = inside(box.bottom);
    }
    if (to.kind == Kind::xyz) {
        if (turned ? hasTop : hasLeft) to.left = inside(corner.x);
        if (turned ? hasLeft : hasTop) to.top = inside(corner.y);
        bool zoomed = false;
        const double zoom = item.value(QLatin1String("ZOOM")).toDouble(&zoomed);
        if (zoomed && zoom > 0) to.zoom = zoom;
    } else if (to.kind == Kind::fitH || to.kind == Kind::fitBH) to.top = inside(corner.y);
    else if (to.kind == Kind::fitV || to.kind == Kind::fitBV) to.left = inside(corner.x);
    if (!bookmarks::validate(to).empty()) {
        const auto pageIndex = to.pageIndex;
        to = {};
        to.pageIndex = pageIndex;
        to.kind = Kind::fit;
    }
    return bookmarks::encodeLocation(envelope);
}

} // namespace

bool isFoxitBookmarks(const QByteArray& start) {
    QXmlStreamReader xml{start};
    return xml.readNextStartElement() && xml.name() == QLatin1String("BOOKMARKS");
}

ImportResult importFoxit(const QByteArray& bytes, const std::vector<annotations::PageFrame>& frames) {
    ImportResult result;
    const auto fail = [&result](const char* error) {
        result.error = QString::fromLatin1(error);
        result.items.clear();
        return result;
    };
    if (bytes.size() > kMaxImportBytes) return fail("tooLarge");
    QXmlStreamReader xml{bytes};
    std::uint32_t level = 0; // of the next ITEM
    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        if (token == QXmlStreamReader::DTD) return fail("badItem"); // Foxit writes none
        if (xml.name() != QLatin1String("ITEM")) continue;
        if (token == QXmlStreamReader::EndElement) --level;
        if (token != QXmlStreamReader::StartElement) continue;
        if (level >= bookmarks::OverlayLimits::maxDepth) return fail("tooDeep");
        if (result.items.size() >= bookmarks::OverlayLimits::maxNodesPerDocument) return fail("tooMany");
        const QXmlStreamAttributes item = xml.attributes();
        ImportedBookmark imported;
        imported.level = level++;
        imported.title = utf8(item.value(QLatin1String("NAME")).toString());
        imported.location = foxitPlace(item, frames);
        const QStringList color = item.value(QLatin1String("COLOR")).toString().split(QLatin1Char(','));
        if (color.size() == 3)
            for (const QString& part : color) imported.look.color = (imported.look.color << 8U) | static_cast<std::uint32_t>(std::clamp(part.toInt(), 0, 255));
        const QStringList style = item.value(QLatin1String("STYLE")).toString().split(QLatin1Char(','));
        imported.look.bold = style.contains(QLatin1String("bold"));
        imported.look.italic = style.contains(QLatin1String("italic"));
        BookmarkNode probe; // the overlay's own field rules
        probe.id = "probe";
        probe.documentId = "probe";
        probe.title = imported.title;
        probe.location = imported.location;
        if (!bookmarks::validateNode(probe).empty()) return fail("badItem");
        result.items.push_back(std::move(imported));
    }
    if (xml.hasError()) return fail("badItem");
    result.ok = true;
    return result;
}

} // namespace atlas::app
