# Habits

The habits page lists the viewed day's habits as cards. Tapping a card slides
it open to show Done and Skip (or Undo); a tick pays sardines and XP, shows a
floating "+N" and moves the card to the Done tab. Undo or Skip takes the
payout back.

## Sub-features

- `habits-add` adds a habit from a template or the custom form.
- `habits-tick` marks a habit done: sardines, XP, "+N", Done tab.
- `habits-skip-undo` skips a habit or takes a tick back (refund).
- `habits-days` browses earlier days and ticks them.

## How to get to it (user POV)

- Press `H` or `Space` on the island, or choose the "Habits" button at the
  bottom of the island screen.
- Press `N` anywhere to start a new habit.

## Driving it with bin/shot

Preconditions:

- Baseline fresh save. For `habits-tick` and `habits-skip-undo` the habit is
  a precondition, added with `habits.add({name: "Swim", difficulty: 2})`
  (difficulty 2 pays 10).

- **Tick a habit.** `run habits-tick 'habits.add({name: "Swim", difficulty: 2})' 'key:H' 'wait:300' 'tap:Swim' 'wait:300' 'tap:Done@1' 'wait:150' 'png:after-tick.png' 'wait:1500'`.
  `after-tick.png` shows "+10" under the list and the HUD says 20 sardines,
  Lvl 2. `save.json` has `habits.log.<today>.<id>.status == "done"`,
  `reward == 10` and `profile.fish == 20`.
- **Undo the tick.** Continue from the tick: `PENGU_SAVE=build/verify/habits-tick/save.json run habits-undo 'key:H' 'wait:300' 'tap:Done' 'wait:300' 'tap:Swim' 'wait:300' 'tap:Undo' 'wait:300'`.
  The card is back under To-Dos; `save.json` has no entry for today and
  `profile.fish == 10`.
- **Add from the form.** `run habits-add 'key:N' 'wait:500' 'type:Read 10 pages' 'png:form.png' 'key:Return' 'wait:500'`.
  `N` opens "New Habit" with the name field focused; `Return` creates it.
  `out.png` shows the card "Read 10 pages" with "+2" under To-Dos;
  `save.json` has a habit named "Read 10 pages" with difficulty 0.

## Gotchas

- `tap:Done` is ambiguous on this page: `@0` is the Done tab, `@1` the
  card's Done button once the card is open. The harness lists both.
- The "+N" fades after about a second: take the `png:` within ~200 ms.
- "Create Habit" sits below the window's edge at 1120×780; `Return` in the
  name field submits without scrolling.
- Ticks are dated by the app's "today", which is the real date: read the
  date key from `save.json` instead of hard-coding it.
