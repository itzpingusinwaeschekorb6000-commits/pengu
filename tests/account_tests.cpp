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

    static QByteArray session(const QString &access, const QString &refresh, int expiresIn = 3600) {
        const QJsonObject user{{"id", "u1"}, {"email", "lena@example.com"}};
        return QJsonDocument(QJsonObject{{"access_token", access}, {"token_type", "bearer"},
                                         {"refresh_token", refresh}, {"expires_in", expiresIn},
                                         {"user", user}}).toJson(QJsonDocument::Compact);
    }

    static void signIn(Account &account) {
        account.sendCode("lena@example.com");
        QTRY_COMPARE(account.state(), Account::CodeSent);
        account.verifyCode("123456");
        QTRY_COMPARE(account.state(), Account::SignedIn);
    }

    static QByteArray contents(const QString &path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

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
        QCOMPARE(account.state(), Account::SignedOut);

        account.sendCode("Lena@Example.com ");
        QTRY_COMPARE(account.state(), Account::CodeSent);
        QCOMPARE(account.pendingEmail(), QString("lena@example.com"));
        QCOMPARE(server.requests.size(), 1);
        const FakeServer::Request otp = server.requests[0];
        QCOMPARE(otp.method, QString("POST"));
        QCOMPARE(otp.path, QString("/auth/v1/otp"));
        QCOMPARE(otp.headers.value("apikey"), QString("test-key"));
        QVERIFY(!otp.headers.contains("authorization"));
        QCOMPARE(otp.json(), (QJsonObject{{"email", "lena@example.com"}, {"create_user", true}}));

        account.verifyCode(" 123 456 ");
        QTRY_COMPARE(account.state(), Account::SignedIn);
        const FakeServer::Request verify = server.requests[1];
        QCOMPARE(verify.path, QString("/auth/v1/verify"));
        QCOMPARE(verify.json(), (QJsonObject{{"type", "email"}, {"email", "lena@example.com"}, {"token", "123456"}}));
        QCOMPARE(account.userId(), QString("u1"));
        QCOMPARE(account.email(), QString("lena@example.com"));
        QVERIFY(!account.busy());
        QCOMPARE(account.error(), Account::Error::None);

        Account again(store, server.url(), "test-key", "test/pengu");
        QCOMPARE(again.state(), Account::SignedIn);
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
        QTRY_COMPARE(account.state(), Account::CodeSent);

        account.verifyCode("654321");
        QTRY_COMPARE(account.error(), Account::Error::CodeWrong);
        QCOMPARE(account.state(), Account::CodeSent);
        QVERIFY(!account.busy());

        otpReply = {429, "{\"code\":429,\"error_code\":\"over_email_send_rate_limit\",\"msg\":\"wait\"}"};
        account.sendCode("lena@example.com");
        QTRY_COMPARE(account.error(), Account::Error::RateLimit);
        QCOMPARE(account.state(), Account::CodeSent);

        otpReply = {400, "{\"code\":400,\"error_code\":\"email_address_not_authorized\",\"msg\":\"no\"}"};
        account.sendCode("lena@example.com");
        QTRY_COMPARE(account.error(), Account::Error::EmailNotAuthorized);

        QTRY_VERIFY(!account.busy());
        const qsizetype sent = server.requests.size();
        QSignalSpy notices(&account, &Account::notice);
        account.sendCode("nope");
        QCOMPARE(account.error(), Account::Error::EmailInvalid);
        QCOMPARE(account.errorMessage(), Account::message(Account::Error::EmailInvalid));
        account.sendCode("nope");
        QCOMPARE(notices.count(), 2);
        QCOMPARE(notices[1][0].toString(), Account::message(Account::Error::EmailInvalid));
        QCOMPARE(notices[1][1].toBool(), true);
        account.verifyCode("12ab");
        QCOMPARE(account.error(), Account::Error::CodeWrong);
        account.clearError();
        QCOMPARE(account.error(), Account::Error::None);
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

        QTRY_VERIFY(!account.busy());
        const qsizetype before = server.requests.size();
        account.chooseUsername("lena");
        QTRY_COMPARE(account.username(), QString("lena"));
        QCOMPARE(server.paths().mid(before), QStringList{"/rest/v1/rpc/set_username"});

        rejectA2 = true;
        refreshed = "a3";
        const qsizetype second = server.requests.size();
        account.chooseUsername("lena2");
        QTRY_COMPARE(account.username(), QString("lena2"));
        QCOMPARE(server.paths().mid(second), (QStringList{"/rest/v1/rpc/set_username", "/auth/v1/token?grant_type=refresh_token", "/rest/v1/rpc/set_username"}));
        QCOMPARE(server.requests.last().headers.value("authorization"), QString("Bearer a3"));

        rejectAll = true;
        const qsizetype third = server.requests.size();
        account.chooseUsername("lena3");
        QTRY_COMPARE(account.error(), Account::Error::Server);
        QTest::qWait(100);
        QCOMPARE(account.username(), QString("lena2"));
        QCOMPARE(server.requests.size(), third + 3);
        QCOMPARE(account.state(), Account::SignedIn);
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
        signIn(account);
        QTRY_COMPARE(account.state(), Account::SignedOut);
        QCOMPARE(account.error(), Account::Error::SignedOut);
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
        QTRY_COMPARE(account.error(), Account::Error::Network);
        QVERIFY(!account.busy());
        QCOMPARE(account.state(), Account::SignedOut);
    }

    void pausedServerIsNamed() {
        QTemporaryDir dir;
        FakeServer server;
        const FakeServer::Reply paused{540, "{\"message\":\"Project paused\"}"};
        bool pausedNow = true;
        int expiresIn = 3600;
        server.handler = [&](const FakeServer::Request &r) -> FakeServer::Reply {
            if (pausedNow)
                return paused;
            if (r.path == "/auth/v1/verify")
                return {200, session("a1", "r1", expiresIn)};
            return {200, "{}"};
        };
        Account account(dir.filePath("account.json"), server.url(), "test-key", "test/pengu");
        account.sendCode("lena@example.com");
        QTRY_COMPARE(account.error(), Account::Error::ServerPaused);

        pausedNow = false;
        signIn(account);
        QTRY_VERIFY(!account.busy());
        pausedNow = true;
        account.chooseUsername("lena");
        QTRY_COMPARE(account.error(), Account::Error::ServerPaused);
        QVERIFY(!account.busy());

        QTemporaryDir otherDir;
        pausedNow = false;
        expiresIn = 0;
        Account expired(otherDir.filePath("account.json"), server.url(), "test-key", "test/pengu");
        signIn(expired);
        QTRY_VERIFY(!expired.busy());
        pausedNow = true;
        expired.chooseUsername("lena");
        QTRY_COMPARE(expired.error(), Account::Error::ServerPaused);
        QCOMPARE(expired.state(), Account::SignedIn);
    }

    void silentServerTimesOut() {
        QTemporaryDir dir;
        FakeServer server;
        server.handler = [](const FakeServer::Request &r) -> FakeServer::Reply {
            if (r.path == "/auth/v1/verify")
                return {200, session("a1", "r1")};
            return {200, "{}"};
        };
        Account account(dir.filePath("account.json"), server.url(), "test-key", "test/pengu");
        account.setRequestTimeout(300);
        signIn(account);
        QTRY_VERIFY(!account.busy());

        server.silent = true;
        account.chooseUsername("lena");
        QVERIFY(account.busy());
        QTRY_COMPARE(account.error(), Account::Error::Network);
        QVERIFY(!account.busy());
        QCOMPARE(account.state(), Account::SignedIn);

        account.signOut();
        account.sendCode("lena@example.com");
        QVERIFY(account.busy());
        QTRY_COMPARE(account.error(), Account::Error::Network);
        QVERIFY(!account.busy());
        QCOMPARE(account.state(), Account::SignedOut);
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
        QCOMPARE(account.state(), Account::SignedOut);
        QCOMPARE(account.userId(), QString());
        QCOMPARE(account.email(), QString());
        QTRY_VERIFY(server.paths().contains("/auth/v1/logout?scope=local"));
        QCOMPARE(server.requests.last().headers.value("authorization"), QString("Bearer a1"));
        QVERIFY(!contents(store).contains("r1"));
        Account again(store, server.url(), "test-key", "test/pengu");
        QCOMPARE(again.state(), Account::SignedOut);
    }

    void signOutEndsAnExpiredLoginToo() {
        QTemporaryDir dir;
        FakeServer server;
        server.handler = [](const FakeServer::Request &r) -> FakeServer::Reply {
            if (r.path == "/auth/v1/verify")
                return {200, session("a1", "r1")};
            if (r.path.startsWith("/auth/v1/token"))
                return {200, session("a2", "r2")};
            if (r.path.startsWith("/auth/v1/logout"))
                return r.headers.value("authorization") == "Bearer a2"
                    ? FakeServer::Reply{204, ""}
                    : FakeServer::Reply{401, "{\"code\":401,\"error_code\":\"bad_jwt\",\"msg\":\"token is expired\"}"};
            return {200, "{}"};
        };
        Account account(dir.filePath("account.json"), server.url(), "test-key", "test/pengu");
        signIn(account);
        QTRY_VERIFY(server.paths().contains("/rest/v1/rpc/me") && server.paths().contains("/rest/v1/rpc/list_friends"));
        QTest::qWait(50);
        const qsizetype before = server.requests.size();

        account.signOut();
        QCOMPARE(account.state(), Account::SignedOut);
        QTRY_COMPARE(server.requests.size(), before + 3);
        QCOMPARE(server.paths().mid(before), (QStringList{"/auth/v1/logout?scope=local",
                                                          "/auth/v1/token?grant_type=refresh_token",
                                                          "/auth/v1/logout?scope=local"}));
        QCOMPARE(server.requests[before + 1].json(), (QJsonObject{{"refresh_token", "r1"}}));
        QCOMPARE(server.requests.last().headers.value("authorization"), QString("Bearer a2"));
        QTest::qWait(100);
        QCOMPARE(server.requests.size(), before + 3);
        QCOMPARE(account.state(), Account::SignedOut);
        QCOMPARE(account.error(), Account::Error::None);
    }

    void brokenSessionFileIsIgnored() {
        QTemporaryDir dir;
        const QString store = dir.filePath("account.json");
        write(store, "garbage");
        Account account(store, "http://127.0.0.1:9", "test-key", "test/pengu");
        QCOMPARE(account.state(), Account::SignedOut);

        Account off(dir.filePath("other.json"), "", "", "test/pengu");
        QVERIFY(!off.configured());
        off.sendCode("lena@example.com");
        QCOMPARE(off.state(), Account::SignedOut);
        QVERIFY(!off.busy());

        write(dir.filePath("server.json"), "{\"url\": \" https://abc.supabase.co/ \", \"key\": \"sb_publishable_x\"}");
        QCOMPARE(Account::readServer(dir.filePath("server.json")), qMakePair(QString("https://abc.supabase.co"), QString("sb_publishable_x")));
        QCOMPARE(Account::readServer(dir.filePath("missing.json")), qMakePair(QString(), QString()));
        QFile shipped(":/data/server.json");
        QVERIFY(shipped.open(QIODevice::ReadOnly));
        QVERIFY(QJsonDocument::fromJson(shipped.readAll()).isObject());
    }

    void everyAccountErrorHasItsOwnMessage() {
        const QMetaEnum errors = QMetaEnum::fromType<Account::Error>();
        QSet<QString> seen;
        for (int i = 0; i < errors.keyCount(); ++i) {
            const auto error = Account::Error(errors.value(i));
            const QString text = Account::message(error);
            QCOMPARE(text.isEmpty(), error == Account::Error::None);
            QVERIFY2(!seen.contains(text), errors.key(i));
            seen.insert(text);
        }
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
        QCOMPARE(account.error(), Account::Error::NotACode);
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
        QCOMPARE(account.error(), Account::Error::UsernameInvalid);
        account.chooseUsername("lena-1");
        QCOMPARE(account.error(), Account::Error::UsernameInvalid);
        QTest::qWait(50);
        QCOMPARE(server.requests.size(), sent);

        replies["/rest/v1/rpc/set_username"] = {400, "{\"code\":\"P0001\",\"message\":\"username_taken\",\"details\":null,\"hint\":null}"};
        account.chooseUsername("max");
        QTRY_COMPARE(account.error(), Account::Error::UsernameTaken);
        QCOMPARE(account.username(), QString("lena"));
        QCOMPARE(saved.count(), 1);
    }

    void friendCodeBecomesALink() {
        QTemporaryDir dir;
        FakeServer server;
        QHash<QString, FakeServer::Reply> replies;
        replies["/rest/v1/rpc/me"] = {200, "{\"id\":\"u1\",\"username\":\"lena\"}"};
        replies["/rest/v1/rpc/list_friends"] = {200, "[]"};
        replies["/rest/v1/rpc/create_friend_code"] = {200, "{\"code\":\"0123456789abcdef0123456789abcdef\",\"expires_at\":\"2026-12-10T12:10:00.123456+00:00\",\"expires_in\":600}"};
        serve(server, replies);
        Account account(dir.filePath("account.json"), server.url(), "test-key", "test/pengu");
        signIn(account);
        QTRY_COMPARE(account.username(), QString("lena"));
        QCOMPARE(account.friendLink(), QString());
        QCOMPARE(account.friendCodeSecondsLeft(), 0);

        account.newFriendCode();
        QTRY_COMPARE(account.friendLink(), friendLink("0123456789abcdef0123456789abcdef"));
        QVERIFY(account.friendCodeSecondsLeft() > 290 && account.friendCodeSecondsLeft() <= 300);

        account.signOut();
        QCOMPARE(account.friendLink(), QString());
        QCOMPARE(account.friendCodeSecondsLeft(), 0);
        QCOMPARE(account.username(), QString());
    }

    void shownFriendCodeIsRenewedBeforeItExpires() {
        QTemporaryDir dir;
        FakeServer server;
        QHash<QString, FakeServer::Reply> replies;
        replies["/rest/v1/rpc/me"] = {200, "{\"id\":\"u1\",\"username\":\"lena\"}"};
        replies["/rest/v1/rpc/list_friends"] = {200, "[]"};
        replies["/rest/v1/rpc/create_friend_code"] = {200, "{\"code\":\"0123456789abcdef0123456789abcdef\",\"expires_at\":\"2000-01-01T00:00:00+00:00\",\"expires_in\":4}"};
        serve(server, replies);
        Account account(dir.filePath("account.json"), server.url(), "test-key", "test/pengu");
        signIn(account);
        QTRY_COMPARE(account.username(), QString("lena"));
        const auto count = [&](const QString &path) { return server.paths().count(path); };

        account.showFriendCode();
        QTRY_COMPARE(count("/rest/v1/rpc/create_friend_code"), 1);
        QTRY_COMPARE(account.friendCodeSecondsLeft(), 1);
        QTRY_COMPARE(count("/rest/v1/rpc/create_friend_code"), 2);
        QTest::qWait(1000);
        QCOMPARE(count("/rest/v1/rpc/create_friend_code"), 2);
        const int friendLists = count("/rest/v1/rpc/list_friends");
        QTRY_VERIFY_WITH_TIMEOUT(count("/rest/v1/rpc/list_friends") > friendLists, 6000);

        account.hideFriendCode();
        QTest::qWait(100);
        const qsizetype hidden = server.requests.size();
        QTest::qWait(2500);
        QCOMPARE(server.requests.size(), hidden);

        const int codes = count("/rest/v1/rpc/create_friend_code");
        account.showFriendCode();
        QTRY_COMPARE(count("/rest/v1/rpc/create_friend_code"), codes + 1);
        account.signOut();
        QTest::qWait(100);
        const qsizetype signedOut = server.requests.size();
        QTest::qWait(2500);
        QCOMPARE(server.requests.size(), signedOut);
        QCOMPARE(account.friendCodeSecondsLeft(), 0);
    }

    void failedFriendCodeIsRetriedLater() {
        QTemporaryDir dir;
        FakeServer server;
        QHash<QString, FakeServer::Reply> replies;
        replies["/rest/v1/rpc/me"] = {200, "{\"id\":\"u1\",\"username\":\"lena\"}"};
        replies["/rest/v1/rpc/list_friends"] = {200, "[]"};
        replies["/rest/v1/rpc/create_friend_code"] = {500, "{}"};
        serve(server, replies);
        Account account(dir.filePath("account.json"), server.url(), "test-key", "test/pengu");
        signIn(account);
        QTRY_COMPARE(account.username(), QString("lena"));

        account.showFriendCode();
        QTRY_COMPARE(account.error(), Account::Error::Server);
        QTest::qWait(2500);
        QCOMPARE(server.paths().count("/rest/v1/rpc/create_friend_code"), 1);
        account.hideFriendCode();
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
        QTest::qWait(100);
        QCOMPARE(announced.count(), 0);

        replies["/rest/v1/rpc/redeem_friend_code"] = {400, "{\"code\":\"P0001\",\"message\":\"own_code\"}"};
        account.addFriend(friendLink(code));
        QTRY_COMPARE(account.error(), Account::Error::OwnCode);
        replies["/rest/v1/rpc/redeem_friend_code"] = {400, "{\"code\":\"P0001\",\"message\":\"code_invalid\"}"};
        account.addFriend(code);
        QTRY_COMPARE(account.error(), Account::Error::CodeInvalid);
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
        QTRY_COMPARE(account.friends().size(), 1);
        QCOMPARE(announced.count(), 0);

        replies["/rest/v1/rpc/list_friends"] = {200, "[{\"id\":\"u3\",\"username\":\"carl\"},{\"id\":\"u2\",\"username\":\"max\"}]"};
        account.refreshFriends();
        QTRY_COMPARE(account.friends().size(), 2);
        QCOMPARE(announced.count(), 1);
        QCOMPARE(announced[0][0].toStringList(), QStringList{"max"});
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

        account.deleteAccount();
        QTRY_COMPARE(account.error(), Account::Error::Server);
        QCOMPARE(account.state(), Account::SignedIn);
        QCOMPARE(deleted.count(), 0);

        replies["/rest/v1/rpc/delete_account"] = {204, ""};
        account.deleteAccount();
        QTRY_COMPARE(account.state(), Account::SignedOut);
        QCOMPARE(deleted.count(), 1);
        QCOMPARE(account.friends().size(), 0);
        QVERIFY(!contents(store).contains("r1"));
        QVERIFY(!contents(store).contains("max"));
    }

    void onlyARevokedSessionSignsOut() {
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
        QTRY_COMPARE(account.error(), Account::Error::RateLimit);
        QCOMPARE(account.state(), Account::SignedIn);
        QVERIFY(contents(store).contains("r1"));

        refreshReply = {402, "{\"message\":\"project restricted\"}"};
        account.chooseUsername("lena");
        QTRY_COMPARE(account.error(), Account::Error::Server);
        QCOMPARE(account.state(), Account::SignedIn);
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
        QVERIFY(Account(store, server.url(), "test-key", "test/pengu").usernameKnown());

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
