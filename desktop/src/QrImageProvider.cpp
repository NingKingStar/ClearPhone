#include "QrImageProvider.h"

#include <QPainter>
#include <QUrl>

#include "qrcodegen.hpp"

QrImageProvider::QrImageProvider()
    : QQuickImageProvider(QQuickImageProvider::Image)
{
}

QImage QrImageProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize)
{
    const QString text = QUrl::fromPercentEncoding(id.section(QLatin1Char('/'), 0, 0).toUtf8());
    if (text.isEmpty()) {
        if (size)
            *size = QSize();
        return {};
    }
    try {
        const qrcodegen::QrCode code = qrcodegen::QrCode::encodeText(
            text.toUtf8().constData(), qrcodegen::QrCode::Ecc::MEDIUM);
        const int quiet = 4;
        const int modules = code.getSize() + quiet * 2;
        const int target = requestedSize.isValid() ? qBound(120, qMin(requestedSize.width(), requestedSize.height()), 640)
                                                   : 240;
        const int scale = qMax(2, target / modules);
        const int imageSize = modules * scale;
        QImage image(imageSize, imageSize, QImage::Format_RGB32);
        image.fill(Qt::white);
        QPainter painter(&image);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(QStringLiteral("#17232d")));
        for (int y = 0; y < code.getSize(); ++y) {
            for (int x = 0; x < code.getSize(); ++x) {
                if (code.getModule(x, y))
                    painter.drawRect((x + quiet) * scale, (y + quiet) * scale, scale, scale);
            }
        }
        if (size)
            *size = image.size();
        return image;
    } catch (...) {
        if (size)
            *size = QSize();
        return {};
    }
}

