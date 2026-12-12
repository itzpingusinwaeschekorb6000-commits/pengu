#include "account.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>

// Slow answers count as no connection: a paused Supabase project or a dead
// network must not leave the buttons waiting forever.
static constexpr int TimeoutMs = 15000;
// Tokens are renewed when they have less than this left.
static constexpr int RefreshMarginSecs = 60;

static QDateTime now() { return QDateTime::currentDateTimeUtc(); }

Account::Account(const QString &storePath, const QString &url, const QString &key, const QString &repo,
                 QObject *parent)
    : QObject(parent), m_storePath(storePath), m_url(url.trimmed()), m_key(key.trimmed()), m_repo(repo) {
    while (m_url.endsWith('/'))
        m_url.chop(1);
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

// ------------------------------------------------------------------ sign in

void Account::sendCode(const QString &email) {
    if (!configured() || m_state == "signedIn")
        return;
    const QString address = email.trimmed().toLower();
    static const QRegularExpression valid("^[^@\\s]+@[^@\\s]+\\.[^@\\s]+$");
    if (!valid.match(address).hasMatch()) {
        setError("email_invalid");
        return;
    }
    begin();
    // create_user: the first code also creates the account.
    post("/auth/v1/otp", {{"email", address}, {"create_user", true}}, {}, [this, address](const Response &r) {
        end();
        if (r.ok()) {
            m_pendingEmail = address;
            m_state = "codeSent";
            store();
            emit changed();
            return;
        }
        const QString code = r.code();
        if (r.status == 0)
            setError("network");
        else if (r.status == 429 || code.startsWith("over_"))
            setError("rate_limit");
        else if (code == "email_address_not_authorized")
            setError("email_not_authorized");
        else if (code == "email_address_invalid" || code == "validation_failed")
            setError("email_invalid");
        else
            setError("server");
    });
}

void Account::verifyCode(const QString &code) {
    if (!configured() || m_state != "codeSent")
        return;
    QString token = code;
    token.remove(QRegularExpression("\\s"));
    // Supabase sends 6 digits by default; projects can use up to 10.
    static const QRegularExpression digits("^[0-9]{6,10}$");
    if (!digits.match(token).hasMatch()) {
        setError("code_wrong");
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
        if (r.status == 0)
            setError("network");
        else if (r.status == 429)
            setError("rate_limit");
        else if (r.status >= 400 && r.status < 500)
            setError("code_wrong");  // wrong, expired or already used
        else
            setError("server");
    });
}

void Account::changeEmail() {
    if (m_state != "codeSent")
        return;
    m_state = "signedOut";
    m_error.clear();
    store();
    emit changed();
}

void Account::signOut() {
    if (m_state == "codeSent") {
        changeEmail();
        return;
    }
    if (m_state != "signedIn")
        return;
    // Ends this device's session on the server; the answer doesn't matter,
    // the session is forgotten here either way.
    post("/auth/v1/logout?scope=local", {}, m_accessToken, [](const Response &) {});
    forgetSession();
}

void Account::clearError() {
    if (m_error.isEmpty())
        return;
    m_error.clear();
    emit changed();
}

// ------------------------------------------------------------------ friends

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

QString Account::message(const QString &code) {
    if (code == "network")
        return tr("No connection to the Pengu server. Check your internet and try again.");
    if (code == "email_invalid")
        return tr("That doesn't look like an email address.");
    if (code == "email_not_authorized")
        return tr("The Pengu server can't send emails yet. Its email sender still needs to be set up.");
    if (code == "rate_limit")
        return tr("Please wait a minute before asking for a new code.");
    if (code == "code_wrong")
        return tr("That code is wrong or has expired.");
    if (code == "signed_out")
        return tr("You were signed out. Sign in again with a new code.");
    if (code == "username_invalid")
        return tr("Usernames have 3 to 20 letters (a–z), digits or _.");
    if (code == "username_taken")
        return tr("That username is taken. Try another one.");
    if (code == "no_username")
        return tr("Pick a username first.");
    if (code == "code_invalid")
        return tr("This QR code has expired. Ask your friend to open it again.");
    if (code == "own_code")
        return tr("That's your own QR code.");
    if (code == "not_a_code")
        return tr("That's not a Pengu friend code.");
    return tr("The Pengu server had a problem. Try again later.");
}

void Account::refresh() {
    rpc("me", {}, [this](const QJsonValue &me) {
        // Only an answer about this very user counts.
        if (!me.isObject() || me["id"].toString() != m_userId)
            return;
        const QString name = me["username"].toString();
        if (name != m_username || !m_usernameKnown) {
            m_username = name;
            m_usernameKnown = true;
            store();
            emit changed();
        }
    }, true);
    refreshFriends();
}

void Account::refreshFriends() {
    rpc("list_friends", {}, [this](const QJsonValue &list) {
        QVariantList friends;
        for (const QJsonValue &f : list.toArray())
            friends << QVariantMap{{"id", f["id"].toString()}, {"username", f["username"].toString()}};
        setFriends(friends);
    }, true);
}

void Account::setFriends(const QVariantList &friends, bool announce) {
    QStringList known, newcomers;
    for (const QVariant &f : std::as_const(m_friends))
        known << f.toMap().value("id").toString();
    for (const QVariant &f : friends)
        if (!known.contains(f.toMap().value("id").toString()))
            newcomers << f.toMap().value("username").toString();
    const bool news = announce && m_friendsKnown && !newcomers.isEmpty();
    const bool same = m_friendsKnown && friends == m_friends;
    m_friends = friends;
    m_friendsKnown = true;
    if (same)
        return;
    store();
    emit friendsChanged();
    if (news) {
        emit newFriends(newcomers);
        emit notice(tr("%1 added you as a friend.").arg(newcomers.join(", ")), false);
    }
}

void Account::chooseUsername(const QString &name) {
    const QString username = normalizeUsername(name);
    if (!validUsername(username)) {
        setError("username_invalid");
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
        if (code.isEmpty())
            return;
        m_friendLink = friendLinkFor(m_repo, code);
        m_friendCodeExpires = QDateTime::fromString(result["expires_at"].toString(), Qt::ISODateWithMs);
        emit friendCodeChanged();
    });
}

void Account::addFriend(const QString &scannedText) {
    const QString code = parseFriendCode(scannedText);
    if (code.isEmpty()) {
        setError("not_a_code");
        return;
    }
    rpc("redeem_friend_code", {{"friend_code", code}}, [this](const QJsonValue &result) {
        const QString id = result["id"].toString();
        const QString username = result["username"].toString();
        // Into the list right away, so the next refresh doesn't announce
        // the friend that was just scanned.
        QVariantList friends = m_friends;
        if (!std::any_of(friends.cbegin(), friends.cend(), [&](const QVariant &f) { return f.toMap().value("id") == id; })) {
            friends << QVariantMap{{"id", id}, {"username", username}};
            std::sort(friends.begin(), friends.end(), [](const QVariant &a, const QVariant &b) {
                return a.toMap().value("username").toString() < b.toMap().value("username").toString();
            });
            setFriends(friends, false);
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

void Account::preview(const QString &state, const QString &username, const QStringList &friends) {
    m_preview = true;
    m_state = state;
    m_pendingEmail = state == "codeSent" ? "lena@example.com" : QString();
    if (state == "signedIn") {
        m_email = "lena@example.com";
        m_userId = "preview";
        m_username = username;
        m_usernameKnown = true;
        m_friends.clear();
        for (const QString &name : friends)
            m_friends << QVariantMap{{"id", name}, {"username", name}};
        m_friendsKnown = true;
        m_friendLink = friendLinkFor(m_repo, "0123456789abcdef0123456789abcdef");
        m_friendCodeExpires = now().addSecs(10 * 60);
    }
    emit changed();
    emit friendsChanged();
    emit friendCodeChanged();
}

// ------------------------------------------------------------------ session

void Account::takeSession(const QJsonObject &session) {
    m_accessToken = session.value("access_token").toString();
    m_refreshToken = session.value("refresh_token").toString();
    m_expiresAt = now().addSecs(session.value("expires_in").toInteger(3600));
    const QJsonObject user = session.value("user").toObject();
    if (!user.isEmpty()) {
        m_userId = user.value("id").toString();
        m_email = user.value("email").toString();
    }
    m_state = "signedIn";
    m_pendingEmail.clear();
    store();
    emit changed();
}

void Account::forgetSession() {
    ++m_generation;
    m_state = "signedOut";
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
    const auto waiting = std::exchange(m_waitingForToken, {});
    store();
    emit changed();
    emit friendsChanged();
    emit friendCodeChanged();
    for (const auto &then : waiting)
        then("signed_out");
}

void Account::withFreshToken(std::function<void(const QString &)> then) {
    // Supabase Auth's answers for a session that is gone for good.
    static const QStringList revoked{"refresh_token_not_found", "refresh_token_already_used",
                                     "session_not_found", "session_expired", "user_not_found", "user_banned"};
    if (m_expiresAt.isValid() && now().secsTo(m_expiresAt) > RefreshMarginSecs) {
        then({});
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
                then({});
        } else if (r.status == 400 || revoked.contains(r.code())) {
            // The session was ended elsewhere (signed out everywhere, account
            // deleted, refresh token used up): start over with a new code.
            setError("signed_out");
            forgetSession();
        } else {
            // Rate limits, a restricted or paused project, no connection:
            // the session stays, a later try may work.
            const QString failure = r.status == 0 ? "network"
                : r.status == 429 || r.code().startsWith("over_") ? "rate_limit" : "server";
            for (const auto &then : std::exchange(m_waitingForToken, {}))
                then(failure);
        }
    });
}

void Account::rpc(const QString &name, const QJsonObject &args, Done done, bool quiet) {
    if (m_state != "signedIn")
        return;
    if (!quiet)
        begin();
    rpcAttempt(name, args, std::move(done), quiet, false);
}

void Account::rpcAttempt(const QString &name, const QJsonObject &args, Done done, bool quiet, bool retried) {
    withFreshToken([this, name, args, done, quiet, retried](const QString &failure) {
        if (!failure.isEmpty()) {
            if (failure == "signed_out")
                return;  // already reported, busy already reset
            if (!quiet) {
                end();
                setError(failure);
            }
            return;
        }
        post("/rest/v1/rpc/" + name, args, m_accessToken, [this, name, args, done, quiet, retried](const Response &r) {
            if (r.status == 401 && !retried) {
                // The token was refused before its time: renew it, try once more.
                m_expiresAt = {};
                rpcAttempt(name, args, done, quiet, true);
                return;
            }
            if (!quiet)
                end();
            if (r.ok()) {
                done(r.json);
                return;
            }
            if (quiet)
                return;
            // The database's own errors (server/schema.sql) keep their names.
            static const QStringList known{"username_invalid", "username_taken", "no_username", "code_invalid", "own_code"};
            setError(r.status == 0 ? "network" : known.contains(r.code()) ? r.code() : "server");
        });
    });
}

// ------------------------------------------------------------------ network

QString Account::Response::code() const {
    const QJsonObject o = json.toObject();
    const QString auth = o.value("error_code").toString();
    return auth.isEmpty() ? o.value("message").toString() : auth;
}

void Account::post(const QString &path, const QJsonObject &body, const QString &bearer, Handler handler) {
    if (m_preview)
        return;
    QNetworkRequest request(QUrl(m_url + path));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("apikey", m_key.toUtf8());
    if (!bearer.isEmpty())
        request.setRawHeader("Authorization", "Bearer " + bearer.toUtf8());
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setTransferTimeout(TimeoutMs);
    QNetworkReply *reply = m_network.post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    const int generation = m_generation;
    connect(reply, &QNetworkReply::finished, this, [this, reply, handler, generation] {
        reply->deleteLater();
        // Signed out meanwhile: the answer belongs to a session that is gone.
        if (generation != m_generation)
            return;
        Response r;
        r.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        // Any JSON value, also a bare string or null; an empty body is null.
        const QByteArray data = reply->readAll().trimmed();
        if (!data.isEmpty())
            r.json = QJsonDocument::fromJson("[" + data + "]").array().first();
        handler(r);
    });
}

// ------------------------------------------------------------------ storage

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
        m_state = "signedIn";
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
            m_state = "codeSent";
    }
}

void Account::store() {
    if (m_state == "signedOut" && m_pendingEmail.isEmpty()) {
        QFile::remove(m_storePath);
        return;
    }
    QJsonObject o{{"version", 1}, {"pendingEmail", m_pendingEmail}};
    if (m_state == "codeSent")
        o["codeSent"] = true;
    if (m_state == "signedIn") {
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
    // Only the user may read the tokens.
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    file.write(QJsonDocument(o).toJson());
    if (file.commit())
        QFile::setPermissions(m_storePath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
}

void Account::begin() {
    ++m_busy;
    m_error.clear();
    emit changed();
}

void Account::end() {
    m_busy = qMax(0, m_busy - 1);
    emit changed();
}

void Account::setError(const QString &code) {
    m_error = code;
    emit changed();
    emit notice(message(code), true);
}
