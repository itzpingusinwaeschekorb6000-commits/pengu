# Pengu upgrade: brainstorm

Last updated: 2026-12-10. **Status: step 1 (account + friends by QR code) is built but not live yet, see [NEXT-SESSION.md](NEXT-SESSION.md); the rest is still brainstorming.** The plan is in [ROADMAP.md](../ROADMAP.md), the design of step 1 in [superpowers/specs/2026-12-10-account-friends-design.md](superpowers/specs/2026-12-10-account-friends-design.md).

- ⭐ = your favourite
- 👤 = your idea or choice
- 💡 = Claude's suggestion, not decided yet

## The idea in one sentence

Good habits earn sardines, doomscrolling costs sardines, and your friends see who is more locked in.

## ⭐ Your favourite: friends

👤 Compete with friends over who is more "locked in". It should be fun and make self-improvement together easier.

- 💡 **Lock-in score (0–100):** the share of *your own* planned habits you did, minus points for paid scrolling. Counting sardines would be unfair, because anyone could create 30 easy habits.
- 💡 **Weekly league:** the winner gets an island trophy that can't be bought.
- 💡 **Duels:** for example "7 days, no paid scrolling". Both players bet sardines.
- 💡 **Team quest:** everyone's habits feed one whale. If someone slacks, it goes hungry.
- 💡 **Island visits:** look at friends' islands, send a fish or a nudge.
- 💡 **Doomscroll penguin:** if you doomscroll, your penguin sits on its island with a phone and everyone sees it.
- 💡 **Privacy:** friends see scores, not habit names, unless you share them.

## What else you want

### App blocker (Android)
- 👤 Block distracting apps, and pay with sardines to open them. It makes you more aware, because doomscrolling costs something.
- 👤 15 free minutes per day.
- 💡 After that, 15 minutes cost about 10 sardines, then 20, then 40. The price resets at midnight. (A medium habit earns 10.)
- 💡 The lock screen shows what you give up: "15 min of YouTube, or half a lighthouse?"

### Levels
- 👤 Level up only through island items, so spending sardines on scrolling hurts even more.
- 💡 You keep the level you already have.

### Timer and amounts (phone + laptop)
- 👤 Chosen for the upgrade.
- 💡 Habits like "Read 20 min" with a timer, or "Drink 8 glasses" with a counter.

### Screen time (Android)
- 👤 Chosen for the upgrade: minutes per app, today and this week.

### Android features
- 👤 Automatic steps, and as many Android system functions as possible.
- 💡 Steps, workouts and sleep through Health Connect.
- 💡 Home screen widget.
- 💡 Tick habits off from a notification.
- 💡 Do Not Disturb while a timer runs.

### Account and sync
- 👤 Same app, same account and same settings on laptop and phone.
- 💡 Needs a small online server. Friends need the same one, so it only has to be built once.

## Decided

- 👤 **No iPhone version.** Apple charges for it, and none of your friends have an iPhone. Phones are Android only; the laptop version stays for sync.

- 👤 **First step: account + adding friends (the technical base).** Competitions and fun come on top later.
- 👤 **Phone and laptop each get their own features**, matched through the account and building on each other.
  - 💡 Laptop ideas: work mode (blocks distracting websites/apps while you work), seeing what you spend time on (active window), focus timer that pays sardines, the bigger island view for building.
  - 💡 Phone ideas: app blocker, screen time, steps/Health Connect, widget.
  - 💡 Both feed the same sardines, score and friends.

## Decided on 2026-12-10 (step 1)

- 👤 **Build now: account + friends by QR code, nothing more.**
- 👤 **Sign in with email.** Google sign-in later.
- 👤 **Every account has a username.**
- 👤 **QR code in person:** you show your account QR code, your friend scans it with Pengu
  on their phone, and you are friends right away. "Nothing more fancy, like in many other apps."
  No adding by username search for now.
- 👤 **Sync comes next (step 2)**, once the account works.
- 💡 (Claude's calls, user said "start building") Server: **Supabase**. Sign-in with a
  **6-digit code by email**, no password. The QR code changes every few minutes, so a photo
  of it stops working soon. Scanning uses **Google's code scanner** inside Pengu (no camera
  permission). The account is optional: Pengu works without it.

Building order (in ROADMAP.md):

1. Account + friends by QR code ← built, server still to set up
2. Sync between laptop and phone
3. App blocker + sardine economy + screen time
4. ⭐ Friends competition (league, duels …)
5. Timer and amounts + Android extras

Still open:

- Which friends ideas do you like most: league, duels, team quest or island visits?
- Are 10 / 20 / 40 sardines the right price for scrolling?

## Seen in the video ("Habits First")

Ideas from the app that we have **not** chosen or rejected yet:

- Other ways to unlock apps: meditation, location, a nearby Bluetooth device, an NFC tag, asking a friend, or time spent in a good app
- Shared habits: one person or everyone has to do it
- Emergency unlock for 2 minutes
- "Block again now" / "Block until tomorrow"
- Blocks only at certain times, or with an end date (30 / 90 days)
- Holiday mode, and choosing when a new day starts
- Locking the block so you can't easily change it
- Colours and icons for habits, weekly goals
- Connections to Anki, GitHub, Chess.com and more

Considered, but you preferred paying with sardines: unlocking apps by finishing chosen habits, or all habits of the day.

## Already in Pengu

Habits with weekdays, difficulty and groups, reminders, streaks, heatmap, templates, sardines, XP and levels, shop, island building, and updates inside the app.

Older ideas from `ROADMAP.md`: more animals, day/night and weather, more islands, penguin hats and scarves.
