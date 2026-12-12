#include "app.h"

#include <QCoreApplication>
#include <QQmlContext>
#include <QUrl>

#include "qrcode.h"
#include "tilemap.h"

App::App(const Setup &setup)
    : m_theme(setup.themeDirectory),
      m_game(setup.savePath),
      m_updater(nullptr, setup.updateRepo),
      m_account(setup.accountStore.isEmpty() ? Account::storePathFor(m_game.savePath()) : setup.accountStore,
                setup.serverUrl, setup.serverKey, setup.friendRepo) {
    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    QCoreApplication::installTranslator(&m_translator);
    QObject::connect(&m_translator, &Translator::changed, &m_engine, &QQmlEngine::retranslate);
    Catalog *catalog = m_game.catalog();
    catalog->setLanguage(m_translator.language());
    QObject::connect(&m_translator, &Translator::changed, catalog,
                     [this, catalog] { catalog->setLanguage(m_translator.language()); });
    // Reminders handed to Android carry their texts: plan them again in the
    // new language.
    QObject::connect(&m_translator, &Translator::changed, m_game.reminders(), &Reminders::replan);
    m_game.load();

    qmlRegisterType<TileMap>("Pengu", 1, 0, "TileMap");
    qmlRegisterType<QrCode>("Pengu", 1, 0, "QrCode");
    qmlRegisterUncreatableType<Island>("Pengu", 1, 0, "Island", "Provided by the game");
    qmlRegisterUncreatableType<Account>("Pengu", 1, 0, "Account", "Provided by the app");

    auto *context = m_engine.rootContext();
    context->setContextProperty("translator", &m_translator);
    context->setContextProperty("theme", &m_theme);
    context->setContextProperty("game", &m_game);
    context->setContextProperty("catalog", catalog);
    context->setContextProperty("profile", m_game.profile());
    context->setContextProperty("habits", m_game.habits());
    context->setContextProperty("island", m_game.island());
    context->setContextProperty("reminders", m_game.reminders());
    context->setContextProperty("updater", &m_updater);
    context->setContextProperty("account", &m_account);
    context->setContextProperty("scanner", &m_scanner);
}

bool App::show() {
    m_engine.load(QUrl("qrc:/qml/Main.qml"));
    return !m_engine.rootObjects().isEmpty();
}
