#pragma once

#include <QImage>
#include <QQuickPaintedItem>

class VideoItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QImage frame READ frame WRITE setFrame NOTIFY frameChanged)
    Q_PROPERTY(QRectF contentRect READ contentRect NOTIFY contentRectChanged)

public:
    explicit VideoItem(QQuickItem *parent = nullptr);

    QImage frame() const { return m_frame; }
    void setFrame(const QImage &frame);
    QRectF contentRect() const { return m_contentRect; }

    void paint(QPainter *painter) override;

signals:
    void frameChanged();
    void contentRectChanged();

protected:
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

private:
    void updateContentRect();

    QImage m_frame;
    QRectF m_contentRect;
};

