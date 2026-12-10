# Next session: start here

Saved on 2026-12-10. **Claude:** read this file, ask the questions below in order (the
first one first, not all at once), then continue. Update or delete this file once it is done.

## Where we are

- **Step 1 (account + friends by QR code) is built.** It is on the branch `account-friends`,
  not merged and not pushed. Friends have not received anything.
- **It is not live yet:** the server doesn't exist, so `src/data/server.json` is empty and
  the Friends tab says "Friends are coming soon".
- Last check (2026-12-10): 62 of 62 app tests pass (`bin/test`), the server tests pass
  (`server/test/run`), the Android app compiles. A separate review found two important
  bugs; both are fixed.

Where things are written down: ideas in [BRAINSTORM.md](BRAINSTORM.md), the plan for all
steps in [ROADMAP.md](../ROADMAP.md), the design of step 1 in
[superpowers/specs/2026-12-10-account-friends-design.md](superpowers/specs/2026-12-10-account-friends-design.md),
the server setup in [server/SETUP.md](../server/SETUP.md).

## Questions for you

**1. Shall we set up the server together now?** (about 20 minutes, [server/SETUP.md](../server/SETUP.md))
You need a Supabase account and a Gmail account that sends the sign-in codes.
💡 Make a new Gmail just for Pengu, because friends see that address as the sender.

**2. What should happen with the branch `account-friends`?**
   - Merge it into `main` on this laptop (nothing is published by that)
   - Push it and open a pull request
   - Leave it as it is

   💡 Leave it until the server works, then merge. Pushing `main` sends every friend an update.

**3. How do we test scanning on a real phone?** The scanner has only been compiled so far.
   - 💡 A spare phone or a friend's phone **without** Pengu: Claude builds a test app for it.
   - Or publish the update and try it on your own phone. Friends get it at the same time.

   ⚠️ Don't uninstall Pengu from a phone to make room for the test app: that deletes the
   island on it. The test app can't replace the real one (different signing key).

**4. Do you have a backup of the signing key for the Android app?** It should be a folder
called `pengu-signing` (normally in `~/.config/`). It is not on this laptop; GitHub has a
copy for building releases that can't be downloaded again. Without the key, friends could
never get another update. ⚠️ Don't run `bin/android-key` here: it would make a new, wrong key.

**5. Should Claude fix the small leftovers first?** (list below) 💡 Yes for the first three.

**6. Is step 2 (sync between laptop and phone) next?** That was the plan. To decide then:
what happens if you change something on both devices while offline?

**7. Still open from the brainstorm, not urgent:**
   - Which friends ideas do you like most: league, duels, team quest or island visits?
   - Are 10 / 20 / 40 sardines the right price for scrolling?

## Not checked yet

- [ ] Scanning on a real phone, including the very first scan (question 3)
- [ ] Delete Account on the real server. If Supabase refuses it, it needs an Edge Function.
- [ ] What Pengu shows when the Supabase project is paused
- [ ] **Dialogs on a real screen.** In Claude's screenshots the middle of every dialog is
      see-through, also the old "Reset XP & Sardines?" one. Probably only the screenshot
      tool, but nobody has looked: open Settings → Reset on the laptop, then Cancel.
- [ ] Settings → Change Username with a name that is taken: the error should show inside
      the dialog, and Cancel should close it. Only the opened dialog was looked at.

## Small leftovers (from the review)

1. QR sheet: if the device clock is 5+ minutes off, the countdown breaks (`QrSheet.qml`).
   Fix: count from when the code arrived instead of the server's time.
2. QR sheet: keeps spinning if you get signed out while it is open. Fix: close it.
3. Messages at the bottom are hidden behind the open QR sheet.
4. No automatic test for a server that never answers (the reviewer tried it by hand: works).
5. Signing out with an expired login doesn't end that login on the server.
6. `server/SETUP.md` may name the wrong message for a paused project.
7. `QrCode` would crash on text over about 2.3 KB (only the short link is drawn today).
8. Unused text "Copy" in `src/i18n/de.json`.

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
