#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QJsonValue>
#include <QNetworkAccessManager>
#include <QObject>
#include <functional>

// PENGU_REPO, written by qmake (sources.pri).
#include "pengu_version.h"

// The player's online account on Pengu's Supabase server: signing in with a
// code sent by email, staying signed in, the username and the friends.
//
// Everything goes over plain HTTPS like the updater: Supabase Auth for the
// session (/auth/v1/...) and the database functions in server/schema.sql
// (/rest/v1/rpc/...). The session is kept in its own file next to the game
// save, readable only by the user, and never inside pengu.json.
//
// Problems end up in `error` as short codes that the QML turns into text:
// network, server, email_invalid, email_not_authorized, rate_limit,
// code_wrong, signed_out.
class Account : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool configured READ configured CONSTANT)
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString email READ email NOTIFY changed)
    Q_PROPERTY(QString pendingEmail READ pendingEmail NOTIFY changed)
    Q_PROPERTY(QString userId READ userId NOTIFY changed)
    Q_PROPERTY(QString username READ username NOTIFY changed)

public:
    // url and key come from src/data/server.json; empty ones switch the
    // account off. repo is where the friend links point (PENGU_REPO).
    Account(const QString &storePath, const QString &url, const QString &key,
            const QString &repo = QStringLiteral(PENGU_REPO), QObject *parent = nullptr);

    // account.json in the folder of the game save.
    static QString storePathFor(const QString &savePath);
    // The server address and publishable key: {url without a trailing /, key}.
    static QPair<QString, QString> readServer(const QString &path = QStringLiteral(":/data/server.json"));

    bool configured() const { return !m_url.isEmpty() && !m_key.isEmpty(); }
    // "signedOut", "codeSent" (waiting for the code from the email) or "signedIn".
    QString state() const { return m_state; }
    bool busy() const { return m_busy > 0; }
    QString error() const { return m_error; }
    QString email() const { return m_email; }
    QString pendingEmail() const { return m_pendingEmail; }
    QString userId() const { return m_userId; }
    QString username() const { return m_username; }

    // Asks the server to email a sign-in code; also "Send again".
    Q_INVOKABLE void sendCode(const QString &email);
    Q_INVOKABLE void verifyCode(const QString &code);
    // Back from entering the code to entering the email.
    Q_INVOKABLE void changeEmail();
    // Signs out on this device only; other devices stay signed in.
    Q_INVOKABLE void signOut();
    Q_INVOKABLE void clearError();

    // Calls a database function as the signed-in user. done runs only on
    // success; failures set `error` unless quiet (background refreshes).
    using Done = std::function<void(const QJsonValue &)>;
    void rpc(const QString &name, const QJsonObject &args, Done done, bool quiet = false);

signals:
    void changed();

private:
    struct Response {
        int status = 0;  // 0: no answer (offline, timeout)
        QJsonValue json;
        bool ok() const { return status >= 200 && status < 300; }
        // Supabase Auth names its errors in error_code, the database in message.
        QString code() const;
    };
    using Handler = std::function<void(const Response &)>;

    void post(const QString &path, const QJsonObject &body, const QString &bearer, Handler handler);
    void rpcAttempt(const QString &name, const QJsonObject &args, Done done, bool quiet, bool retried);
    // Runs then("") with a token that is valid for at least a minute, or
    // then(error code) when that failed.
    void withFreshToken(std::function<void(const QString &)> then);
    void takeSession(const QJsonObject &session);
    void forgetSession();
    void load();
    void store();
    void begin();
    void end();
    void setError(const QString &code);

    QString m_storePath, m_url, m_key, m_repo;
    QString m_state = "signedOut";
    QString m_error, m_email, m_pendingEmail, m_userId, m_username;
    QString m_accessToken, m_refreshToken;
    QDateTime m_expiresAt;
    int m_busy = 0;
    // Counts sign-outs: answers to requests sent before one are dropped.
    int m_generation = 0;
    bool m_refreshing = false;
    QList<std::function<void(const QString &)>> m_waitingForToken;
    QNetworkAccessManager m_network;
};
