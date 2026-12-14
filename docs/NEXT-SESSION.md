# Next session: start here

Saved on 2026-12-10, updated on 2026-12-14. **Claude:** read this file, ask the open questions
below in order (the first one first, not all at once), then continue. Update or delete this
file once it is done.

## Where we are

- **Step 1 (account + friends by QR code) is built.** It is on the branch `account-friends`,
  not merged and not pushed. Friends have not received anything.
- **The working branch is `architecture`** (on top of `account-friends`): the architecture
  review and code quality pass (2026-12-12) plus all 8 leftovers below (2026-12-14). Not
  pushed. Keep building on it; merge both together later.
- **It is not live yet:** the server doesn't exist, so `src/data/server.json` is empty and
  the Friends tab says "Friends are coming soon".
- Last check (2026-12-14, branch `architecture`): all app tests pass (`bin/test`, 47 + 24),
  the server tests pass (`server/test/run`), and the Android app builds and is signed with
  the real release key.

Where things are written down: ideas in [BRAINSTORM.md](BRAINSTORM.md), the plan for all
steps in [ROADMAP.md](../ROADMAP.md), the design of step 1 in
[superpowers/specs/2026-12-10-account-friends-design.md](superpowers/specs/2026-12-10-account-friends-design.md),
the server setup in [server/SETUP.md](../server/SETUP.md).

## Questions for you

**1. Shall we set up the server together now?** (about 20 minutes, [server/SETUP.md](../server/SETUP.md))
You need a Supabase account and a Gmail account that sends the sign-in codes.
💡 Make a new Gmail just for Pengu, because friends see that address as the sender.

**2. What should happen with the branches `account-friends` and `architecture`?**
   - Merge it into `main` on this laptop (nothing is published by that)
   - Push it and open a pull request
   - Leave it as it is

   💡 Leave it until the server works, then merge. Pushing `main` sends every friend an update.

**3. How do we test scanning on a real phone?** The scanner has only been compiled so far.
   - 💡 A spare phone or a friend's phone **without** Pengu: Claude builds a test app for it.
   - Or publish the update and try it on your own phone. Friends get it at the same time.

   ⚠️ Don't uninstall Pengu from a phone to make room for the test app: that deletes the
   island on it. The test app can't replace the real one (different signing key).

**4. ✅ Signing key (done 2026-12-14).** It was not on this laptop (the repo was cloned here on
2026-12-08). A temporary workflow on a branch handed the GitHub secret back, encrypted for
this laptop only; the branch and run were deleted afterwards. The key matches the signer of
v0.2.9 (SHA-256 `2abb8f5e…9e1b`). It is in `~/.config/pengu-signing/` and backed up in
`~/Speicher/Backups/pengu-signing/`. ⚠️ Both copies are on this laptop: put one more copy
somewhere else (USB stick, password manager). Never run `bin/android-key` here.

**5. ✅ Leftovers (done 2026-12-14).** All 8 are fixed, see below.

**6. Is step 2 (sync between laptop and phone) next?** That was the plan. To decide then:
what happens if you change something on both devices while offline?

**7. Still open from the brainstorm, not urgent:**
   - Which friends ideas do you like most: league, duels, team quest or island visits?
   - Are 10 / 20 / 40 sardines the right price for scrolling?

## Not checked yet

- [ ] Scanning on a real phone, including the very first scan (question 3)
- [ ] Delete Account on the real server. If Supabase refuses it, it needs an Edge Function.
- [ ] What Pengu shows when the Supabase project is paused. Supabase's docs say status 540,
      and Pengu then says the server is asleep; tried only with the fake server.
- [ ] **Dialogs on a real screen.** In Claude's screenshots the middle of every standard
      dialog is see-through, also the old "Reset XP & Sardines?" one (checked again on
      2026-12-14). "My QR code", which draws its own background, is solid. Probably only
      the screenshot tool, but nobody has looked: open Settings → Reset on the laptop,
      then Cancel.
- [ ] Settings → Change Username with a name that is taken: the error should show inside
      the dialog, and Cancel should close it. Only the opened dialog was looked at.

## Small leftovers (from the review): all fixed on 2026-12-14

1. ✅ QR countdown with a wrong clock: the server also sends `expires_in`; the account counts
   it down on a monotonic timer. The renewal timing moved from `QrSheet.qml` into `Account`
   (`showFriendCode()` / `hideFriendCode()`, `friendCodeSecondsLeft`).
2. ✅ The QR sheet closes when the account is signed out.
3. ✅ Messages (toasts) show above open popups.
4. ✅ Test for a server that never answers (`silentServerTimesOut`).
5. ✅ Signing out with an expired login refreshes it once and then ends it on the server.
6. ✅ A paused project (status 540) has its own message; `server/SETUP.md` says so.
7. ✅ `QrCode` draws nothing for text that is too long, instead of crashing.
8. ✅ Unused "Copy" removed; the translation test now also fails on unused texts.

Left alone on purpose: sign-in emails to strangers' addresses using the public key (Supabase
limits the rate), two Pengu windows sharing one `account.json`, and a friend code working
for several people within its 10 minutes.

## Notes for Claude

- Never push `main` without asking: it publishes a release to friends' phones. Don't start
  the Release workflow by hand on a branch either; it publishes too.
- Never put the Supabase **secret** or `service_role` key in the repo, only the publishable one.
- No C++ raw strings (`R"(...)"`) in `tests/pengu_tests.cpp`: moc then silently finds no tests.
- `account.json` and the tokens in it are private; never print them.
- `delete_account()` deletes from `auth.users` in a security definer function. The docs
  suggest this is allowed; it was not tried on a live project.
- The old local "User ID" row was removed from Settings on purpose.
- `toolchain/` (4.8 GB, ignored by git) is the Android build kit. Keep it for step 2 and 3.
