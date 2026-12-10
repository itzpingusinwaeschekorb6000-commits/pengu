# Account + friends by QR code Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Email sign-in with a username, and friends added by scanning a QR code, on a Supabase server.

**Architecture:** Supabase holds accounts (Auth, email OTP) and three tables reached only
through `security definer` SQL functions. Pengu gets an `Account` QObject that talks raw
HTTP to Supabase (like `Updater` talks to GitHub), a `QrCode` QML item, an Android-only
`Scanner` bridge to Google's code scanner, and a "Friends" tab.

**Tech Stack:** C++17, Qt 6.12 (Quick, Network, Test), QML, Java (Android), Postgres/Supabase SQL,
Nayuki qrcodegen (MIT, vendored), `com.google.android.gms:play-services-code-scanner:16.1.0`.

**Spec:** `docs/superpowers/specs/2026-12-10-account-friends-design.md`

## Global Constraints

- Pengu works fully without an account; an empty `src/data/server.json` disables only the Friends features.
- Username: 3–20 characters `^[a-z0-9_]{3,20}$`, stored lowercase, unique.
- Friend code: 32 lowercase hex characters, valid 10 minutes; the app renews it every 5 minutes while shown.
- QR text: `https://github.com/<REPO>/releases/latest#pengu-friend=<code>`; parsing reads only `pengu-friend=<code>`.
- Tokens live only in `account.json` next to `pengu.json`, permissions 0600, excluded from Android backup; never in `pengu.json`.
- Every user-visible string goes through `qsTr`/`tr` and has a German entry in `src/i18n/de.json` (enforced by `everyStringIsTranslatedToGerman`).
- No pushes to `main`: every push publishes a release to the friends' phones.

## Review Focus

- Access token expired while the app was closed for a day → the first call refreshes silently, the user stays signed in. (Task 3: `refreshesAnExpiredSession`)
- Refresh token revoked (signed out elsewhere, account deleted) → signed out locally with a clear message, no loop. (Task 3: `revokedSessionSignsOut`)
- Scanning a random QR code (a URL, plain text, an old expired Pengu code) → a specific message, no crash, no request for non-Pengu text. (Task 4: `scannedTextIsChecked`, SQL `expired code`)
- The server answers slowly or not at all (Supabase project paused) → "no connection" error after the timeout, buttons usable again. (Task 3: `networkFailureIsReported`)
- Corrupt or foreign `account.json` → treated as signed out, Pengu starts. (Task 3: `brokenSessionFileIsIgnored`)

---

### Task 1: Server schema and its tests

**Files:**
- Create: `server/schema.sql`, `server/test/auth-stub.sql`, `server/test/tests.sql`, `server/test/run`

**Interfaces:**
- Produces (called by the app as `POST /rest/v1/rpc/<name>` with these JSON argument names):
  `me() → json {id, username|null}`, `set_username(new_username text) → json {username}`,
  `create_friend_code() → json {code, expires_at}`, `redeem_friend_code(friend_code text) → json {id, username, added}`,
  `list_friends() → setof (id uuid, username text, since timestamptz)` ordered by username,
  `remove_friend(friend_id uuid) → void`, `delete_account() → void`.
  Errors are `raise exception '<code>'` with codes `not_signed_in`, `username_invalid`, `username_taken`,
  `no_username`, `code_invalid`, `own_code`.

- [ ] **Step 1: Auth stub** mimicking Supabase: roles `anon`, `authenticated`; schema `auth` with `auth.users(id uuid pk default gen_random_uuid(), email text)`; `auth.uid()` reading `current_setting('request.jwt.claim.sub', true)`; Supabase's default grants (`alter default privileges in schema public grant all on tables/functions to anon, authenticated`).
- [ ] **Step 2: Tests first** in `tests.sql`, each a `do $$ … $$` block that raises on failure, switching users with `set role authenticated; set request.jwt.claim.sub = '<uuid>'`:
  no username → `create_friend_code` fails `no_username`; bad names (`ab`, `Has Space`, 21 chars) → `username_invalid`; `"  Lena "` stored as `lena`; second user taking `LENA` → `username_taken`; code is 32 hex, expires ~10 min; B redeems A's code → both `list_friends` show each other, `added` true; redeeming again → `added` false; own code → `own_code`; expired code (set `expires_at` in the past as superuser) → `code_invalid`; unknown code → `code_invalid`; `remove_friend` removes for both; `anon` and `authenticated` cannot `select`/`insert` the three tables directly; `anon` cannot execute the functions; `delete_account` removes the auth user, profile, codes and friendships.
- [ ] **Step 3: `server/test/run`** (sh): `initdb` into a temp dir, start `postgres` on a unix socket in that dir (`-k`, `-h ''`), `psql -v ON_ERROR_STOP=1` the stub, `schema.sql`, `tests.sql`; stop and delete on exit. Run it: fails (no schema).
- [ ] **Step 4: Write `server/schema.sql`** (idempotent `create … if not exists` / `create or replace`), RLS on all three tables with no policies, `revoke all on tables from anon, authenticated`, functions `security definer set search_path = ''`, `revoke execute … from public, anon`, `grant execute … to authenticated`. `create_friend_code` keeps at most the caller's 2 newest live codes. Code value: `replace(gen_random_uuid()::text, '-', '')`.
- [ ] **Step 5: Run `server/test/run`** → prints `all server tests passed`.
- [ ] **Step 6: Commit** `server/`.

### Task 2: QR code drawing

**Files:**
- Create: `src/third_party/qrcodegen.hpp`, `src/third_party/qrcodegen.cpp` (from github.com/nayuki/QR-Code-generator `cpp/`, MIT header kept), `src/qrcode.h`, `src/qrcode.cpp`
- Modify: `src/sources.pri`, `tests/pengu_tests.cpp`

**Interfaces:**
- Produces: `class QrCode : public QQuickPaintedItem` with `Q_PROPERTY(QString text)`, `Q_PROPERTY(QColor color)` (dark, default `#1d1b1a`), `Q_PROPERTY(QColor background)` (default white); `static QList<QBitArray> QrCode::modules(const QString &text)` (empty for empty text). Paints a 4-module quiet zone, square, centered. Registered in QML as `Pengu 1.0 QrCode`.

- [ ] **Step 1: Test `qrModulesHaveFinderPatterns`**: for a 90-character link, `modules()` is square, `size >= 21`, `(size - 17) % 4 == 0`, the three 7×7 finder corners have dark (0,0), (0,6), (6,0), (size-1,0), (0,size-1) and light (1,1); `modules("")` is empty.
- [ ] **Step 2: Run `bin/test`** → fails to compile.
- [ ] **Step 3: Vendor qrcodegen, implement `QrCode`** (ECC MEDIUM).
- [ ] **Step 4: Run `bin/test`** → all pass.
- [ ] **Step 5: Commit.**

### Task 3: Account session (sign in, refresh, sign out)

**Files:**
- Create: `src/account.h`, `src/account.cpp`, `src/data/server.json` (`{"url": "", "key": ""}`), `tests/fakeserver.h`
- Modify: `src/sources.pri`, `tests/pengu_tests.cpp`, `tests/pengu_tests.pro` (add `fakeserver.h` to HEADERS)

**Interfaces:**
- Consumes: Task 1 RPC names.
- Produces:
  - `Account(const QString &storePath, const QString &url, const QString &key, const QString &repo = PENGU_REPO, QObject *parent = nullptr)`
  - `static QString Account::storePathFor(const QString &savePath)` → `<dir of savePath>/account.json`
  - `static QPair<QString,QString> Account::readServer(const QString &path = ":/data/server.json")` → (url without trailing `/`, key)
  - Properties (NOTIFY `changed`): `configured` (CONSTANT), `state` (`"signedOut"|"codeSent"|"signedIn"`), `busy`, `error` (code or `""`), `email`, `pendingEmail`, `userId`, `username`.
  - `Q_INVOKABLE void sendCode(const QString &email)`, `verifyCode(const QString &code)`, `changeEmail()`, `signOut()`, `clearError()`
  - signal `changed()`
  - Error codes: `network`, `server`, `email_invalid`, `email_not_authorized`, `rate_limit`, `code_wrong`, `signed_out`.
  - Internal (Task 4 builds on it): `void rpc(const QString &name, const QJsonObject &args, std::function<void(const QJsonValue &)> done, bool quiet = false)` — refreshes first if the access token expires within 60 s, refreshes and retries once on 401, maps errors to `error`; `quiet` calls don't touch `busy`.
- `tests/fakeserver.h`: `FakeServer : QTcpServer` with `QString url()`, `QList<FakeServer::Request> requests` (`method, path, headers (lowercase keys), body`), and `std::function<FakeServer::Reply(const Request &)> handler` (`int status; QByteArray body`). Handles keep-alive and several requests per connection.

- [ ] **Step 1: Tests** (each with a `QTemporaryDir` store and a `FakeServer`):
  - `signInWithEmailCode`: `sendCode("Lena@Example.com ")` → request `POST /auth/v1/otp`, header `apikey: test-key`, body `{"email":"lena@example.com","create_user":true}`, state `codeSent`; `verifyCode("123456")` → `POST /auth/v1/verify` body `{"type":"email","email":"lena@example.com","token":"123456"}`; reply `{access_token:"a1", refresh_token:"r1", expires_in:3600, user:{id:"u1", email:"lena@example.com"}}` → state `signedIn`, `userId` `u1`; a new `Account` on the same store is `signedIn`; the store file has permissions `ReadOwner|WriteOwner` only and is not `pengu.json`.
  - `wrongCodeAndRateLimitAreReported`: verify reply 403 `{"error_code":"otp_expired"}` → `error == "code_wrong"`, state stays `codeSent`; otp reply 429 → `rate_limit`; 400 `{"error_code":"email_address_not_authorized"}` → `email_not_authorized`; `sendCode("nope")` → `email_invalid` with no request sent; `verifyCode("12ab")` → `code_wrong` with no request.
  - `refreshesAnExpiredSession`: signed in with `expires_in: 0`; an `rpc("me")` first sends `POST /auth/v1/token?grant_type=refresh_token` body `{"refresh_token":"r1"}`, then the RPC with `Authorization: Bearer a2`; a 401 on an RPC triggers one refresh and one retry, a second 401 gives `server` and no loop.
  - `revokedSessionSignsOut`: refresh answers 400 `{"error_code":"refresh_token_not_found"}` → state `signedOut`, `error == "signed_out"`, store has no tokens.
  - `networkFailureIsReported`: server closed → `sendCode` ends with `error == "network"`, `busy` false.
  - `signOutForgetsTheSession`: `signOut()` sends `POST /auth/v1/logout` with the bearer, state `signedOut` immediately, store has no tokens.
  - `brokenSessionFileIsIgnored`: store contains `garbage` → `signedOut`; an `Account` with url `""` has `configured == false` and `sendCode` does nothing.
- [ ] **Step 2: Run `bin/test`** → fails to compile.
- [ ] **Step 3: Implement** `Account` session part with `QNetworkAccessManager`, `setTransferTimeout(15000)`, JSON store written with `QSaveFile` then `setPermissions(ReadOwner|WriteOwner)`; GoTrue errors read from `error_code` (fallback HTTP status: 429 → `rate_limit`).
- [ ] **Step 4: Run `bin/test`** → all pass.
- [ ] **Step 5: Commit.**

### Task 4: Username and friends

**Files:**
- Modify: `src/account.h`, `src/account.cpp`, `tests/pengu_tests.cpp`

**Interfaces:**
- Consumes: `Account::rpc` (Task 3), RPCs (Task 1).
- Produces:
  - Properties: `friends` (`QVariantList` of `{id, username}`, NOTIFY `friendsChanged`, cached in the store), `friendLink`, `friendCodeExpires` (`QDateTime`, NOTIFY `friendCodeChanged`).
  - `Q_INVOKABLE void refresh()` (me + list_friends, quiet), `refreshFriends()` (quiet), `chooseUsername(const QString &name)`, `newFriendCode()`, `addFriend(const QString &scannedText)`, `removeFriend(const QString &id)`, `deleteAccount()`
  - `static QString parseFriendCode(const QString &text)` → code or `""`; `static QString friendLinkFor(const QString &repo, const QString &code)`; `static QString normalizeUsername(const QString &)`
  - Signals: `friendAdded(const QString &username, bool added)`, `newFriends(const QStringList &usernames)` (friends that appeared since the last list, not on the first load), `usernameSaved()`, `accountDeleted()`.
  - More error codes: `username_invalid`, `username_taken`, `no_username`, `code_invalid`, `own_code`, `not_a_code`.
  - `void preview(const QString &state, const QString &username, const QStringList &friends)` for the screenshot harness (no network).

- [ ] **Step 1: Tests:**
  - `scannedTextIsChecked`: `parseFriendCode` accepts the full link and a bare 32-hex code, upper case is lowered; rejects `https://example.com`, `hello`, 31 hex chars, `pengu-friend=` with 33 chars; `addFriend("hello")` → `error == "not_a_code"` with no request.
  - `usernameIsChosen`: `chooseUsername(" Lena ")` → `POST /rest/v1/rpc/set_username` body `{"new_username":"lena"}`; reply `{"username":"lena"}` → `username == "lena"`, `usernameSaved` emitted; `chooseUsername("ab")` → `username_invalid`, no request; server message `username_taken` (400 `{"code":"P0001","message":"username_taken"}`) → `error == "username_taken"`.
  - `friendCodeBecomesALink`: `newFriendCode()` reply `{code:"0123…ef", expires_at:"2026-12-10T12:10:00Z"}` → `friendLink == "https://github.com/test/pengu/releases/latest#pengu-friend=0123…ef"`, `friendCodeExpires` parsed as UTC.
  - `scanningAddsAFriend`: `addFriend(link)` → RPC `redeem_friend_code` `{"friend_code":"…"}` → `friendAdded("max", true)`, then a `list_friends` refresh fills `friends`; `own_code` / `code_invalid` messages map to those error codes.
  - `newFriendsAreAnnounced`: first `refreshFriends()` with `[lena]` emits nothing; second with `[lena, max]` emits `newFriends(["max"])`.
  - `deletingTheAccountSignsOut`: `deleteAccount()` → RPC `delete_account`, then state `signedOut`, store has no tokens, `accountDeleted` emitted; on server error the session stays.
- [ ] **Step 2: Run `bin/test`** → fails.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run `bin/test`** → all pass.
- [ ] **Step 5: Commit.**

### Task 5: Scanner (Android) and build check

**Files:**
- Create: `src/scanner.h`, `src/scanner.cpp`, `android/src/app/pengu/island/Scanner.java`, `android/build.gradle` (Qt 6.12.0's template + `implementation 'com.google.android.gms:play-services-code-scanner:16.1.0'`)
- Modify: `src/sources.pri`, `android/AndroidManifest.xml` (meta-data `com.google.mlkit.vision.DEPENDENCIES` = `barcode_ui`), `android/res/xml/backup_rules.xml`, `android/res/xml/data_extraction_rules.xml` (exclude `account.json`)

**Interfaces:**
- Produces: `class Scanner : public QObject` with `Q_PROPERTY(bool available CONSTANT)` (true only on Android), `Q_INVOKABLE void scan()`, signals `scanned(const QString &text)`, `failed()`. Java: `public static void scan(android.app.Activity activity)` calling back `static native void onScanned(String text)` / `onFailed()` (cancel sends nothing). C++ registers the natives with `QJniEnvironment::registerNativeMethods` and posts results to the Qt thread with a queued call.

- [ ] **Step 1: Implement** (desktop: `available` false, `scan()` does nothing).
- [ ] **Step 2: Run `bin/test`** → all pass (desktop compiles).
- [ ] **Step 3: Android build check**: build with the Android Qt (`toolchain/`) and `androiddeployqt --gradle` unsigned (no local signing key) → APK produced, `classes.dex` contains `app/pengu/island/Scanner` and `com/google/mlkit/vision/codescanner`.
- [ ] **Step 4: Commit.**

### Task 6: Friends screen, settings and wiring

**Files:**
- Create: `src/qml/FriendsView.qml`, `src/qml/QrSheet.qml`
- Modify: `src/main.cpp`, `tests/shot.cpp`, `src/qml/HabitsPage.qml` (bottom nav: Habits · Stats · Friends · Settings; `refresh()` when the tab opens), `src/qml/SettingsView.qml` (ACCOUNT: account row with sign in/out, username + Change dialog, Delete account with confirm; the old User ID row goes), `src/qml/Icon.qml` (`friends` icon), `src/qml/Main.qml` (`function accountError(code)` → translated text), `src/i18n/de.json`

**Interfaces:**
- Consumes: `account` (Tasks 3–4), `scanner` (Task 5), `QrCode` (Task 2) as context properties / QML type.
- `shot.cpp`: `PENGU_ACCOUNT_PREVIEW=state[:username[:friend,friend…]]` calls `account.preview(...)`.

- [ ] **Step 1: Wire** `Account` (store `Account::storePathFor(game.savePath())`, server from `Account::readServer()`), `Scanner`, `QrCode` in `main.cpp` and `shot.cpp`.
- [ ] **Step 2: Build the screens** per the spec's state sketch; QR sheet renews the code when fewer than 5 of its 10 minutes are left, shows the countdown, calls `refreshFriends()` every 4 s, toasts `newFriends` and closes; scanning toasts "%1 is now your friend" / "You're already friends with %1".
- [ ] **Step 3: German strings** for every new `qsTr`; run `bin/test` → `everyStringIsTranslatedToGerman` passes.
- [ ] **Step 4: Screenshots** (desktop 1120×780 and phone 400×860) of: not set up, signed out, code sent, pick username, signed in with friends, empty friends, QR sheet, settings account section. Check each by eye: nothing cut off, German fits.
- [ ] **Step 5: Commit.**

### Task 7: Setup guide and wrap-up

**Files:**
- Create: `server/SETUP.md` (Supabase project, run `schema.sql`, custom SMTP with a Gmail app password, `{{ .Token }}` in "Magic link" and "Confirm signup" templates, copy URL + publishable key into `src/data/server.json`)
- Modify: `README.md` (Friends section, server folder), `ROADMAP.md` (step 11 status)

- [ ] **Step 1: Write the guide and README section.**
- [ ] **Step 2: Full check**: `bin/test`, `server/test/run`, `bin/build`.
- [ ] **Step 3: Whole-branch review**, fix findings.
- [ ] **Step 4: Commit** (no push).
