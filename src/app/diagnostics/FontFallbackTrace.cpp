#include "app/diagnostics/FontFallbackTrace.h"

#include <QFont>
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickWindow>
#include <QString>
#include <QVariant>
#include <QWindow>

#include <atomic>
#include <cstdio>

namespace atlas::diagnostics {
namespace {

QtMessageHandler previousHandler = nullptr;
std::atomic<int> tracesLeft{2};

QByteArray escaped(const QString& text) {
    QByteArray out;
    for (const QChar c : text) {
        const char16_t unit = c.unicode();
        if (unit >= 0x20 && unit < 0x7F) {
            out += static_cast<char>(unit);
        } else {
            out += QStringLiteral("\\u%1").arg(static_cast<uint>(unit), 4, 16, QLatin1Char('0')).toLatin1();
        }
    }
    return out;
}

QByteArray itemPath(const QQuickItem* item) {
    QByteArray path;
    int depth = 0;
    for (const QQuickItem* at = item; at && depth < 6; at = at->parentItem(), ++depth) {
        QByteArray name = at->metaObject()->className();
        if (!at->objectName().isEmpty()) name += '#' + at->objectName().toUtf8();
        path = path.isEmpty() ? name : name + '/' + path;
    }
    return path;
}

void listItems(const QQuickItem* item, bool parentVisible) {
    if (!item) return;
    const bool visible = parentVisible && item->isVisible();
    const QVariant text = item->property("text");
    if (text.typeId() == QMetaType::QString) {
        const QString value = text.toString();
        bool wide = false;
        for (const QChar c : value) {
            if (c.unicode() > 0x7E) {
                wide = true;
                break;
            }
        }
        if (wide) {
            const QFont font = item->property("font").value<QFont>();
            std::fprintf(stderr, "ATLAS_FONT_TRACE item visible=%d family=\"%s\" path=%s text=\"%s\"\n", visible ? 1 : 0,
                         font.family().toUtf8().constData(), itemPath(item).constData(), escaped(value.left(120)).constData());
        }
    }
    for (const QQuickItem* child : item->childItems()) listItems(child, visible);
}

void handler(QtMsgType type, const QMessageLogContext& context, const QString& message) {
    if (previousHandler) previousHandler(type, context, message);
    if (!message.contains(QLatin1String("fallbacksForFamily")) || tracesLeft.fetch_sub(1) <= 0) return;
    std::fprintf(stderr, "ATLAS_FONT_TRACE lookup %s\n", escaped(message.left(160)).constData());
    for (QWindow* window : QGuiApplication::topLevelWindows()) {
        if (auto* quick = qobject_cast<QQuickWindow*>(window)) {
            const QQuickItem* root = quick->contentItem();
            while (root && root->parentItem()) root = root->parentItem();
            listItems(root, true);
        }
    }
    std::fflush(stderr);
}

} // namespace

void installFontFallbackTrace() {
    if (qEnvironmentVariable("ATLAS_FONT_TRACE") != QLatin1String("1")) return;
    previousHandler = qInstallMessageHandler(handler);
}

} // namespace atlas::diagnostics
