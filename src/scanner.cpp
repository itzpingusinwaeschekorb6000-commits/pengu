#include "scanner.h"

#ifdef Q_OS_ANDROID
#include <QCoreApplication>
#include <QJniEnvironment>
#include <QJniObject>
#include <QPointer>

namespace {
constexpr const char *JavaScanner = "app/pengu/island/Scanner";

// The one scanner the app has; Java's answers go to it.
QPointer<Scanner> current;

// Java calls these on Android's main thread: hand the result over to Qt's.
void JNICALL onScanned(JNIEnv *, jclass, jstring text) {
    const QString value = QJniObject(text).toString();
    QMetaObject::invokeMethod(qApp, [value] {
        if (current)
            emit current->scanned(value);
    }, Qt::QueuedConnection);
}

void JNICALL onFailed(JNIEnv *, jclass) {
    QMetaObject::invokeMethod(qApp, [] {
        if (current)
            emit current->failed();
    }, Qt::QueuedConnection);
}
}
#endif

Scanner::Scanner(QObject *parent) : QObject(parent) {
#ifdef Q_OS_ANDROID
    current = this;
    static bool registered = false;
    if (!registered) {
        const JNINativeMethod methods[] = {
            {"onScanned", "(Ljava/lang/String;)V", reinterpret_cast<void *>(onScanned)},
            {"onFailed", "()V", reinterpret_cast<void *>(onFailed)},
        };
        QJniEnvironment env;
        registered = env.registerNativeMethods(JavaScanner, methods, 2);
    }
#endif
}

Scanner::~Scanner() = default;

bool Scanner::available() const {
#ifdef Q_OS_ANDROID
    return true;
#else
    return false;
#endif
}

void Scanner::prepare() {
#ifdef Q_OS_ANDROID
    static bool prepared = false;
    if (prepared)
        return;
    prepared = true;
    QJniObject::callStaticMethod<void>(JavaScanner, "prepare", "(Landroid/content/Context;)V",
                                       QNativeInterface::QAndroidApplication::context().object());
#endif
}

void Scanner::scan() {
#ifdef Q_OS_ANDROID
    QJniObject::callStaticMethod<void>(JavaScanner, "scan", "(Landroid/content/Context;)V",
                                       QNativeInterface::QAndroidApplication::context().object());
#endif
}
