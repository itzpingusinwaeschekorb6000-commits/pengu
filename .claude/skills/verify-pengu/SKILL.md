---
name: verify-pengu
description: Drive the real Pengu app (Qt/QML habit game) offscreen and capture proof that a feature works, using the screenshot harness bin/shot with clicks, key presses, island tiles and taps on visible text. Use after changing Pengu's QML or C++ behaviour, before claiming a feature works, or when asked to show or screenshot the app.
---

# Verify Pengu

Pengu has one user surface: the Qt Quick window (desktop and Android share the
same QML). Verification drives that window offscreen with `bin/shot`, the
repo's harness (`tests/shot.cpp`). It builds the app's own `App` module, loads
the real `Main.qml` against a scratch save, runs steps, saves PNGs and writes
the save file at the end. Each run is a short-lived process: there is no
server to keep alive and nothing to attach to.

The unit tests (`bin/test`) check the logic; this skill proves what a user
sees and what lands in the save file.

## Launch

```sh
.claude/skills/verify-pengu/run <name> [width height] [step]...
```

`run` builds the harness if needed, makes a fresh run folder
`build/verify/<name>/` (wiping only that folder), starts from an empty save
there and passes the steps to `bin/shot`. Ready means the first `pump` after
loading is over; the harness waits 1.2 s before the first step. A run that
prints `step failed: ...`, `no visible text ...` or `no visible tile ...` did
not do what it was asked: `run` then exits non-zero and says `FAILED`.

To continue from an earlier run's state, pass `PENGU_SAVE=<path to its
save.json>`; `run` copies it into the new folder first.

Environment knobs (all optional):

- `PENGU_ACCOUNT_PREVIEW=state[:username[:friend,friend…]]`, state is
  `signedOut`, `codeSent` or `signedIn`: the real account talks to a fake
  server inside the harness. Without it the account is "not set up".
- `PENGU_UPDATE_PREVIEW=available:0.2.99[:0.4]` shows the update banner.
- `PENGU_THEME_DIR=<omarchy theme dir>`; default is a missing folder, so the
  fallback theme.

The language follows `~/.config/omarchy/language` of this machine. Assert
on English text only when that file is missing or says `en`; otherwise read
the language first (`cat ~/.config/omarchy/language`).

## Doctor

```sh
.claude/skills/verify-pengu/doctor
```

Read-only apart from `build/`: builds the harness, renders the starting
island into `build/verify/doctor/` and checks that the PNG exists and that
the save holds the 10 starting sardines. Run it first whenever a run looks
wrong (black PNG, missing save, no output).

## Drive

Steps run in order. Prefer the stable handles at the top of this list.

| Step | What it does |
|---|---|
| `tap:<text>` | Clicks the centre of the visible item whose `text` (or a text field's placeholder) is exactly `<text>`: buttons, labels, tabs, fields. Several matches: it lists them and clicks `@0`; pick another with `tap:<text>@<n>`. |
| `type:<text>` | Types into the focused field (tap the field first). |
| `key:<key>` | Presses a key in the window, as `QKeySequence` spells it: `S`, `B`, `H`, `N`, `Space`, `Esc`, `Left`, `+`. |
| `tile:<x>,<y>` | Clicks island tile x,y (0–27; the starting nest is at 14,13). |
| `dragtile:<x1>,<y1>,<x2>,<y2>` | Drags whatever stands on one tile to another (build mode). |
| `click:<x>,<y>` / `rclick:` / `drag:<x1>,<y1>,<x2>,<y2>` | Raw window coordinates. Last resort. |
| `wait:<ms>` | Lets animations and timers run. |
| `png:<file>` | Saves the window now. `run` puts relative names in the run folder. |
| anything else | JavaScript evaluated with `window`, `habits`, `island`, `profile`, `account` and `root` in scope. |

Keyboard shortcuts (from `Main.qml`): `H` habits, `S` shop, `B` build mode,
`Space` island ⇄ habits, `N` new habit, `Esc` back, `←`/`→` previous/next day.
`key:Return` submits a focused text field.

Only what is inside the window counts as visible: an item below the edge
can't be tapped. Search or sort instead of scrolling (the harness has no
scroll step), or pass a taller `width height`.

JavaScript steps are for reading state and for setting up preconditions
(e.g. `habits.add({name: "Swim", difficulty: 2})`), not for performing the
action under test: `habits.setStatus(...)` skips the card, the swipe and the
buttons the user touches. When a step has no user path in the harness
(scanning a QR code with the phone camera), say so in the report instead
of standing in for it silently.

The feature map in `features/` has recipes per feature. Read
`features/README.md` first.

## Evidence

Everything a run produces stays in `build/verify/<name>/`:

- `out.png`: the window after the last step; `png:` steps add more.
- `save.json`: the game save the harness writes at the end. Check side
  effects here (sardines in `profile.fish`, ticks in `habits.log`, objects in
  `island.objects`), not only on screen.
- `log.txt`: everything the harness printed.

Proof standards:

- Drive the user's path (`tap:`, `key:`, `tile:`), not the C++ methods the
  path ends in.
- Capture the action and the result: a `png:` right after the action (toasts
  and the "+N" fade after about a second) and the end state.
- Confirm mutations in `save.json`.
- The account in the harness talks to a fake server. That proves the screens
  and the account's behaviour, not the real Supabase project.

## Cleanup

Each run ends by itself; `run` leaves no process behind. To clear old runs:

```sh
rm -rf build/verify/<name>      # one run
```

Keep the folders you cite as proof. Never delete `build/verify` as a whole
while another agent may be using it.

## Helpers

- `run <name> [width height] [step]...`: one verification run (above). The
  default window is 1120×780.
- `doctor`: health check (above).

Both are executable shell scripts next to this file.
