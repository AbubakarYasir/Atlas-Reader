#include "app/reader/OutlineObjects.h"

#include "app/document/QpdfJson.h"
#include "app/document/ReadingCopy.h"

#include <QJsonDocument>

#include <algorithm>

namespace atlas::app {
namespace {

constexpr qsizetype longList = 64 * 1024;
constexpr qsizetype mostLong = 64 * 1024 * 1024; // of all long lists together

} // namespace

void OutlineObjects::add(const QByteArray& piece) {
    pending_ += piece;
    qsizetype start = 0;
    for (qsizetype end; (end = pending_.indexOf('\n', start)) >= 0; start = end + 1)
        line(QByteArrayView{pending_}.sliced(start, end + 1 - start));
    pending_.remove(0, start);
}

QJsonObject OutlineObjects::rest() const { return QJsonDocument::fromJson(qpdfjson::validUtf8(rest_ + pending_)).object(); }

QJsonObject OutlineObjects::objects() const {
    QByteArray all = kept_;
    if (!long_.isEmpty()) {
        QSet<QByteArray> named;
        for (const QByteArrayView key : {QByteArrayView{"/Kids\": \""}, QByteArrayView{"/Annots\": \""}, QByteArrayView{"/Names\": \""}}) {
            for (qsizetype at = kept_.indexOf(key); at >= 0; at = kept_.indexOf(key, at)) {
                at += key.size();
                named.insert(kept_.sliced(at, kept_.indexOf('"', at) - at));
            }
        }
        for (const auto& [ref, object] : long_) {
            if (!named.contains(ref)) continue;
            if (!all.isEmpty()) all += ',';
            all += object;
        }
    }
    return QJsonDocument::fromJson("{" + all + "}").object();
}

void OutlineObjects::line(QByteArrayView text) {
    if (entry_.isEmpty()) {
        if (text.startsWith("      \"obj:") || text.startsWith("      \"trailer\"")) entry_ = text.toByteArray();
        else rest_ += text;
        return;
    }
    entry_ += text;
    if (const QByteArray map = letterMapOn(text); !map.isEmpty()) maps_.insert(QString::fromLatin1(map));
    if (!text.startsWith("      }")) return;
    static constexpr const char* wanted[] = {"/Parent\"", "/Kids\"", "/First\"", "/Next\"", "/Title\"", "/Pages\"",
                                             "/S\": \"/", "/F\"", "/UF\"", "\"trailer\"", "\"/Link\"", "/Names\"",
                                             "/D\"", "/XYZ\"", "/Fit"};
    // A list of links stands by itself; the numbers of a font's list do not name other objects.
    const bool list = entry_.contains("\"value\": [") && entry_.contains(" R\"");
    // Three numbers can be the color of a bookmark.
    const bool color = entry_.size() < 200 && entry_.contains("\"value\": [") && entry_.count(',') == 2;
    if ((list || color || std::ranges::any_of(wanted, [this](const char* key) { return entry_.contains(key); })) &&
        !entry_.contains("\"/StructElem\"")) {
        entry_.truncate(entry_.lastIndexOf('}') + 1);
        if (list && entry_.size() > longList) {
            constexpr qsizetype number = 11; // after `      "obj:`
            if (longSize_ + entry_.size() <= mostLong) {
                longSize_ += entry_.size();
                long_.append({entry_.sliced(number, entry_.indexOf('"', number) - number), entry_});
            }
        } else {
            if (!kept_.isEmpty()) kept_ += ',';
            kept_ += entry_;
        }
    }
    entry_.clear();
}

} // namespace atlas::app
