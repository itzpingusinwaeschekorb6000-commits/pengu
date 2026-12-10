#pragma once

#include <QObject>

// Scans a QR code with the phone's camera. On Android this opens Google's
// code scanner (Play services), which brings its own camera screen, so
// Pengu needs no camera permission; see android/src/app/pengu/island/
// Scanner.java. Laptops have nothing to scan with: available is false.
class Scanner : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)

public:
    explicit Scanner(QObject *parent = nullptr);
    ~Scanner() override;

    bool available() const;
    // Opens the scanner; scanned() or failed() follows. Closing the
    // scanner without a code sends nothing.
    Q_INVOKABLE void scan();
    // Asks Play services to fetch the scanner now, so the first scan works
    // (Pengu isn't installed from the Play Store, which would do it). Once
    // per run; does nothing on laptops.
    Q_INVOKABLE void prepare();

signals:
    void scanned(const QString &text);
    // The scanner could not start, e.g. while Play services downloads it.
    void failed();
};
