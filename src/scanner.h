#pragma once

#include <QObject>

class Scanner : public QObject {
    Q_OBJECT
    // False on laptops: they have nothing to scan with.
    Q_PROPERTY(bool available READ available CONSTANT)

public:
    explicit Scanner(QObject *parent = nullptr);

    bool available() const;
    // scanned() or failed() follows; closing the scanner without a code
    // sends nothing.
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
