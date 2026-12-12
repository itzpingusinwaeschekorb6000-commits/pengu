# 1. Account stays one module

- Status: accepted, 2026-12-12
- Decided by: 💡 Claude in an architecture review; the user delegated the call

## Context

`Account` (src/account.cpp) does sign-in, the session and token refresh, the
friends calls, HTTP and the session file. The review suggested splitting it
at the network seam: an auth module and a friends module behind a "call
Supabase as me" port, with an in-memory adapter for tests.

## Decision

Keep it as one module. Its interface to QML is small for what it does, and
the network seam already has two adapters at the HTTP level: Supabase and
`tests/fakeserver.h`. The tests go through that seam and cover the risky parts
(token refresh, answers after a sign-out, revoked sessions). An in-memory
port would copy Supabase's answers a second time, next to FakeServer.

## Revisit when

- the friends part outgrows the session part (step 2 and later features), or
- a second backend appears, or
- friend tests get hard to write through FakeServer.
