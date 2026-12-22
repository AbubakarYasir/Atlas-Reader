#pragma once

#include <QQuickPaintedItem>
#include <QVariantMap>

namespace atlas::app {

// A comment of one tool with a given look, painted by the same code as on the page.
// For the Format panel and the lists of line ends and patterns.
class AnnotationSample : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QString tool MEMBER tool_ NOTIFY sampleChanged)      // its name in the settings
    Q_PROPERTY(QVariantMap look MEMBER look_ NOTIFY sampleChanged)  // keys of AnnotationStyle.h
    Q_PROPERTY(QString words MEMBER words_ NOTIFY sampleChanged)    // under a mark, or typed
    Q_PROPERTY(qreal inset MEMBER inset_ NOTIFY sampleChanged)      // free room at the edges
    Q_PROPERTY(qreal zoom MEMBER zoom_ NOTIFY sampleChanged)        // 1: as at 100 %

public:
    explicit AnnotationSample(QQuickItem* parent = nullptr);
    void paint(QPainter* painter) override;

signals:
    void sampleChanged();

private:
    QString tool_;
    QVariantMap look_;
    QString words_;
    qreal inset_{8};
    qreal zoom_{1};
};

} // namespace atlas::app
