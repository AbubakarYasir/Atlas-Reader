#include "app/annotations/WindowColors.h"

#include <cmath>

namespace atlas::app {

bool WindowColors::take(QQuickWindow* window) {
    picture_ = window != nullptr ? window->grabWindow() : QImage{};
    return !picture_.isNull();
}

QColor WindowColors::at(qreal x, qreal y) const {
    const qreal pixels = picture_.devicePixelRatio();
    const QPoint at{static_cast<int>(std::floor(x * pixels)), static_cast<int>(std::floor(y * pixels))};
    if (!picture_.rect().contains(at)) return Qt::transparent;
    QColor color = picture_.pixelColor(at);
    color.setAlpha(255);
    return color;
}

} // namespace atlas::app
