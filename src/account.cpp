#include "account.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <limits>

static constexpr int RefreshMarginSecs = 60;
// Supabase answers every request with this while a free project sleeps.
static constexpr int PausedStatus = 540;
static constexpr int RenewCodeBeforeExpirySecs = 5 * 60;
static constexpr int RetryCodeAfterMs = 15000;
static constexpr int LookForNewFriendsEveryTicks = 4;

static QDateTime now() { return QDateTime::currentDateTimeUtc(); }

// QJsonDocument parses only objects and arrays; Supabase also answers with a
// bare string, number or null. An empty body is null.
static QJsonValue parseJsonValue(const QByteArray &body) {
    const QByteArray data = body.trimmed();
    return data.isEmpty() ? QJsonValue() : QJsonDocument::fromJson("[" + data + "]").array().first();
}

Account::Account(const QString &storePath, const QString &url, const QString &key, const QString &repo,
                 QObject *parent)
    : QObject(parent), m_storePath(storePath), m_url(url.trimmed()), m_key(key.trimmed()), m_repo(repo) {
    while (m_url.endsWith('/'))
        m_url.chop(1);
    m_friendCodeTimer.setInterval(1000);
    connect(&m_friendCodeTimer, &QTimer::timeout, this, &Account::friendCodeTick);
    load();
}

QString Account::storePathFor(const QString &savePath) {
    return QFileInfo(savePath).absoluteDir().filePath("account.json");
}

QPair<QString, QString> Account::readServer(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QJsonObject o = QJsonDocument::fromJson(file.readAll()).object();
    QString url = o.value("url").toString().trimmed();
    while (url.endsWith('/'))
        url.chop(1);
    return {url, o.value("key").toString().trimmed()};
}

void Account::sendCode(const QString &email) {
    if (!configured() || m_state == SignedIn)
        return;
    const QString address = email.trimmed().toLower();
    static const QRegularExpression valid("^[^@\\s]+@[^@\\s]+\\.[^@\\s]+$");
    if (!valid.match(address).hasMatch()) {
        setError(Error::EmailInvalid);
        return;
    }
    begin();
    post("/auth/v1/otp", {{"email", address}, {"create_user", true}}, {}, [this, address](const Response &r) {
        end();
        if (r.ok()) {
            m_pendingEmail = address;
            m_state = CodeSent;
            store();
            emit changed();
            return;
        }
        const QString code = r.code();
        if (const Error unreachable = unreachableError(r); unreachable != Error::None)
            setError(unreachable);
        else if (r.status == 429 || code.startsWith("over_"))
            setError(Error::RateLimit);
        else if (code == "email_address_not_authorized")
            setError(Error::EmailNotAuthorized);
        else if (code == "email_address_invalid" || code == "validation_failed")
            setError(Error::EmailInvalid);
        else
            setError(Error::Server);
    });
}

void Account::verifyCode(const QString &code) {
    if (!configured() || m_state != CodeSent)
        return;
    QString token = code;
    token.remove(QRegularExpression("\\s"));
    // Supabase sends 6 digits by default; projects can use up to 10.
    static const QRegularExpression digits("^[0-9]{6,10}$");
    if (!digits.match(token).hasMatch()) {
        setError(Error::CodeWrong);
        return;
    }
    begin();
    post("/auth/v1/verify", {{"type", "email"}, {"email", m_pendingEmail}, {"token", token}}, {},
         [this](const Response &r) {
        end();
        if (r.ok() && r.json.isObject() && !r.json["access_token"].toString().isEmpty()) {
            takeSession(r.json.toObject());
            refresh();
            return;
        }
        if (const Error unreachable = unreachableError(r); unreachable != Error::None)
            setError(unreachable);
        else if (r.status == 429)
            setError(Error::RateLimit);
        else if (r.status >= 400 && r.status < 500)
            setError(Error::CodeWrong);
        else
            setError(Error::Server);
    });
}

void Account::changeEmail() {
    if (m_state != CodeSent)
        return;
    m_state = SignedOut;
    m_error = Error::None;
    store();
    emit changed();
}

void Account::signOut() {
    if (m_state == CodeSent) {
        changeEmail();
        return;
    }
    if (m_state != SignedIn)
        return;
    const QString refreshToken = m_refreshToken;
    const QString accessToken = m_accessToken;
    forgetSession();
    endServerSession(accessToken, refreshToken);
}

void Account::endServerSession(const QString &accessToken, const QString &refreshToken) {
    const QString logout = "/auth/v1/logout?scope=local";
    post(logout, {}, accessToken, [this, logout, refreshToken](const Response &r) {
        if (r.status != 401 && r.status != 403)
            return;
        post("/auth/v1/token?grant_type=refresh_token", {{"refresh_token", refreshToken}}, {},
             [this, logout](const Response &r) {
            const QString fresh = r.json["access_token"].toString();
            if (r.ok() && !fresh.isEmpty())
                post(logout, {}, fresh, [](const Response &) {});
        });
    });
}

void Account::clearError() {
    if (m_error == Error::None)
        return;
    m_error = Error::None;
    emit changed();
}

QString Account::parseFriendCode(const QString &text) {
    static const QRegularExpression code("(?:^|pengu-friend=)([0-9a-f]{32})$", QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch match = code.match(text.trimmed());
    return match.hasMatch() ? match.captured(1).toLower() : QString();
}

QString Account::friendLinkFor(const QString &repo, const QString &code) {
    return "https://github.com/" + repo + "/releases/latest#pengu-friend=" + code;
}

bool Account::validUsername(const QString &name) {
    static const QRegularExpression valid("^[a-z0-9_]{3,20}$");
    return valid.match(name).hasMatch();
}

QString Account::message(Error error) {
    switch (error) {
    case Error::None:
        return {};
    case Error::Network:
        return tr("No connection to the Pengu server. Check your internet and try again.");
    case Error::Server:
        return tr("The Pengu server had a problem. Try again later.");
    case Error::ServerPaused:
        return tr("The Pengu server is asleep. Whoever runs it has to wake it up in Supabase.");
    case Error::EmailInvalid:
        return tr("That doesn't look like an email address.");
    case Error::EmailNotAuthorized:
        return tr("The Pengu server can't send emails yet. Its email sender still needs to be set up.");
    case Error::RateLimit:
        return tr("Please wait a minute before asking for a new code.");
    case Error::CodeWrong:
        return tr("That code is wrong or has expired.");
    case Error::SignedOut:
        return tr("You were signed out. Sign in again with a new code.");
    case Error::UsernameInvalid:
        return tr("Usernames have 3 to 20 letters (a–z), digits or _.");
    case Error::UsernameTaken:
        return tr("That username is taken. Try another one.");
    case Error::NoUsername:
        return tr("Pick a username first.");
    case Error::CodeInvalid:
        return tr("This QR code has expired. Ask your friend to open it again.");
    case Error::OwnCode:
        return tr("That's your own QR code.");
    case Error::NotACode:
        return tr("That's not a Pengu friend code.");
    }
    return {};
}

void Account::refresh() {
    rpc("me", {}, [this](const QJsonValue &me) {
        if (!me.isObject() || me["id"].toString() != m_userId)
            return;
        const QString name = me["username"].toString();
        if (name != m_username || !m_usernameKnown) {
            m_username = name;
            m_usernameKnown = true;
            store();
            emit changed();
        }
    }, Errors::Hidden);
    refreshFriends();
}

void Account::refreshFriends() {
    rpc("list_friends", {}, [this](const QJsonValue &list) {
        QVariantList friends;
        for (const QJsonValue &f : list.toArray())
            friends << QVariantMap{{"id", f["id"].toString()}, {"username", f["username"].toString()}};
        setFriends(friends);
    }, Errors::Hidden);
}

void Account::setFriends(const QVariantList &friends, Newcomers newcomers) {
    QStringList known, added;
    for (const QVariant &f : std::as_const(m_friends))
        known << f.toMap().value("id").toString();
    for (const QVariant &f : friends)
        if (!known.contains(f.toMap().value("id").toString()))
            added << f.toMap().value("username").toString();
    const bool news = newcomers == Newcomers::Announced && m_friendsKnown && !added.isEmpty();
    const bool same = m_friendsKnown && friends == m_friends;
    m_friends = friends;
    m_friendsKnown = true;
    if (same)
        return;
    store();
    emit friendsChanged();
    if (news) {
        emit newFriends(added);
        emit notice(tr("%1 added you as a friend.").arg(added.join(", ")), false);
    }
}

void Account::chooseUsername(const QString &name) {
    const QString username = normalizeUsername(name);
    if (!validUsername(username)) {
        setError(Error::UsernameInvalid);
        return;
    }
    rpc("set_username", {{"new_username", username}}, [this](const QJsonValue &result) {
        m_username = result["username"].toString();
        m_usernameKnown = true;
        store();
        emit changed();
        emit usernameSaved();
    });
}

void Account::newFriendCode() {
    rpc("create_friend_code", {}, [this](const QJsonValue &result) {
        const QString code = parseFriendCode(result["code"].toString());
        const qint64 lifetime = result["expires_in"].toInteger();
        if (code.isEmpty() || lifetime <= 0)
            return;
        m_friendLink = friendLinkFor(m_repo, code);
        m_friendCodeExpires = QDeadlineTimer(std::chrono::seconds(lifetime));
        m_renewCodeBeforeExpirySecs = qMin<qint64>(RenewCodeBeforeExpirySecs, lifetime / 2);
        m_sinceCodeRequest.invalidate();
        emit friendCodeChanged();
        emit friendCodeSecondsLeftChanged();
    });
}

int Account::friendCodeSecondsLeft() const {
    if (m_friendLink.isEmpty())
        return 0;
    const qint64 left = m_friendCodeExpires.remainingTime() / 1000 - m_renewCodeBeforeExpirySecs;
    return int(qBound(qint64(0), left, qint64(std::numeric_limits<int>::max())));
}

void Account::showFriendCode() {
    if (m_state != SignedIn || m_friendCodeTimer.isActive())
        return;
    m_sinceCodeRequest.invalidate();
    m_friendCodeTicks = 0;
    m_friendCodeTimer.start();
    friendCodeTick();
}

void Account::hideFriendCode() {
    m_friendCodeTimer.stop();
}

void Account::friendCodeTick() {
    emit friendCodeSecondsLeftChanged();
    if (friendCodeSecondsLeft() == 0 && (!m_sinceCodeRequest.isValid() || m_sinceCodeRequest.hasExpired(RetryCodeAfterMs))) {
        m_sinceCodeRequest.start();
        newFriendCode();
    }
    if (++m_friendCodeTicks % LookForNewFriendsEveryTicks == 0)
        refreshFriends();
}

void Account::addFriend(const QString &scannedText) {
    const QString code = parseFriendCode(scannedText);
    if (code.isEmpty()) {
        setError(Error::NotACode);
        return;
    }
    rpc("redeem_friend_code", {{"friend_code", code}}, [this](const QJsonValue &result) {
        const QString id = result["id"].toString();
        const QString username = result["username"].toString();
        QVariantList friends = m_friends;
        if (!std::any_of(friends.cbegin(), friends.cend(), [&](const QVariant &f) { return f.toMap().value("id") == id; })) {
            friends << QVariantMap{{"id", id}, {"username", username}};
            std::sort(friends.begin(), friends.end(), [](const QVariant &a, const QVariant &b) {
                return a.toMap().value("username").toString() < b.toMap().value("username").toString();
            });
            setFriends(friends, Newcomers::Quiet);
        }
        const bool added = result["added"].toBool();
        emit friendAdded(username, added);
        emit notice(added ? tr("You and %1 are friends now.").arg(username)
                          : tr("You and %1 are already friends.").arg(username), false);
        refreshFriends();
    });
}

void Account::removeFriend(const QString &id) {
    rpc("remove_friend", {{"friend_id", id}}, [this, id](const QJsonValue &) {
        QVariantList friends = m_friends;
        friends.removeIf([&](const QVariant &f) { return f.toMap().value("id").toString() == id; });
        setFriends(friends);
    });
}

void Account::deleteAccount() {
    rpc("delete_account", {}, [this](const QJsonValue &) {
        forgetSession();
        emit accountDeleted();
        emit notice(tr("Your account was deleted."), false);
    });
}

void Account::takeSession(const QJsonObject &session) {
    m_accessToken = session.value("access_token").toString();
    m_refreshToken = session.value("refresh_token").toString();
    m_expiresAt = now().addSecs(session.value("expires_in").toInteger(3600));
    const QJsonObject user = session.value("user").toObject();
    if (!user.isEmpty()) {
        m_userId = user.value("id").toString();
        m_email = user.value("email").toString();
    }
    m_state = SignedIn;
    m_pendingEmail.clear();
    store();
    emit changed();
}

void Account::forgetSession() {
    ++m_signOuts;
    m_state = SignedOut;
    m_email.clear();
    m_userId.clear();
    m_username.clear();
    m_usernameKnown = false;
    m_accessToken.clear();
    m_refreshToken.clear();
    m_expiresAt = {};
    m_busy = 0;
    m_refreshing = false;
    m_friends.clear();
    m_friendsKnown = false;
    m_friendLink.clear();
    m_friendCodeExpires = {};
    m_friendCodeTimer.stop();
    const auto waiting = std::exchange(m_waitingForToken, {});
    store();
    emit changed();
    emit friendsChanged();
    emit friendCodeChanged();
    emit friendCodeSecondsLeftChanged();
    for (const auto &then : waiting)
        then(Error::SignedOut);
}

bool Account::sessionRevoked(const Response &r) {
    static const QStringList revoked{"refresh_token_not_found", "refresh_token_already_used",
                                     "session_not_found", "session_expired", "user_not_found", "user_banned"};
    return r.status == 400 || revoked.contains(r.code());
}

Account::Error Account::unreachableError(const Response &r) {
    if (!r.answered())
        return Error::Network;
    return r.status == PausedStatus ? Error::ServerPaused : Error::None;
}

Account::Error Account::transientError(const Response &r) {
    if (const Error unreachable = unreachableError(r); unreachable != Error::None)
        return unreachable;
    return r.status == 429 || r.code().startsWith("over_") ? Error::RateLimit : Error::Server;
}

Account::Error Account::databaseError(const Response &r) {
    static const QHash<QString, Error> raised{{"username_invalid", Error::UsernameInvalid},
                                              {"username_taken", Error::UsernameTaken},
                                              {"no_username", Error::NoUsername},
                                              {"code_invalid", Error::CodeInvalid},
                                              {"own_code", Error::OwnCode}};
    if (const Error unreachable = unreachableError(r); unreachable != Error::None)
        return unreachable;
    return raised.value(r.code(), Error::Server);
}

void Account::withFreshToken(TokenReady then) {
    if (m_expiresAt.isValid() && now().secsTo(m_expiresAt) > RefreshMarginSecs) {
        then(Error::None);
        return;
    }
    m_waitingForToken << then;
    if (m_refreshing)
        return;
    m_refreshing = true;
    post("/auth/v1/token?grant_type=refresh_token", {{"refresh_token", m_refreshToken}}, {},
         [this](const Response &r) {
        m_refreshing = false;
        if (r.ok() && r.json.isObject() && !r.json["access_token"].toString().isEmpty()) {
            takeSession(r.json.toObject());
            for (const auto &then : std::exchange(m_waitingForToken, {}))
                then(Error::None);
        } else if (sessionRevoked(r)) {
            setError(Error::SignedOut);
            forgetSession();
        } else {
            const Error error = transientError(r);
            for (const auto &then : std::exchange(m_waitingForToken, {}))
                then(error);
        }
    });
}

void Account::rpc(const QString &name, const QJsonObject &args, Done done, Errors errors) {
    if (m_state != SignedIn)
        return;
    if (errors == Errors::Shown)
        begin();
    rpcAttempt(name, args, std::move(done), errors, false);
}

void Account::rpcAttempt(const QString &name, const QJsonObject &args, Done done, Errors errors, bool retried) {
    const bool shown = errors == Errors::Shown;
    withFreshToken([this, name, args, done, errors, shown, retried](Error error) {
        if (error == Error::SignedOut)
            return;
        if (error != Error::None) {
            if (shown) {
                end();
                setError(error);
            }
            return;
        }
        post("/rest/v1/rpc/" + name, args, m_accessToken, [this, name, args, done, errors, shown, retried](const Response &r) {
            if (r.status == 401 && !retried) {
                m_expiresAt = {};
                rpcAttempt(name, args, done, errors, true);
                return;
            }
            if (shown)
                end();
            if (r.ok())
                done(r.json);
            else if (shown)
                setError(databaseError(r));
        });
    });
}

QString Account::Response::code() const {
    const QJsonObject o = json.toObject();
    const QString auth = o.value("error_code").toString();
    return auth.isEmpty() ? o.value("message").toString() : auth;
}

void Account::post(const QString &path, const QJsonObject &body, const QString &bearer, Handler handler) {
    QNetworkRequest request(QUrl(m_url + path));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("apikey", m_key.toUtf8());
    if (!bearer.isEmpty())
        request.setRawHeader("Authorization", "Bearer " + bearer.toUtf8());
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setTransferTimeout(m_timeoutMs);
    QNetworkReply *reply = m_network.post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    const int signOuts = m_signOuts;
    connect(reply, &QNetworkReply::finished, this, [this, reply, handler, signOuts] {
        reply->deleteLater();
        if (signOuts != m_signOuts)
            return;
        Response r;
        r.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        r.json = parseJsonValue(reply->readAll());
        handler(r);
    });
}

void Account::load() {
    QFile file(m_storePath);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject o = QJsonDocument::fromJson(file.readAll()).object();
    m_pendingEmail = o.value("pendingEmail").toString();
    m_accessToken = o.value("accessToken").toString();
    m_refreshToken = o.value("refreshToken").toString();
    m_userId = o.value("userId").toString();
    if (!m_refreshToken.isEmpty() && !m_userId.isEmpty()) {
        m_state = SignedIn;
        m_email = o.value("email").toString();
        m_username = o.value("username").toString();
        m_usernameKnown = o.value("usernameKnown").toBool() || !m_username.isEmpty();
        m_expiresAt = QDateTime::fromString(o.value("expiresAt").toString(), Qt::ISODate);
        if (o.contains("friends")) {
            m_friendsKnown = true;
            for (const QJsonValue &f : o.value("friends").toArray())
                if (!f["id"].toString().isEmpty())
                    m_friends << QVariantMap{{"id", f["id"].toString()}, {"username", f["username"].toString()}};
        }
    } else {
        m_accessToken.clear();
        m_refreshToken.clear();
        m_userId.clear();
        if (o.value("codeSent").toBool() && !m_pendingEmail.isEmpty())
            m_state = CodeSent;
    }
}

void Account::store() {
    if (m_state == SignedOut && m_pendingEmail.isEmpty()) {
        QFile::remove(m_storePath);
        return;
    }
    QJsonObject o{{"version", 1}, {"pendingEmail", m_pendingEmail}};
    if (m_state == CodeSent)
        o["codeSent"] = true;
    if (m_state == SignedIn) {
        o["email"] = m_email;
        o["userId"] = m_userId;
        o["username"] = m_username;
        o["usernameKnown"] = m_usernameKnown;
        o["accessToken"] = m_accessToken;
        o["refreshToken"] = m_refreshToken;
        o["expiresAt"] = m_expiresAt.toString(Qt::ISODate);
        if (m_friendsKnown)
            o["friends"] = QJsonArray::fromVariantList(m_friends);
    }
    QDir().mkpath(QFileInfo(m_storePath).absolutePath());
    QSaveFile file(m_storePath);
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    file.write(QJsonDocument(o).toJson());
    if (file.commit())
        QFile::setPermissions(m_storePath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
}

void Account::begin() {
    ++m_busy;
    m_error = Error::None;
    emit changed();
}

void Account::end() {
    m_busy = qMax(0, m_busy - 1);
    emit changed();
}

void Account::setError(Error error) {
    m_error = error;
    emit changed();
    emit notice(message(error), true);
}
