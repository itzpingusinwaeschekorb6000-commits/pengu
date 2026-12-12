// pengu — a habit tracker where every finished habit earns sardines for an
// African penguin and its island.

#include <QGuiApplication>
#include <QIcon>
#include <QQuickStyle>
#include <QSurfaceFormat>
#include <tuple>

#include "app.h"

int main(int argc, char *argv[]) {
    // The island ground is drawn as GPU triangles; multisampling smooths
    // their diagonal edges.
    QSurfaceFormat format = QSurfaceFormat::defaultFormat();
    format.setSamples(4);
    QSurfaceFormat::setDefaultFormat(format);

    QGuiApplication app(argc, argv);
    app.setApplicationName("pengu");
    app.setApplicationVersion(PENGU_VERSION);

    // Matches the window to pengu.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon.
    app.setDesktopFileName("pengu");
    app.setWindowIcon(QIcon::fromTheme("pengu", QIcon(":/sprites/penguin_head.svg")));

    QQuickStyle::setStyle("Material");

    App::Setup setup;
    // A save path argument makes it easy to try things on a scratch island.
    if (app.arguments().size() > 1)
        setup.savePath = app.arguments().at(1);
    // Online account and friends; switched off while src/data/server.json
    // has no server in it.
    std::tie(setup.serverUrl, setup.serverKey) = Account::readServer();
    App pengu(setup);
    if (!pengu.show())
        return 1;

    const int code = app.exec();
    pengu.game().save();
    return code;
}
