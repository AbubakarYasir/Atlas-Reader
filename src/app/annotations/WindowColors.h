#pragma once

#include <QColor>
#include <QImage>
#include <QObject>
#include <QQuickWindow>

namespace atlas::app {

// What a window shows, for taking a colour from it. A picture made once, so that moving
// over it costs nothing.
class WindowColors : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    Q_INVOKABLE bool take(QQuickWindow* window);
    Q_INVOKABLE QColor at(qreal x, qreal y) const; // of the window; transparent outside it

private:
    QImage picture_;
};

} // namespace atlas::app
