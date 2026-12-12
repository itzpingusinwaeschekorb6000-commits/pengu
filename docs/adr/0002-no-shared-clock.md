# 2. No shared clock module

- Status: accepted, 2026-12-12
- Decided by: 💡 Claude in an architecture review; the user delegated the call

## Context

HabitBook, Game, Reminders, Account and Updater each read the time. The
review suggested one clock module, with a real adapter and a test adapter,
injected into all of them.

## Decision

No clock module. The rules already take the time as a parameter
(`Reminders::planned(now, days)`, `Reminders::check(now)`, and
`HabitBook::setToday()` for tests). The wall clock is read only at the
edges, by timers. A clock module would add a seam that nothing varies
across in the app.

## Revisit when

- a bug comes from two modules disagreeing about "today", or
- a test has to cross midnight in more than one module at once.
