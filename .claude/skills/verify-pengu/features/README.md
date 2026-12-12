# Pengu verification map

The maintained source for verifying what a Pengu user sees. Read this index,
then use the matching feature file as the recipe. Every recipe runs through
`.claude/skills/verify-pengu/run` (see `../SKILL.md`).

| Feature | File | Entry points |
|---|---|---|
| Habits: add, tick, skip, undo, browse days | [habits.md](habits.md) | `H`, `Space`, `N`, the "Habits" button |
| Shop: browse and buy | [shop.md](shop.md) | `S`, the cart button, the tray's "Shop" |
| Build mode: place, move, flip, remove | [build-mode.md](build-mode.md) | `B`, the pencil button |
| Friends: sign in, username, QR code | [friends.md](friends.md) | the "Friends" tab, Settings > "Sign in" |

## Baseline preconditions

- A fresh run starts from an empty save: the starting island (nest at 14,13,
  a milkwood tree, flowers, dune grass, a boulder), 10 sardines, level 1, no
  habits, the island screen in front.
- The window is 1120×780 unless a recipe passes `width height`.
- The account is "not set up" unless the recipe sets `PENGU_ACCOUNT_PREVIEW`.
- `doctor` passed in this session.

## Driving conventions

- Prefer `tap:<text>`, `key:<key>` and `tile:<x>,<y>` over raw coordinates.
- Use JavaScript steps only for preconditions and for reading state.
- Put a `png:` right after the action under test; toasts and the "+N" fade.
- One run per recipe, named after the feature id (`run habits-tick ...`).

## Proof and skip reporting

- Report the run folder, the PNGs that show the action and the result, and
  the `save.json` values that prove the side effect.
- If `run` says `FAILED` (a step printed `step failed` or `no visible ...`), the run failed: report
  the step and the log, never a different path as a substitute.
- A path the harness cannot reach (the Android camera scanner, real email,
  the real Supabase server) is reported as not verified, with the reason.

## Feature entry contract

Each feature file starts with an H1 title and one paragraph on the
user-visible behaviour, then exactly four H2 sections in this order:
`Sub-features`, `How to get to it (user POV)`, `Driving it with bin/shot`
(starting with `Preconditions:` and pairing each action with the exact steps
and the result to look for), and `Gotchas`.
