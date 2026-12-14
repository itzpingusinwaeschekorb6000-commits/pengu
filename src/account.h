#pragma once

#include <QDateTime>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QJsonValue>
#include <QNetworkAccessManager>
#include <QObject>
#include <QTimer>
#include <functional>

#include "pengu_version.h"

class Account : public QObject {
    Q_OBJECT
    Q_CLASSINFO("RegisterEnumClassesUnscoped", "false")
    Q_PROPERTY(bool configured READ configured CONSTANT)
    Q_PROPERTY(State state READ state NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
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
    // What "My QR code" shows.
    Q_PROPERTY(QString friendLink READ friendLink NOTIFY friendCodeChanged)
    // Until the shown code is renewed; 0 while there is no usable code.
    Q_PROPERTY(int friendCodeSecondsLeft READ friendCodeSecondsLeft NOTIFY friendCodeSecondsLeftChanged)

public:
    enum State { SignedOut, CodeSent, SignedIn };
    Q_ENUM(State)
    enum class Error {
        None, Network, Server, ServerPaused, EmailInvalid, EmailNotAuthorized, RateLimit, CodeWrong, SignedOut,
        UsernameInvalid, UsernameTaken, NoUsername, CodeInvalid, OwnCode, NotACode
    };
    Q_ENUM(Error)

    // Empty url or key switch the account off. repo is where friend links point.
    Account(const QString &storePath, const QString &url, const QString &key,
            const QString &repo = QStringLiteral(PENGU_REPO), QObject *parent = nullptr);

    // account.json in the folder of the game save.
    static QString storePathFor(const QString &savePath);
    // {url without a trailing /, key}; empty when the file has none.
    static QPair<QString, QString> readServer(const QString &path = QStringLiteral(":/data/server.json"));
    // The 32-character friend code in a scanned text (a friend link or the
    // bare code), lowercase; empty when it isn't one.
    static QString parseFriendCode(const QString &text);
    // https://github.com/<repo>/releases/latest#pengu-friend=<code>
    static QString friendLinkFor(const QString &repo, const QString &code);
    static QString normalizeUsername(const QString &name) { return name.trimmed().toLower(); }
    static bool validUsername(const QString &name);
    static QString message(Error error);

    // How long one request may take before it counts as no connection.
    void setRequestTimeout(int ms) { m_timeoutMs = ms; }

    bool configured() const { return !m_url.isEmpty() && !m_key.isEmpty(); }
    State state() const { return m_state; }
    bool busy() const { return m_busy > 0; }
    Error error() const { return m_error; }
    QString errorMessage() const { return message(m_error); }
    QString email() const { return m_email; }
    QString pendingEmail() const { return m_pendingEmail; }
    QString userId() const { return m_userId; }
    QString username() const { return m_username; }
    bool usernameKnown() const { return m_usernameKnown; }
    QVariantList friends() const { return m_friends; }
    QString friendLink() const { return m_friendLink; }
    int friendCodeSecondsLeft() const;

    // Also "Send again".
    Q_INVOKABLE void sendCode(const QString &email);
    Q_INVOKABLE void verifyCode(const QString &code);
    Q_INVOKABLE void changeEmail();
    // This device only; other devices stay signed in.
    Q_INVOKABLE void signOut();
    Q_INVOKABLE void clearError();

    // Loads the username and the friends in the background, without errors.
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void refreshFriends();
    // 3-20 of a-z, 0-9 and _; usernameSaved() follows on success.
    Q_INVOKABLE void chooseUsername(const QString &name);
    // Valid for 10 minutes.
    void newFriendCode();
    // While "My QR code" is open: gets a code, renews it 5 minutes before it
    // expires (halfway through a shorter one) and looks for new friends every
    // few seconds.
    Q_INVOKABLE void showFriendCode();
    Q_INVOKABLE void hideFriendCode();
    // Makes the owner of a scanned code and the user friends.
    Q_INVOKABLE void addFriend(const QString &scannedText);
    Q_INVOKABLE void removeFriend(const QString &id);
    // Deletes the account with its username and friendships on the server.
    Q_INVOKABLE void deleteAccount();

signals:
    void changed();
    void friendsChanged();
    void friendCodeChanged();
    void friendCodeSecondsLeftChanged();
    // added is false when they were friends already.
    void friendAdded(const QString &username, bool added);
    // Friends that appeared since the last list (someone scanned the
    // user's code); never on the first list after signing in.
    void newFriends(const QStringList &usernames);
    void usernameSaved();
    void accountDeleted();
    // Every problem as it happens (error keeps the last one), also the same
    // one twice in a row, plus friends added and the account deleted.
    void notice(const QString &text, bool isError);

private:
    struct Response {
        int status = 0;
        QJsonValue json;
        bool answered() const { return status != 0; }
        bool ok() const { return status >= 200 && status < 300; }
        // Supabase Auth names its errors in error_code, the database in message.
        QString code() const;
    };
    using Handler = std::function<void(const Response &)>;
    using Done = std::function<void(const QJsonValue &)>;
    // Error::None once the token is fresh.
    using TokenReady = std::function<void(Error)>;
    enum class Errors { Shown, Hidden };
    enum class Newcomers { Announced, Quiet };

    static bool sessionRevoked(const Response &r);
    // Network or ServerPaused when the server can't be used at all, else None.
    static Error unreachableError(const Response &r);
    static Error transientError(const Response &r);
    static Error databaseError(const Response &r);

    void rpc(const QString &name, const QJsonObject &args, Done done, Errors errors = Errors::Shown);
    void post(const QString &path, const QJsonObject &body, const QString &bearer, Handler handler);
    void rpcAttempt(const QString &name, const QJsonObject &args, Done done, Errors errors, bool retried);
    void withFreshToken(TokenReady then);
    void takeSession(const QJsonObject &session);
    void forgetSession();
    // Logs out on the server; an expired access token is refreshed for it first.
    void endServerSession(const QString &accessToken, const QString &refreshToken);
    void load();
    void store();
    void begin();
    void end();
    void setError(Error error);
    void setFriends(const QVariantList &friends, Newcomers newcomers = Newcomers::Announced);
    void friendCodeTick();

    QString m_storePath, m_url, m_key, m_repo;
    State m_state = SignedOut;
    Error m_error = Error::None;
    QString m_email, m_pendingEmail, m_userId, m_username;
    QString m_accessToken, m_refreshToken;
    QVariantList m_friends;
    bool m_usernameKnown = false;
    bool m_friendsKnown = false;
    QString m_friendLink;
    // Counted on this device from when the code arrived, so a wrong clock
    // doesn't matter.
    QDeadlineTimer m_friendCodeExpires;
    // 5 minutes, or half the lifetime of a shorter code.
    qint64 m_renewCodeBeforeExpirySecs = 0;
    QTimer m_friendCodeTimer;
    // Running while a request for a code failed or is on its way.
    QElapsedTimer m_sinceCodeRequest;
    int m_friendCodeTicks = 0;
    QDateTime m_expiresAt;
    int m_timeoutMs = 15000;
    int m_busy = 0;
    int m_signOuts = 0;
    bool m_refreshing = false;
    QList<TokenReady> m_waitingForToken;
    QNetworkAccessManager m_network;
};
