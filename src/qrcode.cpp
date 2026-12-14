#include "qrcode.h"

#include <QPainter>
#include <optional>

#include "third_party/qrcodegen.hpp"

static constexpr int QuietZone = 4;

QrCode::QrCode(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAntialiasing(false);
}

QList<QBitArray> QrCode::modules(const QString &text) {
    if (text.isEmpty())
        return {};
    const QByteArray utf8 = text.toUtf8();
    std::optional<qrcodegen::QrCode> encoded;
    try {
        encoded = qrcodegen::QrCode::encodeText(utf8.constData(), qrcodegen::QrCode::Ecc::MEDIUM);
    } catch (const qrcodegen::data_too_long &) {
        return {};
    }
    const qrcodegen::QrCode &code = *encoded;
    const int size = code.getSize();
    QList<QBitArray> rows;
    rows.reserve(size);
    for (int y = 0; y < size; ++y) {
        QBitArray row(size);
        for (int x = 0; x < size; ++x)
            row.setBit(x, code.getModule(x, y));
        rows << row;
    }
    return rows;
}

void QrCode::setText(const QString &text) {
    if (text == m_text)
        return;
    m_text = text;
    m_modules = modules(text);
    emit textChanged();
    update();
}

void QrCode::setColor(const QColor &color) {
    if (color == m_color)
        return;
    m_color = color;
    emit colorChanged();
    update();
}

void QrCode::setBackground(const QColor &color) {
    if (color == m_background)
        return;
    m_background = color;
    emit colorChanged();
    update();
}

void QrCode::paint(QPainter *painter) {
    const qreal side = qMin(width(), height());
    const QRectF square((width() - side) / 2, (height() - side) / 2, side, side);
    painter->fillRect(square, m_background);
    const int size = m_modules.size();
    if (size == 0)
        return;
    const int cells = size + 2 * QuietZone;
    const qreal cell = qMax<qreal>(1, std::floor(side / cells));
    const qreal origin = (side - cell * size) / 2;
    painter->setPen(Qt::NoPen);
    painter->setBrush(m_color);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
            if (m_modules[y].testBit(x))
                painter->drawRect(QRectF(square.x() + origin + x * cell, square.y() + origin + y * cell, cell, cell));
}
