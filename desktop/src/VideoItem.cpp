#include "VideoItem.h"

#include <QPainter>

VideoItem::VideoItem(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    setRenderTarget(QQuickPaintedItem::FramebufferObject);
    setOpaquePainting(true);
    setAntialiasing(false);
    setPerformanceHint(QQuickPaintedItem::FastFBOResizing, true);
}

void VideoItem::setFrame(const QImage &frame)
{
    if (frame.cacheKey() == m_frame.cacheKey() && frame.constBits() == m_frame.constBits())
        return;
    const bool resized = frame.size() != m_frame.size();
    m_frame = frame;
    if (resized)
        emit frameSizeChanged();
    updateContentRect();
    update();
    emit frameChanged();
}

void VideoItem::updateContentRect()
{
    QRectF next;
    if (!m_frame.isNull() && width() > 0 && height() > 0) {
        const qreal imageRatio = qreal(m_frame.width()) / qreal(m_frame.height());
        const qreal itemRatio = width() / height();
        if (imageRatio > itemRatio) {
            const qreal fittedHeight = width() / imageRatio;
            next = QRectF(0, (height() - fittedHeight) / 2, width(), fittedHeight);
        } else {
            const qreal fittedWidth = height() * imageRatio;
            next = QRectF((width() - fittedWidth) / 2, 0, fittedWidth, height());
        }
    }
    // A fractional logical pixel left after rounding is part of the picture.
    if (!next.isEmpty() && width() - next.width() <= 1 && height() - next.height() <= 1)
        next = boundingRect();
    if (next != m_contentRect) {
        m_contentRect = next;
        emit contentRectChanged();
    }
}

void VideoItem::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    updateContentRect();
}

void VideoItem::paint(QPainter *painter)
{
    painter->fillRect(boundingRect(), QColor(QStringLiteral("#0A0B0E")));
    if (!m_frame.isNull() && !m_contentRect.isEmpty()) {
        painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter->drawImage(m_contentRect, m_frame);
    }
}

