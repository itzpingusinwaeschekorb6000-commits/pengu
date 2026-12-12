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
// Problems end up in `error` as short codes: network, server,
// email_invalid, email_not_authorized, rate_limit, code_wrong, signed_out,
// username_invalid, username_taken, no_username, code_invalid, own_code,
// not_a_code. message() turns them into text; the screen only shows what
// `errorMessage` and notice() say.
//
// Friends are added in person: one shows "My QR code" (a link carrying a
// short-lived friend code), the other scans it and both are friends.
class Account : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool configured READ configured CONSTANT)
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY changed)
    Q_PROPERTY(QString email READ email NOTIFY changed)
    Q_PROPERTY(QString pendingEmail READ pendingEmail NOTIFY changed)
    Q_PROPERTY(QString userId READ userId NOTIFY changed)
    Q_PROPERTY(QString username READ username NOTIFY changed)
    // Whether the username was loaded from the server: an empty username
    // before that doesn't mean the account has none.
    Q_PROPERTY(bool usernameKnown READ usernameKnown NOTIFY changed)
    // [{id, username}], sorted by username; kept for showing it offline.
    Q_PROPERTY(QVariantList friends READ friends NOTIFY friendsChanged)
    // What "My QR code" shows, and until when its code works.
    Q_PROPERTY(QString friendLink READ friendLink NOTIFY friendCodeChanged)
    Q_PROPERTY(QDateTime friendCodeExpires READ friendCodeExpires NOTIFY friendCodeChanged)

public:
    // url and key come from src/data/server.json; empty ones switch the
    // account off. repo is where the friend links point (PENGU_REPO).
    Account(const QString &storePath, const QString &url, const QString &key,
            const QString &repo = QStringLiteral(PENGU_REPO), QObject *parent = nullptr);

    // account.json in the folder of the game save.
    static QString storePathFor(const QString &savePath);
    // The server address and publishable key: {url without a trailing /, key}.
    static QPair<QString, QString> readServer(const QString &path = QStringLiteral(":/data/server.json"));
    // The 32-character friend code in a scanned text (a friend link or the
    // bare code), lowercase; empty when it isn't one.
    static QString parseFriendCode(const QString &text);
    // https://github.com/<repo>/releases/latest#pengu-friend=<code>: Pengu
    // reads the code, a phone without Pengu opens the download page.
    static QString friendLinkFor(const QString &repo, const QString &code);
    static QString normalizeUsername(const QString &name) { return name.trimmed().toLower(); }
    static bool validUsername(const QString &name);
    // The text for an error code; unknown codes read as a server problem.
    static QString message(const QString &code);

    bool configured() const { return !m_url.isEmpty() && !m_key.isEmpty(); }
    // "signedOut", "codeSent" (waiting for the code from the email) or "signedIn".
    QString state() const { return m_state; }
    bool busy() const { return m_busy > 0; }
    QString error() const { return m_error; }
    QString errorMessage() const { return m_error.isEmpty() ? QString() : message(m_error); }
    QString email() const { return m_email; }
    QString pendingEmail() const { return m_pendingEmail; }
    QString userId() const { return m_userId; }
    QString username() const { return m_username; }
    bool usernameKnown() const { return m_usernameKnown; }
    QVariantList friends() const { return m_friends; }
    QString friendLink() const { return m_friendLink; }
    QDateTime friendCodeExpires() const { return m_friendCodeExpires; }

    // Asks the server to email a sign-in code; also "Send again".
    Q_INVOKABLE void sendCode(const QString &email);
    Q_INVOKABLE void verifyCode(const QString &code);
    // Back from entering the code to entering the email.
    Q_INVOKABLE void changeEmail();
    // Signs out on this device only; other devices stay signed in.
    Q_INVOKABLE void signOut();
    Q_INVOKABLE void clearError();

    // Loads the username and the friends (in the background).
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void refreshFriends();
    // Picks or changes the username: 3-20 of a-z, 0-9 and _.
    Q_INVOKABLE void chooseUsername(const QString &name);
    // A fresh code for "My QR code" (valid 10 minutes).
    Q_INVOKABLE void newFriendCode();
    // A scanned QR code: makes its owner and the user friends.
    Q_INVOKABLE void addFriend(const QString &scannedText);
    Q_INVOKABLE void removeFriend(const QString &id);
    // Deletes the account with its username and friendships on the server.
    Q_INVOKABLE void deleteAccount();

    // Shows a state without a server, for the screenshot harness:
    // "signedOut", "codeSent" or "signedIn", with a username and friends.
    void preview(const QString &state, const QString &username, const QStringList &friends);

    // Calls a database function as the signed-in user. done runs only on
    // success; failures set `error` unless quiet (background refreshes).
    using Done = std::function<void(const QJsonValue &)>;
    void rpc(const QString &name, const QJsonObject &args, Done done, bool quiet = false);

signals:
    void changed();
    void friendsChanged();
    void friendCodeChanged();
    // After scanning: added is false when they were friends already.
    void friendAdded(const QString &username, bool added);
    // Friends that appeared since the last list (someone scanned the
    // user's code); not on the first list after signing in.
    void newFriends(const QStringList &usernames);
    void usernameSaved();
    void accountDeleted();
    // What to tell the user, wherever they are: every problem as it happens
    // (error keeps the last one), also the same one twice in a row, and
    // friends being added and the account being deleted.
    void notice(const QString &text, bool isError);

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
    // announce: emit newFriends for newcomers (not for one just scanned).
    void setFriends(const QVariantList &friends, bool announce = true);

    QString m_storePath, m_url, m_key, m_repo;
    QString m_state = "signedOut";
    QString m_error, m_email, m_pendingEmail, m_userId, m_username;
    QString m_accessToken, m_refreshToken;
    QVariantList m_friends;
    bool m_usernameKnown = false;
    // Whether m_friends came from the server or the store: only then are
    // newcomers news.
    bool m_friendsKnown = false;
    QString m_friendLink;
    QDateTime m_friendCodeExpires;
    bool m_preview = false;
    QDateTime m_expiresAt;
    int m_busy = 0;
    // Counts sign-outs: answers to requests sent before one are dropped.
    int m_generation = 0;
    bool m_refreshing = false;
    QList<std::function<void(const QString &)>> m_waitingForToken;
    QNetworkAccessManager m_network;
};
