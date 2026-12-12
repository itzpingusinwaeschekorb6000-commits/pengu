#pragma once

#include <QQmlApplicationEngine>

#include "account.h"
#include "game.h"
#include "scanner.h"
#include "theme.h"
#include "translator.h"
#include "updater.h"

// Everything the QML sees, built and wired together in one place: Pengu and
// the screenshot harness both start from here, so they show the same app and
// a new part is added once.
class App {
public:
    struct Setup {
        QString savePath;       // Empty: the default save.
        QString themeDirectory; // Empty: the current Omarchy theme.
        // Where updates and friend links come from; an empty updateRepo
        // never goes online.
        QString updateRepo = QStringLiteral(PENGU_REPO);
        QString friendRepo = QStringLiteral(PENGU_REPO);
        // The Supabase server; empty switches the online account off.
        QString serverUrl, serverKey;
        QString accountStore; // Empty: account.json next to the save.
    };

    // Needs the QGuiApplication; installs the translator on it.
    explicit App(const Setup &setup);
    App(const App &) = delete;
    App &operator=(const App &) = delete;

    // Loads Main.qml; false when it could not be loaded.
    bool show();

    Game &game() { return m_game; }
    Account &account() { return m_account; }
    Updater &updater() { return m_updater; }
    QQmlApplicationEngine &engine() { return m_engine; }

private:
    Translator m_translator;
    Theme m_theme;
    Game m_game;
    Updater m_updater;
    Account m_account;
    Scanner m_scanner;
    // Last, so it is destroyed first, while the objects it shows still exist.
    QQmlApplicationEngine m_engine;
};
