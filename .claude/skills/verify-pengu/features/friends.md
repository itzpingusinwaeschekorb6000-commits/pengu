# Friends

The Friends tab holds the online account: sign in with a code sent by email,
pick a username, show "My QR code" for a friend to scan, see and remove
friends. Without a configured server it says "Friends are coming soon".
Errors and news show as toasts.

## Sub-features

- `friends-unavailable` shows "Friends are coming soon" without a server.
- `friends-sign-in` shows the email step and the code step.
- `friends-username` asks for a username when the account has none.
- `friends-qr` opens "My QR code" with a fresh code and a countdown.
- `friends-list` lists friends and removes one after a question.

## How to get to it (user POV)

- Open the habits page (`H`) and choose the "Friends" tab at the bottom.
- In Settings, "Sign in" leads to the Friends tab.

## Driving it with bin/shot

Preconditions:

- `PENGU_ACCOUNT_PREVIEW` picks the starting state; the harness runs the
  real account against a fake server, so no email is sent and no real
  server is touched.

- **QR code.** `PENGU_ACCOUNT_PREVIEW=signedIn:lena:max run friends-qr 'key:H' 'wait:300' 'tap:Friends' 'wait:500' 'tap:My QR code' 'wait:800'`.
  `out.png` shows the "My QR code" card with a QR code, "@lena" and "New
  code in 4:59"; the list behind it shows "max".
- **Sign-in steps.** `PENGU_ACCOUNT_PREVIEW=signedOut run friends-signed-out 'key:H' 'wait:300' 'tap:Friends' 'wait:500'` shows "Sign in to add friends";
  with `codeSent` it shows "Check your email".
- **Username.** `PENGU_ACCOUNT_PREVIEW=signedIn:: run friends-username 'key:H' 'wait:300' 'tap:Friends' 'wait:500'` shows "Pick your username".
- **No server.** Without `PENGU_ACCOUNT_PREVIEW` the tab shows "Friends are
  coming soon".

## Gotchas

- Scanning a friend's code needs the Android camera scanner: not reachable
  in the harness. Report it as not verified; `account.addFriend("<text>")`
  only proves what happens after a scan.
- The fake server answers every request with success; error toasts need
  `account.addFriend("x")` (not a code) or a unit test.
- `tap:Friends` hits the tab in the bottom bar; the Settings row is named
  "Account".
