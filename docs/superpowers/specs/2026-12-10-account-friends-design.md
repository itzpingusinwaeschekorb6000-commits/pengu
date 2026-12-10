# Pengu step 1: account and friends by QR code

Date: 2026-12-10. Status: approved in chat ("Build just the QR code function with the
account. An account should have an username … then you can start building").

This document records what was decided in the brainstorming chat, so another session can
pick the work up without the conversation. The bigger picture (why friends at all, the
sardine economy, the app blocker) is in [`docs/BRAINSTORM.md`](../../BRAINSTORM.md);
the order of the next steps is in [`ROADMAP.md`](../../../ROADMAP.md).

## Intent

Pengu's big goal is competing with friends over who is more "locked in". Everything
social needs two things first: **an account** (who you are, the same on laptop and phone)
and **friends** (who you compete with). This step builds only that ground structure.
No scores, leagues, duels or sync yet.

Success: two friends standing next to each other sign in with their email, pick a
username, one shows "My QR code", the other scans it with Pengu on their phone, and both
see each other in their friends list.

## Decided by the user

- **Sign in with email.** Google sign-in is postponed ("we ignore the Google log in for
  the moment").
- **Every account has a username.**
- **Friends are added by QR code only**, in person: "You have your account QR code, and
  when you are by your friend (irl) he can just scan it with his phone and then you are
  friends in the Pengu app. Just this and nothing more fancy, like it is in many other
  apps." Scanning makes the friendship right away, on both sides, with no request to accept.
- **No adding by username search** in this step.
- **Sync of progress between laptop and phone is the next step**, built on this account.
  In this step each device keeps its own island and habits.
- **No iPhone version** (decided earlier). Phones are Android; the laptop version stays.

## Goals

1. Sign in with a 6-digit code sent by email (no password), stay signed in across restarts.
2. Pick a username on first sign-in; change it later in Settings.
3. Show "My QR code"; a friend scans it with Pengu on Android and you are friends.
4. Friends list: username of each friend, remove a friend.
5. Sign out and delete the account.
6. Pengu keeps working fully without an account (the account is optional).

## Non-goals (later steps, see ROADMAP.md)

- Sync of habits, sardines, island between devices (next step).
- Google sign-in, adding by username, friend requests, QR scanning on the laptop.
- Anything competitive: lock-in score, league, duels, team quest, island visits.
- Seeing friends' progress. In this step a friend is only a username.

## Anti-goals (would make it a failure even if it works)

- Strangers can find you, add you, or see your username or email.
- A photo of your QR code that leaks keeps adding people for days.
- Existing players lose access to Pengu because they don't want an account.
- Login tokens end up in `pengu.json` (it will be synced later) or in Android backups.

## Approaches considered

**Server**

| Option | Trade-off | |
|---|---|---|
| **Supabase** (free plan) | Sign-in with email codes built in, Postgres with row-level security, raw HTTP API that Qt can call. Free projects pause after 7 days without use (click to wake). Built-in email only reaches the project owner, so a custom SMTP sender is needed for friends. | **Picked** (Claude's recommendation in the brainstorm, user said "start building") |
| Firebase | Free, ready-made, but its SDKs don't fit a Qt/C++ app; its REST API is clumsier. | no |
| Own server (e.g. Vercel + Postgres) | Full control, but login codes, sessions and security would be written by hand. | no |

**Scanning the QR code** (Claude's call, the user only said "scan it with his phone")

| Option | Trade-off | |
|---|---|---|
| **Google code scanner inside Pengu** (Play services) | "Scan" button in Pengu opens Google's scanner screen; no camera permission, tiny, reliable. Needs Google Play services (all the friends' Android phones). | **Picked** |
| Phone's normal camera app opens a link into Pengu | No scanner code, but opening the app from a link needs a verified web domain (App Links) or an extra "Open Pengu" tap on a web page. | no |
| Own camera scanner (Qt Multimedia + a QR decoder) | Would also work on a laptop webcam, but adds ~10 MB of camera libraries to the APK and a camera permission. | no |

**Adding friends**: QR only (picked by the user) vs. username search with friend requests
(needs request lists and spam protection; later, if wanted).

## Design

### Server (Supabase)

Everything lives in `server/schema.sql`, pasted once into the Supabase SQL editor.

Tables (all with row-level security on and **no** direct access for app users; the app
only calls the functions below):

- `profiles(id uuid → auth.users, username text unique, created_at)`.
  Username: 3–20 characters, `a–z 0–9 _`, stored lowercase.
- `friend_codes(code text primary key, user_id → profiles, expires_at)`.
  Code: 32 random hex characters (122 random bits), valid **10 minutes**.
- `friendships(user_a, user_b, created_at)`, one row per pair with `user_a < user_b`.

Functions (`security definer`, empty `search_path`, callable only by signed-in users):

| Function | Does |
|---|---|
| `me()` | `{id, username}` of the caller (username null until chosen) |
| `set_username(name)` | sets or changes the username; errors `username_invalid`, `username_taken` |
| `create_friend_code()` | new code for the caller, `{code, expires_at}`; removes the caller's expired codes; error `no_username` |
| `redeem_friend_code(code)` | makes caller and code owner friends; returns `{id, username, added}` (`added` false if already friends); errors `code_invalid` (unknown/expired), `own_code`, `no_username` |
| `list_friends()` | `[{id, username, since}]` |
| `remove_friend(id)` | ends the friendship for both |
| `delete_account()` | deletes the caller's auth user; profile, codes and friendships go with it |

Privacy: a username is only visible to friends (and to someone redeeming a valid code,
who becomes a friend). There is no way to list or search users. Emails never leave
Supabase Auth.

Sign-in uses Supabase Auth's email OTP: `POST /auth/v1/otp {email, create_user:true}`,
then `POST /auth/v1/verify {type:"email", email, token}` returns the session
(`access_token`, `refresh_token`, `expires_in`, `user.id`). Tokens are refreshed with
`POST /auth/v1/token?grant_type=refresh_token`. Database functions are called with
`POST /rest/v1/rpc/<name>`, headers `apikey: <publishable key>` and
`Authorization: Bearer <access token>`.

Supabase limits to know: one code request per email per 60 s; codes expire after 1 h;
the built-in email sender only reaches the project's own team (2 mails/h), so a custom
SMTP sender (a Gmail address with an app password, or Brevo) is required before friends
can sign in. Email templates "Magic link" and "Confirm signup" must contain
`{{ .Token }}`. Setup clicks: `server/SETUP.md`.

### App

| Part | File | Job |
|---|---|---|
| Server address | `src/data/server.json` | Supabase URL + publishable key (public by design). Empty → the Friends screen says the server is not set up yet; nothing else changes. |
| Account | `src/account.{h,cpp}` | Session (sign in, refresh, sign out, delete), username, friends list, friend codes, adding a friend from scanned text. One `QNetworkAccessManager`, like the updater. |
| Session file | `account.json` next to `pengu.json` | email, user id, username, tokens, cached friends. Written atomically, permissions 0600, excluded from Android backup. Not part of the game save. |
| QR drawing | `src/qrcode.{h,cpp}` + `src/third_party/qrcodegen.*` | `QrCode` QML item drawing a QR code from text (Nayuki's MIT-licensed generator, vendored). |
| Scanner | `src/scanner.{h,cpp}` + `android/src/app/pengu/island/Scanner.java` | Android: Google code scanner, result back to C++ over JNI. Laptop: not available (the button is hidden). |
| Friends screen | `src/qml/FriendsView.qml` | New "Friends" tab in the bottom navigation (Habits · Stats · Friends · Settings). |
| Settings | `src/qml/SettingsView.qml` | ACCOUNT section: signed-in email, username (change), sign out, delete account. Replaces the old local "User ID" row. |

**QR code content**: `https://github.com/<REPO>/releases/latest#pengu-friend=<code>`.
Pengu reads only the part after `#pengu-friend=`. A friend without Pengu who scans it
with their normal camera lands on the download page instead of seeing gibberish.
(Claude's call.)

**Friends screen states**

```
 not set up ─ "Friends need the Pengu server, it isn't set up yet."
 signed out ─ email field → [Send code]
 code sent  ─ "Code sent to x@y" · 6-digit field → [Sign in] · [Other email] · [Send again]
 no username─ "Pick your username" field → [Save]
 signed in  ─ @username
              [ My QR code ]  [ Scan ]   (Scan only on Android)
              🐧 lena                 ⋯  (remove)
              🐧 max                  ⋯
```

**My QR code**: big QR on white, "Let a friend scan this with Pengu", "New code in 4:12".
The code is renewed every 5 minutes while the sheet is open (each code is valid 10 min).
While it is open the friends list is checked every 4 seconds, so the person showing the
code sees "max is now your friend" right after the scan.

**Errors shown to the user**: no connection; wrong or expired sign-in code; wait a minute
before asking for a new code; username taken / not allowed; "This QR code has expired,
ask your friend to open it again"; "That's your own code"; "That's not a Pengu friend code".

**Token rules**: refresh when the access token expires within 60 s, and once more after a
401. A rejected refresh token signs the user out (session revoked elsewhere). Network
errors keep the session.

### Testing

- `server/test`: starts a throwaway Postgres in a temp folder, loads a small stand-in for
  Supabase's `auth` schema, then `schema.sql`, and runs assertions in `server/tests.sql`
  (usernames, codes, expiry, own code, friendship both ways, removal, deletion, no direct
  table access for app users).
- Qt tests (`bin/test`): `Account` against a fake HTTP server in the test (sign-in, refresh,
  401 retry, sign out, errors, session file permissions), QR text parsing, QR encoding.
- Offscreen screenshots (`bin/shot`) of each Friends screen state.
- Android: local APK build to check the scanner bridge and gradle dependency compile.

## Left to the builder

Exact wording and layout within Pengu's existing style, German translations, how often
the friends list refreshes outside the QR sheet (on opening the tab), and test structure.
