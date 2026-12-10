#pragma once

#include <QBitArray>
#include <QColor>
#include <QList>
#include <QQuickPaintedItem>

// Draws a QR code for its text: dark squares on a light background with the
// quiet border scanners need. "My QR code" shows the account's friend link.
class QrCode : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY textChanged)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY colorChanged)
    Q_PROPERTY(QColor background READ background WRITE setBackground NOTIFY colorChanged)

public:
    explicit QrCode(QQuickItem *parent = nullptr);

    // The code's squares, row by row (true = dark); empty for empty text.
    static QList<QBitArray> modules(const QString &text);

    QString text() const { return m_text; }
    QColor color() const { return m_color; }
    QColor background() const { return m_background; }
    void setText(const QString &text);
    void setColor(const QColor &color);
    void setBackground(const QColor &color);

    void paint(QPainter *painter) override;

signals:
    void textChanged();
    void colorChanged();

private:
    QString m_text;
    QList<QBitArray> m_modules;
    QColor m_color = QColor("#1d1b1a");
    QColor m_background = Qt::white;
};
