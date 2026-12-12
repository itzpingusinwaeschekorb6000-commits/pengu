# 3. The Android reminder path stays behind #ifdef

- Status: accepted, 2026-12-12
- Decided by: 💡 Claude in an architecture review; the user delegated the call

## Context

`Reminders` has a real seam for sending (`setSender`), but scheduling,
the permission state and re-planning on Android are compiled in only on
Android. The review suggested widening the sender into a notification-platform
port, so tests could see what gets scheduled.

## Decision

Leave it. The rules of what is planned are already tested through
`planned()`. A port would let tests check only the JSON handed to
`Reminders.java`, and the JNI side can't run in the desktop tests anyway.

## Revisit when

- the JSON contract with `android/src/app/pengu/island/Reminders.java`
  breaks, or
- reminders get a third platform.
