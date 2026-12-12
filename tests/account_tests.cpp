// Tests for the online account against a fake Supabase server: signing in,
// staying signed in, usernames and friends, and what goes wrong.

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QTemporaryDir>
#include <QtTest>

#include "account.h"
#include "fakeserver.h"
#include "helpers.h"

class AccountTests : public QObject {
    Q_OBJECT

    // What Supabase answers when a code is right: a session for user u1.
    static QByteArray session(const QString &access, const QString &refresh, int expiresIn = 3600) {
        const QJsonObject user{{"id", "u1"}, {"email", "lena@example.com"}};
        return QJsonDocument(QJsonObject{{"access_token", access}, {"token_type", "bearer"},
                                         {"refresh_token", refresh}, {"expires_in", expiresIn},
                                         {"user", user}}).toJson(QJsonDocument::Compact);
    }

    // Signs in through the fake server's /otp and /verify.
    static void signIn(Account &account) {
        account.sendCode("lena@example.com");
        QTRY_COMPARE(account.state(), QString("codeSent"));
        account.verifyCode("123456");
        QTRY_COMPARE(account.state(), QString("signedIn"));
    }

    static QByteArray contents(const QString &path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

    // A fake Supabase whose database answers come from `replies`, by path.
    static void serve(FakeServer &server, QHash<QString, FakeServer::Reply> &replies) {
        server.handler = [&replies](const FakeServer::Request &r) -> FakeServer::Reply {
            if (r.path == "/auth/v1/verify")
                return {200, session("a1", "r1")};
            return replies.value(r.path, FakeServer::Reply{200, "{}"});
        };
    }

    static QString friendLink(const QString &code) {
        return "https://github.com/test/pengu/releases/latest#pengu-friend=" + code;
    }

private slots:
    void signInWithEmailCode() {
        QTemporaryDir dir;
        FakeServer server;
        server.handler = [](const FakeServer::Request &r) -> FakeServer::Reply {
            if (r.path == "/auth/v1/otp")
                return {200, "{}"};
            if (r.path == "/auth/v1/verify")
                return {200, session("a1", "r1")};
            return {404, "{}"};
        };
        const QString store = Account::storePathFor(dir.filePath("pengu.json"));
        QCOMPARE(store, dir.filePath("account.json"));
        Account account(store, server.url(), "test-key", "test/pengu");
        QVERIFY(account.configured());
        QCOMPARE(account.state(), QString("signedOut"));

        account.sendCode("Lena@Example.com ");
        QTRY_COMPARE(account.state(), QString("codeSent"));
        QCOMPARE(account.pendingEmail(), QString("lena@example.com"));
        QCOMPARE(server.requests.size(), 1);
        const FakeServer::Request otp = server.requests[0];
        QCOMPARE(otp.method, QString("POST"));
        QCOMPARE(otp.path, QString("/auth/v1/otp"));
        QCOMPARE(otp.headers.value("apikey"), QString("test-key"));
        QVERIFY(!otp.headers.contains("authorization"));
        QCOMPARE(otp.json(), (QJsonObject{{"email", "lena@example.com"}, {"create_user", true}}));

        account.verifyCode(" 123 456 ");
        QTRY_COMPARE(account.state(), QString("signedIn"));
        const FakeServer::Request verify = server.requests[1];
        QCOMPARE(verify.path, QString("/auth/v1/verify"));
        QCOMPARE(verify.json(), (QJsonObject{{"type", "email"}, {"email", "lena@example.com"}, {"token", "123456"}}));
        QCOMPARE(account.userId(), QString("u1"));
        QCOMPARE(account.email(), QString("lena@example.com"));
        QVERIFY(!account.busy());
        QCOMPARE(account.error(), QString());

        // Still signed in after a restart, from a file only the user can read.
        Account again(store, server.url(), "test-key", "test/pengu");
        QCOMPARE(again.state(), QString("signedIn"));
        QCOMPARE(again.userId(), QString("u1"));
        const QFileDevice::Permissions perms = QFile::permissions(store);
        QVERIFY(perms & QFileDevice::ReadOwner && perms & QFileDevice::WriteOwner);
        QVERIFY(!(perms & (QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ReadOther | QFileDevice::WriteOther)));
        QVERIFY(!QFile::exists(dir.filePath("pengu.json")));
    }

    void wrongCodeAndRateLimitAreReported() {
        QTemporaryDir dir;
        FakeServer server;
        FakeServer::Reply otpReply{200, "{}"};
        server.handler = [&](const FakeServer::Request &r) -> FakeServer::Reply {
            if (r.path == "/auth/v1/otp")
                return otpReply;
            return {403, "{\"code\":403,\"error_code\":\"otp_expired\",\"msg\":\"Token has expired or is invalid\"}"};
        };
        Account account(dir.filePath("account.json"), server.url(), "test-key", "test/pengu");
        account.sendCode("lena@example.com");
        QTRY_COMPARE(account.state(), QString("codeSent"));

        account.verifyCode("654321");
        QTRY_COMPARE(account.error(), QString("code_wrong"));
        QCOMPARE(account.state(), QString("codeSent"));
        QVERIFY(!account.busy());

        otpReply = {429, "{\"code\":429,\"error_code\":\"over_email_send_rate_limit\",\"msg\":\"wait\"}"};
        account.sendCode("lena@example.com");
        QTRY_COMPARE(account.error(), QString("rate_limit"));
        QCOMPARE(account.state(), QString("codeSent"));

        otpReply = {400, "{\"code\":400,\"error_code\":\"email_address_not_authorized\",\"msg\":\"no\"}"};
        account.sendCode("lena@example.com");
        QTRY_COMPARE(account.error(), QString("email_not_authorized"));

        // Checked before anything is sent; each failure is reported, also
        // the same one twice (the screen shows each as a message).
        QTRY_VERIFY(!account.busy());
        const qsizetype sent = server.requests.size();
        QSignalSpy notices(&account, &Account::notice);
        account.sendCode("nope");
        QCOMPARE(account.error(), QString("email_invalid"));
        QCOMPARE(account.errorMessage(), Account::message("email_invalid"));
        account.sendCode("nope");
        QCOMPARE(notices.count(), 2);
        QCOMPARE(notices[1][0].toString(), Account::message("email_invalid"));
        QCOMPARE(notices[1][1].toBool(), true);
        account.verifyCode("12ab");
        QCOMPARE(account.error(), QString("code_wrong"));
        account.clearError();
        QCOMPARE(account.error(), QString());
        QCOMPARE(account.errorMessage(), QString());
        QTest::qWait(50);
        QCOMPARE(server.requests.size(), sent);
    }

    void refreshesAnExpiredSession() {
        QTemporaryDir dir;
        FakeServer server;
        QString refreshed = "a2";
        bool rejectA2 = false, rejectAll = false;
        server.handler = [&](const FakeServer::Request &r) -> FakeServer::Reply {
            if (r.path == "/auth/v1/otp")
                return {200, "{}"};
            if (r.path == "/auth/v1/verify")
                return {200, session("a1", "r1", 0)};
            if (r.path == "/auth/v1/token?grant_type=refresh_token")
                return {200, session(refreshed, "r-" + refreshed)};
            const QString bearer = r.headers.value("authorization");
            if (r.path.startsWith("/rest/") && (rejectAll || (rejectA2 && bearer == "Bearer a2")))
                return {401, "{\"code\":\"PGRST303\",\"message\":\"JWT expired\"}"};
            if (r.path == "/rest/v1/rpc/me")
                return {200, "{\"id\":\"u1\",\"username\":null}"};
            if (r.path == "/rest/v1/rpc/list_friends")
                return {200, "[]"};
            if (r.path == "/rest/v1/rpc/set_username")
                return {200, QJsonDocument(QJsonObject{{"username", r.json().value("new_username")}}).toJson()};
            return {404, "{}"};
        };
        Account account(dir.filePath("account.json"), server.url(), "test-key", "test/pengu");
        signIn(account);

        // Signing in loads the username and friends, but the token has
        // already expired: one refresh serves both calls.
        QTRY_COMPARE(server.paths().count("/rest/v1/rpc/list_friends"), 1);
        QTRY_COMPARE(server.paths().count("/rest/v1/rpc/me"), 1);
        QCOMPARE(server.paths().count("/auth/v1/token?grant_type=refresh_token"), 1);
        for (const FakeServer::Request &r : std::as_const(server.requests)) {
            if (r.path.startsWith("/auth/v1/token"))
                QCOMPARE(r.json(), (QJsonObject{{"refresh_token", "r1"}}));
            if (r.path.startsWith("/rest/")) {
                QCOMPARE(r.headers.value("authorization"), QString("Bearer a2"));
                QCOMPARE(r.headers.value("apikey"), QString("test-key"));
            }
        }

        // A valid token is used as it is.
        QTRY_VERIFY(!account.busy());
        const qsizetype before = server.requests.size();
        account.chooseUsername("lena");
        QTRY_COMPARE(account.username(), QString("lena"));
        QCOMPARE(server.paths().mid(before), QStringList{"/rest/v1/rpc/set_username"});

        // A 401 refreshes once and tries again.
        rejectA2 = true;
        refreshed = "a3";
        const qsizetype second = server.requests.size();
        account.chooseUsername("lena2");
        QTRY_COMPARE(account.username(), QString("lena2"));
        QCOMPARE(server.paths().mid(second), (QStringList{"/rest/v1/rpc/set_username", "/auth/v1/token?grant_type=refresh_token", "/rest/v1/rpc/set_username"}));
        QCOMPARE(server.requests.last().headers.value("authorization"), QString("Bearer a3"));

        // A second 401 is an error, not a loop.
        rejectAll = true;
        const qsizetype third = server.requests.size();
        account.chooseUsername("lena3");
        QTRY_COMPARE(account.error(), QString("server"));
        QTest::qWait(100);
        QCOMPARE(account.username(), QString("lena2"));
        QCOMPARE(server.requests.size(), third + 3);
        QCOMPARE(account.state(), QString("signedIn"));
        QVERIFY(!account.busy());
    }

    void revokedSessionSignsOut() {
        QTemporaryDir dir;
        FakeServer server;
        server.handler = [&](const FakeServer::Request &r) -> FakeServer::Reply {
            if (r.path == "/auth/v1/otp")
                return {200, "{}"};
            if (r.path == "/auth/v1/verify")
                return {200, session("a1", "r1", 0)};
            if (r.path.startsWith("/auth/v1/token"))
                return {400, "{\"code\":400,\"error_code\":\"refresh_token_not_found\",\"msg\":\"Invalid Refresh Token\"}"};
            return {200, "{}"};
        };
        const QString store = dir.filePath("account.json");
        Account account(store, server.url(), "test-key", "test/pengu");
        // Signing in loads the username, which needs a refresh first.
        signIn(account);
        QTRY_COMPARE(account.state(), QString("signedOut"));
        QCOMPARE(account.error(), QString("signed_out"));
        QVERIFY(!account.usernameKnown());
        QVERIFY(!contents(store).contains("r1"));
        QVERIFY(!contents(store).contains("a1"));
        QCOMPARE(account.userId(), QString());
        QVERIFY(!server.paths().contains("/rest/v1/rpc/me"));
    }

    void networkFailureIsReported() {
        QTemporaryDir dir;
        QString url;
        {
            FakeServer closed;
            url = closed.url();
        }
        Account account(dir.filePath("account.json"), url, "test-key", "test/pengu");
        account.sendCode("lena@example.com");
        QVERIFY(account.busy());
        QTRY_COMPARE(account.error(), QString("network"));
        QVERIFY(!account.busy());
        QCOMPARE(account.state(), QString("signedOut"));
    }

    void signOutForgetsTheSession() {
        QTemporaryDir dir;
        FakeServer server;
        server.handler = [](const FakeServer::Request &r) -> FakeServer::Reply {
            if (r.path == "/auth/v1/verify")
                return {200, session("a1", "r1")};
            if (r.path.startsWith("/auth/v1/logout"))
                return {204, ""};
            return {200, "{}"};
        };
        const QString store = dir.filePath("account.json");
        Account account(store, server.url(), "test-key", "test/pengu");
        signIn(account);
        account.signOut();
        QCOMPARE(account.state(), QString("signedOut"));
        QCOMPARE(account.userId(), QString());
        QCOMPARE(account.email(), QString());
        QTRY_VERIFY(server.paths().contains("/auth/v1/logout?scope=local"));
        QCOMPARE(server.requests.last().headers.value("authorization"), QString("Bearer a1"));
        QVERIFY(!contents(store).contains("r1"));
        Account again(store, server.url(), "test-key", "test/pengu");
        QCOMPARE(again.state(), QString("signedOut"));
    }

    void brokenSessionFileIsIgnored() {
        QTemporaryDir dir;
        const QString store = dir.filePath("account.json");
        write(store, "garbage");
        Account account(store, "http://127.0.0.1:9", "test-key", "test/pengu");
        QCOMPARE(account.state(), QString("signedOut"));

        // Without a server address the account stays switched off.
        Account off(dir.filePath("other.json"), "", "", "test/pengu");
        QVERIFY(!off.configured());
        off.sendCode("lena@example.com");
        QCOMPARE(off.state(), QString("signedOut"));
        QVERIFY(!off.busy());

        write(dir.filePath("server.json"), "{\"url\": \" https://abc.supabase.co/ \", \"key\": \"sb_publishable_x\"}");
        QCOMPARE(Account::readServer(dir.filePath("server.json")), qMakePair(QString("https://abc.supabase.co"), QString("sb_publishable_x")));
        QCOMPARE(Account::readServer(dir.filePath("missing.json")), qMakePair(QString(), QString()));
        // The shipped file is valid JSON; empty until the server is set up.
        QFile shipped(":/data/server.json");
        QVERIFY(shipped.open(QIODevice::ReadOnly));
        QVERIFY(QJsonDocument::fromJson(shipped.readAll()).isObject());
    }

    void everyAccountErrorHasItsOwnMessage() {
        const QStringList codes{"network", "email_invalid", "email_not_authorized", "rate_limit",
                                "code_wrong", "signed_out", "username_invalid", "username_taken",
                                "no_username", "code_invalid", "own_code", "not_a_code"};
        const QString fallback = Account::message("server");
        QSet<QString> seen{fallback};
        for (const QString &code : codes) {
            const QString text = Account::message(code);
            QVERIFY2(!seen.contains(text), qPrintable(code));
            seen.insert(text);
        }
        QCOMPARE(Account::message("something_new"), fallback);
    }

    void scannedTextIsChecked() {
        const QString code = "0123456789abcdef0123456789abcdef";
        QCOMPARE(Account::friendLinkFor("test/pengu", code), friendLink(code));
        QCOMPARE(Account::parseFriendCode(friendLink(code)), code);
        QCOMPARE(Account::parseFriendCode(code), code);
        QCOMPARE(Account::parseFriendCode("  " + code.toUpper() + "\n"), code);
        QCOMPARE(Account::parseFriendCode("https://example.com"), QString());
        QCOMPARE(Account::parseFriendCode("hello"), QString());
        QCOMPARE(Account::parseFriendCode(QString()), QString());
        QCOMPARE(Account::parseFriendCode(code.left(31)), QString());
        QCOMPARE(Account::parseFriendCode(friendLink(code + "0")), QString());
        QCOMPARE(Account::parseFriendCode(friendLink("0123456789abcdef0123456789abcdeg")), QString());

        QTemporaryDir dir;
        FakeServer server;
        QHash<QString, FakeServer::Reply> replies;
        serve(server, replies);
        Account account(dir.filePath("account.json"), server.url(), "test-key", "test/pengu");
        signIn(account);
        QTRY_COMPARE(server.paths().count("/rest/v1/rpc/list_friends"), 1);
        const qsizetype sent = server.requests.size();
        account.addFriend("hello");
        QCOMPARE(account.error(), QString("not_a_code"));
        QTest::qWait(50);
        QCOMPARE(server.requests.size(), sent);
    }

    void usernameIsChosen() {
        QTemporaryDir dir;
        FakeServer server;
        QHash<QString, FakeServer::Reply> replies;
        replies["/rest/v1/rpc/me"] = {200, "{\"id\":\"u1\",\"username\":null}"};
        replies["/rest/v1/rpc/list_friends"] = {200, "[]"};
        replies["/rest/v1/rpc/set_username"] = {200, "{\"username\":\"lena\"}"};
        serve(server, replies);
        const QString store = dir.filePath("account.json");
        Account account(store, server.url(), "test-key", "test/pengu");
        signIn(account);
        // Signing in loads the username and the friends.
        QTRY_VERIFY(server.paths().contains("/rest/v1/rpc/list_friends"));
        QVERIFY(server.paths().contains("/rest/v1/rpc/me"));
        QCOMPARE(account.username(), QString());

        QSignalSpy saved(&account, &Account::usernameSaved);
        account.chooseUsername(" Lena ");
        QTRY_COMPARE(account.username(), QString("lena"));
        QCOMPARE(saved.count(), 1);
        QCOMPARE(server.requests.last().path, QString("/rest/v1/rpc/set_username"));
        QCOMPARE(server.requests.last().json(), (QJsonObject{{"new_username", "lena"}}));
        QCOMPARE(Account(store, server.url(), "test-key", "test/pengu").username(), QString("lena"));

        QTRY_VERIFY(!account.busy());
        const qsizetype sent = server.requests.size();
        account.chooseUsername("ab");
        QCOMPARE(account.error(), QString("username_invalid"));
        account.chooseUsername("lena-1");
        QCOMPARE(account.error(), QString("username_invalid"));
        QTest::qWait(50);
        QCOMPARE(server.requests.size(), sent);

        replies["/rest/v1/rpc/set_username"] = {400, "{\"code\":\"P0001\",\"message\":\"username_taken\",\"details\":null,\"hint\":null}"};
        account.chooseUsername("max");
        QTRY_COMPARE(account.error(), QString("username_taken"));
        QCOMPARE(account.username(), QString("lena"));
        QCOMPARE(saved.count(), 1);
    }

    void friendCodeBecomesALink() {
        QTemporaryDir dir;
        FakeServer server;
        QHash<QString, FakeServer::Reply> replies;
        replies["/rest/v1/rpc/me"] = {200, "{\"id\":\"u1\",\"username\":\"lena\"}"};
        replies["/rest/v1/rpc/list_friends"] = {200, "[]"};
        replies["/rest/v1/rpc/create_friend_code"] = {200, "{\"code\":\"0123456789abcdef0123456789abcdef\",\"expires_at\":\"2026-12-10T12:10:00.123456+00:00\"}"};
        serve(server, replies);
        Account account(dir.filePath("account.json"), server.url(), "test-key", "test/pengu");
        signIn(account);
        QTRY_COMPARE(account.username(), QString("lena"));
        QCOMPARE(account.friendLink(), QString());

        account.newFriendCode();
        QTRY_COMPARE(account.friendLink(), friendLink("0123456789abcdef0123456789abcdef"));
        QCOMPARE(account.friendCodeExpires().toSecsSinceEpoch(),
                 QDateTime(QDate(2026, 12, 10), QTime(12, 10), QTimeZone::UTC).toSecsSinceEpoch());

        account.signOut();
        QCOMPARE(account.friendLink(), QString());
        QCOMPARE(account.username(), QString());
    }

    void scanningAddsAFriend() {
        QTemporaryDir dir;
        FakeServer server;
        QHash<QString, FakeServer::Reply> replies;
        replies["/rest/v1/rpc/me"] = {200, "{\"id\":\"u1\",\"username\":\"max\"}"};
        replies["/rest/v1/rpc/list_friends"] = {200, "[]"};
        replies["/rest/v1/rpc/redeem_friend_code"] = {200, "{\"id\":\"u2\",\"username\":\"lena\",\"added\":true}"};
        serve(server, replies);
        Account account(dir.filePath("account.json"), server.url(), "test-key", "test/pengu");
        signIn(account);
        QTRY_COMPARE(account.username(), QString("max"));
        QTRY_VERIFY(!account.busy());

        replies["/rest/v1/rpc/list_friends"] = {200, "[{\"id\":\"u2\",\"username\":\"lena\",\"since\":\"2026-12-10T12:00:00+00:00\"}]"};
        QSignalSpy added(&account, &Account::friendAdded);
        QSignalSpy announced(&account, &Account::newFriends);
        QSignalSpy notices(&account, &Account::notice);
        const QString code = "0123456789abcdef0123456789abcdef";
        account.addFriend(friendLink(code));
        QTRY_COMPARE(added.count(), 1);
        QCOMPARE(added[0][0].toString(), QString("lena"));
        QCOMPARE(added[0][1].toBool(), true);
        QCOMPARE(notices.count(), 1);
        QCOMPARE(notices[0][0].toString(), QString("You and lena are friends now."));
        QCOMPARE(notices[0][1].toBool(), false);
        const auto redeem = std::find_if(server.requests.begin(), server.requests.end(), [](const FakeServer::Request &r) {
            return r.path == "/rest/v1/rpc/redeem_friend_code";
        });
        QVERIFY(redeem != server.requests.end());
        QCOMPARE(redeem->json(), (QJsonObject{{"friend_code", code}}));
        QTRY_COMPARE(account.friends().size(), 1);
        QCOMPARE(account.friends()[0].toMap().value("username").toString(), QString("lena"));
        QCOMPARE(account.friends()[0].toMap().value("id").toString(), QString("u2"));
        // The friend you just scanned is not announced a second time.
        QTest::qWait(100);
        QCOMPARE(announced.count(), 0);

        replies["/rest/v1/rpc/redeem_friend_code"] = {400, "{\"code\":\"P0001\",\"message\":\"own_code\"}"};
        account.addFriend(friendLink(code));
        QTRY_COMPARE(account.error(), QString("own_code"));
        replies["/rest/v1/rpc/redeem_friend_code"] = {400, "{\"code\":\"P0001\",\"message\":\"code_invalid\"}"};
        account.addFriend(code);
        QTRY_COMPARE(account.error(), QString("code_invalid"));
        QCOMPARE(added.count(), 1);
    }

    void newFriendsAreAnnounced() {
        QTemporaryDir dir;
        FakeServer server;
        QHash<QString, FakeServer::Reply> replies;
        replies["/rest/v1/rpc/me"] = {200, "{\"id\":\"u1\",\"username\":\"lena\"}"};
        replies["/rest/v1/rpc/list_friends"] = {200, "[{\"id\":\"u3\",\"username\":\"carl\"}]"};
        serve(server, replies);
        const QString store = dir.filePath("account.json");
        Account account(store, server.url(), "test-key", "test/pengu");
        QSignalSpy announced(&account, &Account::newFriends);
        signIn(account);
        // The first list after signing in is not news.
        QTRY_COMPARE(account.friends().size(), 1);
        QCOMPARE(announced.count(), 0);

        replies["/rest/v1/rpc/list_friends"] = {200, "[{\"id\":\"u3\",\"username\":\"carl\"},{\"id\":\"u2\",\"username\":\"max\"}]"};
        account.refreshFriends();
        QTRY_COMPARE(account.friends().size(), 2);
        QCOMPARE(announced.count(), 1);
        QCOMPARE(announced[0][0].toStringList(), QStringList{"max"});
        // Kept for showing the list before the server answers.
        QCOMPARE(Account(store, server.url(), "test-key", "test/pengu").friends().size(), 2);

        replies["/rest/v1/rpc/list_friends"] = {200, "[{\"id\":\"u2\",\"username\":\"max\"}]"};
        account.refreshFriends();
        QTRY_COMPARE(account.friends().size(), 1);
        QCOMPARE(announced.count(), 1);
    }

    void removingAFriend() {
        QTemporaryDir dir;
        FakeServer server;
        QHash<QString, FakeServer::Reply> replies;
        replies["/rest/v1/rpc/me"] = {200, "{\"id\":\"u1\",\"username\":\"lena\"}"};
        replies["/rest/v1/rpc/list_friends"] = {200, "[{\"id\":\"u2\",\"username\":\"max\"},{\"id\":\"u3\",\"username\":\"carl\"}]"};
        replies["/rest/v1/rpc/remove_friend"] = {204, ""};
        serve(server, replies);
        Account account(dir.filePath("account.json"), server.url(), "test-key", "test/pengu");
        signIn(account);
        QTRY_COMPARE(account.friends().size(), 2);
        account.removeFriend("u2");
        QTRY_COMPARE(account.friends().size(), 1);
        QCOMPARE(account.friends()[0].toMap().value("username").toString(), QString("carl"));
        QCOMPARE(server.requests.last().json(), (QJsonObject{{"friend_id", "u2"}}));
    }

    void deletingTheAccountSignsOut() {
        QTemporaryDir dir;
        FakeServer server;
        QHash<QString, FakeServer::Reply> replies;
        replies["/rest/v1/rpc/me"] = {200, "{\"id\":\"u1\",\"username\":\"lena\"}"};
        replies["/rest/v1/rpc/list_friends"] = {200, "[{\"id\":\"u2\",\"username\":\"max\"}]"};
        replies["/rest/v1/rpc/delete_account"] = {500, "{\"message\":\"boom\"}"};
        serve(server, replies);
        const QString store = dir.filePath("account.json");
        Account account(store, server.url(), "test-key", "test/pengu");
        QSignalSpy deleted(&account, &Account::accountDeleted);
        signIn(account);
        QTRY_COMPARE(account.friends().size(), 1);

        // A failure keeps the account.
        account.deleteAccount();
        QTRY_COMPARE(account.error(), QString("server"));
        QCOMPARE(account.state(), QString("signedIn"));
        QCOMPARE(deleted.count(), 0);

        replies["/rest/v1/rpc/delete_account"] = {204, ""};
        account.deleteAccount();
        QTRY_COMPARE(account.state(), QString("signedOut"));
        QCOMPARE(deleted.count(), 1);
        QCOMPARE(account.friends().size(), 0);
        QVERIFY(!contents(store).contains("r1"));
        QVERIFY(!contents(store).contains("max"));
    }

    void onlyARevokedSessionSignsOut() {
        // A rate limit or a restricted project is no reason to sign out.
        QTemporaryDir dir;
        FakeServer server;
        FakeServer::Reply refreshReply{429, "{\"code\":429,\"error_code\":\"over_request_rate_limit\",\"msg\":\"slow down\"}"};
        server.handler = [&](const FakeServer::Request &r) -> FakeServer::Reply {
            if (r.path == "/auth/v1/otp")
                return {200, "{}"};
            if (r.path == "/auth/v1/verify")
                return {200, session("a1", "r1", 0)};
            if (r.path.startsWith("/auth/v1/token"))
                return refreshReply;
            return {200, "{}"};
        };
        const QString store = dir.filePath("account.json");
        Account account(store, server.url(), "test-key", "test/pengu");
        signIn(account);
        QTRY_VERIFY(server.paths().contains("/auth/v1/token?grant_type=refresh_token"));
        QTRY_VERIFY(!account.busy());

        account.chooseUsername("lena");
        QTRY_COMPARE(account.error(), QString("rate_limit"));
        QCOMPARE(account.state(), QString("signedIn"));
        QVERIFY(contents(store).contains("r1"));

        refreshReply = {402, "{\"message\":\"project restricted\"}"};
        account.chooseUsername("lena");
        QTRY_COMPARE(account.error(), QString("server"));
        QCOMPARE(account.state(), QString("signedIn"));
        QVERIFY(contents(store).contains("r1"));
    }

    void usernameIsKnownOnlyOnceLoaded() {
        QTemporaryDir dir;
        FakeServer server;
        QHash<QString, FakeServer::Reply> replies;
        replies["/rest/v1/rpc/me"] = {500, "{\"message\":\"boom\"}"};
        replies["/rest/v1/rpc/list_friends"] = {200, "[]"};
        serve(server, replies);
        const QString store = dir.filePath("account.json");
        Account account(store, server.url(), "test-key", "test/pengu");
        signIn(account);
        // Not loaded (yet, or it failed): not the same as having none, so
        // the screen doesn't ask for a new name.
        QVERIFY(!account.usernameKnown());
        QTRY_VERIFY(server.paths().contains("/rest/v1/rpc/me"));
        QTest::qWait(100);
        QVERIFY(!account.usernameKnown());

        replies["/rest/v1/rpc/me"] = {200, "{\"id\":\"u1\",\"username\":null}"};
        account.refresh();
        QTRY_VERIFY(account.usernameKnown());
        QCOMPARE(account.username(), QString());

        replies["/rest/v1/rpc/me"] = {200, "{\"id\":\"u1\",\"username\":\"lena\"}"};
        account.refresh();
        QTRY_COMPARE(account.username(), QString("lena"));
        // Kept across restarts.
        QVERIFY(Account(store, server.url(), "test-key", "test/pengu").usernameKnown());

        // An answer that isn't about this user changes nothing.
        replies["/rest/v1/rpc/me"] = {200, "[]"};
        account.refresh();
        QTest::qWait(150);
        replies["/rest/v1/rpc/me"] = {200, "{\"id\":\"someone-else\",\"username\":null}"};
        account.refresh();
        QTest::qWait(150);
        QCOMPARE(account.username(), QString("lena"));
        QVERIFY(account.usernameKnown());
    }
};

int runAccountTests(int argc, char *argv[]) {
    AccountTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "account_tests.moc"
