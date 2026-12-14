// Offscreen screenshot harness: loads the real QML against a scratch save,
// runs steps on the window and saves what the user would see.
// Usage: shot <save.json> <out.png> [width height] [step]...
// Steps: tap:<text>[@n], type:<text>, key:<key>, tile:<x>,<y>, dragtile:<x1>,<y1>,<x2>,<y2>,
// click:<x>,<y>, rclick:<x>,<y>, drag:<x1>,<y1>,<x2>,<y2>, wait:<ms>,
// png:<file>; anything else is JavaScript.

#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QJSValue>
#include <QJsonArray>
#include <QKeyEvent>
#include <QKeySequence>
#include <QTimer>
#include <QMouseEvent>
#include <QPointingDevice>
#include <QTemporaryDir>

#include "app.h"
#include "fakeserver.h"

static void pump(int ms);

static void mouse(QQuickWindow *w, QEvent::Type type, QPointF pos, Qt::MouseButton button, Qt::MouseButtons buttons) {
    QMouseEvent event(type, pos, w->mapToGlobal(pos), button, buttons, Qt::NoModifier);
    QGuiApplication::sendEvent(w, &event);
}

// Presses at a, moves in small steps to b, releases there.
static void drag(QQuickWindow *w, QPointF a, QPointF b, Qt::MouseButton button = Qt::LeftButton) {
    mouse(w, QEvent::MouseButtonPress, a, button, button);
    pump(30);
    for (int i = 1; i <= 12; ++i) {
        mouse(w, QEvent::MouseMove, a + (b - a) * (i / 12.0), Qt::NoButton, button);
        pump(15);
    }
    mouse(w, QEvent::MouseButtonRelease, b, button, Qt::NoButton);
    pump(50);
}

static void previewAccount(const QStringList &spec, const QString &store, FakeServer &server) {
    const QString state = spec.value(0), username = spec.value(1);
    QJsonArray friends;
    for (const QString &name : spec.value(2).split(',', Qt::SkipEmptyParts))
        friends << QJsonObject{{"id", name}, {"username", name}};
    QJsonObject session{{"pendingEmail", "lena@example.com"}, {"codeSent", state == "codeSent"}};
    if (state == "signedIn")
        session = {{"userId", "preview"}, {"email", "lena@example.com"}, {"username", username},
                   {"usernameKnown", true}, {"accessToken", "preview"}, {"refreshToken", "preview"},
                   {"expiresAt", QDateTime::currentDateTimeUtc().addDays(1).toString(Qt::ISODate)},
                   {"friends", friends}};
    if (state != "signedOut") {
        QFile file(store);
        if (file.open(QIODevice::WriteOnly))
            file.write(QJsonDocument(session).toJson());
    }
    server.handler = [username, friends](const FakeServer::Request &r) -> FakeServer::Reply {
        QJsonValue answer = QJsonObject{};
        if (r.path == "/rest/v1/rpc/me")
            answer = QJsonObject{{"id", "preview"}, {"username", username}};
        else if (r.path == "/rest/v1/rpc/list_friends")
            answer = friends;
        else if (r.path == "/rest/v1/rpc/create_friend_code")
            answer = QJsonObject{{"code", "0123456789abcdef0123456789abcdef"},
                                 {"expires_at", QDateTime::currentDateTimeUtc().addSecs(600).toString(Qt::ISODateWithMs)},
                                 {"expires_in", 600}};
        const QJsonDocument body = answer.isArray() ? QJsonDocument(answer.toArray()) : QJsonDocument(answer.toObject());
        return {200, body.toJson(QJsonDocument::Compact)};
    };
}

static void key(QQuickWindow *w, const QString &name) {
    const QKeyCombination combination = QKeySequence::fromString(name)[0];
    const QString text = name == "Space" ? " " : name.size() == 1 ? name.toLower() : QString();
    for (const QEvent::Type type : {QEvent::KeyPress, QEvent::KeyRelease}) {
        QKeyEvent event(type, combination.key(), combination.keyboardModifiers(), text);
        QGuiApplication::sendEvent(w, &event);
    }
}

static void type(QQuickWindow *w, const QString &text) {
    for (const QChar c : text)
        for (const QEvent::Type type : {QEvent::KeyPress, QEvent::KeyRelease}) {
            QKeyEvent event(type, Qt::Key_unknown, Qt::NoModifier, QString(c));
            QGuiApplication::sendEvent(w, &event);
        }
}

static qreal shownOpacity(const QQuickItem *item) {
    qreal opacity = 1;
    for (; item; item = item->parentItem())
        opacity *= item->opacity();
    return opacity;
}

// Visible items whose text (or a text field's placeholder) is exactly `text`,
// as window points, in the order
// of the item tree (popups come last).
static QList<QPointF> textAt(QQuickWindow *w, const QString &text) {
    QList<QPointF> found;
    const QRectF window(QPointF(0, 0), w->size());
    std::function<void(QQuickItem *)> visit = [&](QQuickItem *item) {
        if (!item->isVisible() || shownOpacity(item) < 0.05)
            return;
        if (item->property("text").toString() == text || item->property("placeholderText").toString() == text) {
            const QPointF centre = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
            const bool seen = std::any_of(found.cbegin(), found.cend(), [&](const QPointF &p) {
                return (p - centre).manhattanLength() < 2;
            });
            if (window.contains(centre) && !seen)
                found << centre;
        }
        for (QQuickItem *child : item->childItems())
            visit(child);
    };
    QQuickItem *root = w->contentItem();
    visit(root->parentItem() ? root->parentItem() : root);
    return found;
}

// The centre of island tile x,y in window points; null when it isn't on screen.
static std::optional<QPointF> tileAt(QQuickWindow *w, QQuickItem *view, int x, int y) {
    QPointF sum;
    int hits = 0;
    for (qreal py = 0; py < view->height(); py += 4)
        for (qreal px = 0; px < view->width(); px += 4) {
            QVariant tile;
            QMetaObject::invokeMethod(view, "tileAtView", Q_RETURN_ARG(QVariant, tile), Q_ARG(QVariant, px),
                                      Q_ARG(QVariant, py));
            const QPointF t = tile.toPointF();
            if (int(t.x()) == x && int(t.y()) == y) {
                sum += view->mapToScene(QPointF(px, py));
                ++hits;
            }
        }
    if (!hits)
        return std::nullopt;
    const QPointF centre = sum / hits;
    if (!QRectF(QPointF(0, 0), w->size()).contains(centre))
        return std::nullopt;
    return centre;
}

static void pump(int ms) {
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
}

int main(int argc, char *argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    const QStringList args = app.arguments();
    if (args.size() < 3)
        return 2;
    QQuickStyle::setStyle("Material");
    App::Setup setup;
    setup.savePath = args.at(1);
    setup.themeDirectory = qEnvironmentVariable("PENGU_THEME_DIR", "/nonexistent");
    // Not configured, so it never goes online; steps can still set its state.
    setup.updateRepo.clear();
    setup.friendRepo = "test/pengu";
    FakeServer server;
    QTemporaryDir accountDir;
    if (const QStringList spec = qEnvironmentVariable("PENGU_ACCOUNT_PREVIEW").split(':'); !spec.value(0).isEmpty()) {
        setup.serverUrl = server.url();
        setup.serverKey = "preview";
        setup.accountStore = accountDir.filePath("account.json");
        previewAccount(spec, setup.accountStore, server);
    }
    App pengu(setup);
    Game &game = pengu.game();
    QQmlApplicationEngine &engine = pengu.engine();
    // PENGU_UPDATE_PREVIEW=available:0.2.99[:0.4] shows the update banner.
    if (const QStringList p = qEnvironmentVariable("PENGU_UPDATE_PREVIEW").split(':'); p.size() >= 2)
        pengu.updater().preview(p.at(0), p.at(1), p.value(2).toDouble());
    if (!pengu.show())
        return 1;
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    const QList<QPair<const char *, QObject *>> globals{
        {"window", window},          {"habits", game.habits()},         {"island", game.island()},
        {"profile", game.profile()}, {"account", &pengu.account()},     {"root", window->contentItem()}};
    QJSValue global = engine.globalObject();
    for (const auto &[name, object] : globals) {
        QQmlEngine::setObjectOwnership(object, QQmlEngine::CppOwnership);
        global.setProperty(name, engine.newQObject(object));
    }
    int i = 3;
    if (args.size() > 4 && args.at(3).toInt() > 0) {
        window->resize(args.at(3).toInt(), args.at(4).toInt());
        i = 5;
    }
    pump(1200);
    for (; i < args.size(); ++i) {
        const QString step = args.at(i);
        if (step.startsWith("wait:")) {
            pump(step.mid(5).toInt());
        } else if (step.startsWith("click:") || step.startsWith("rclick:")) {
            const QStringList n = step.section(':', 1).split(',');
            const QPointF at(n.value(0).toDouble(), n.value(1).toDouble());
            drag(window, at, at, step.startsWith("r") ? Qt::RightButton : Qt::LeftButton);
            pump(250);
        } else if (step.startsWith("drag:")) {
            const QStringList n = step.mid(5).split(',');
            drag(window, QPointF(n.value(0).toDouble(), n.value(1).toDouble()),
                 QPointF(n.value(2).toDouble(), n.value(3).toDouble()));
            pump(300);
        } else if (step.startsWith("tap:")) {
            QString text = step.mid(4);
            int pick = 0;
            if (const qsizetype at = text.lastIndexOf('@'); at > 0 && text.mid(at + 1).toInt() > 0) {
                pick = text.mid(at + 1).toInt();
                text.truncate(at);
            }
            const QList<QPointF> found = textAt(window, text);
            if (found.size() > 1) {
                QStringList where;
                for (qsizetype n = 0; n < found.size(); ++n)
                    where << QString("@%1 at %2,%3").arg(n).arg(found[n].x()).arg(found[n].y());
                qWarning("several visible \"%s\": %s; tapping @%d", qPrintable(text), qPrintable(where.join(", ")), pick);
            }
            if (pick >= found.size()) {
                qWarning("no visible text \"%s\"%s", qPrintable(text), pick ? qPrintable(QString(" @%1").arg(pick)) : "");
                continue;
            }
            drag(window, found[pick], found[pick]);
            pump(300);
        } else if (step.startsWith("type:")) {
            type(window, step.mid(5));
            pump(300);
        } else if (step.startsWith("key:")) {
            key(window, step.mid(4));
            pump(300);
        } else if (step.startsWith("tile:") || step.startsWith("dragtile:")) {
            auto *view = qobject_cast<QQuickItem *>(engine.evaluate("window.pages.island").toQObject());
            const QStringList n = step.section(':', 1).split(',');
            std::optional<QPointF> from = tileAt(window, view, n.value(0).toInt(), n.value(1).toInt());
            std::optional<QPointF> to = n.size() >= 4 ? tileAt(window, view, n.value(2).toInt(), n.value(3).toInt()) : from;
            if (!from || !to) {
                qWarning("no visible tile for %s", qPrintable(step));
                continue;
            }
            drag(window, *from, *to);
            pump(300);
        } else if (step.startsWith("png:")) {
            window->grabWindow().save(step.mid(4));
        } else {
            const QJSValue result = engine.evaluate(step);
            if (result.isError())
                qWarning("step failed: %s: %s", qPrintable(step), qPrintable(result.toString()));
            pump(300);
        }
    }
    pump(400);
    window->grabWindow().save(args.at(2));
    game.save();
    return 0;
}
