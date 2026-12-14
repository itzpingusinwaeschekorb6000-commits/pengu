# Setting up Pengu's server (Supabase)

Pengu's account and friends features need a small online server. Pengu uses
[Supabase](https://supabase.com) on its free plan. You set it up once; it takes about
20 minutes. Until then the Friends tab says "Friends are coming soon" and everything
else works as before.

What you need: a GitHub or email account for Supabase, and a Gmail account that sends
the sign-in codes (step 4).

## 1. Create the project

1. Go to <https://supabase.com>, click **Start your project** and sign in (GitHub works).
2. Click **New project**.
   - Name: `pengu`
   - Database password: click **Generate a password** and save it in your password
     manager. Pengu never needs it, but you can't see it again later.
   - Region: **Central EU (Frankfurt)** (close to you, and in the EU).
3. Click **Create new project** and wait until it is ready (1–2 minutes).

## 2. Create Pengu's tables and functions

1. In the left bar, open **SQL Editor**.
2. Click **New query**, paste the whole file [`server/schema.sql`](schema.sql) and click
   **Run**.
3. It should say **Success. No rows returned**. Running it again later is safe.

## 3. Sign-in with a code by email

1. Open **Authentication → Sign In / Providers**. **Email** must be enabled (it is by
   default). Leave "Confirm email" on.
2. Open **Authentication → Emails → Templates**. Pengu needs a **code** in the email, not a
   link. Change **two** templates, **Magic Link** and **Confirm signup**:
   - Subject: `Dein Pengu-Code`
   - Body (replace everything):

     ```html
     <h2>Dein Pengu-Code · Your Pengu code</h2>
     <p style="font-size:32px;font-weight:bold;letter-spacing:8px">{{ .Token }}</p>
     <p>Gib diesen Code in Pengu ein. Er gilt eine Stunde.<br>
        Enter this code in Pengu. It works for one hour.</p>
     <p>Du hast keinen Code angefordert? Dann ignoriere diese E-Mail.</p>
     ```

   Click **Save** on each.

## 4. Let Supabase send emails to your friends

Supabase's built-in email only reaches **you** (the project owner) and at most 2 emails an
hour. For your friends to get their codes, Supabase sends through a Gmail account.

**Tip:** make a new Gmail account just for Pengu (e.g. `pengu.island.app@gmail.com`).
Your friends see this address as the sender, so they don't see your personal one.

1. In that Gmail account, open <https://myaccount.google.com/security> and turn on
   **2-Step Verification**.
2. Open <https://myaccount.google.com/apppasswords>, create an app password named
   `Supabase`, and copy the 16 letters it shows.
3. In Supabase open **Authentication → Emails → SMTP Settings** and turn on
   **Enable custom SMTP**:
   - Sender email: the Gmail address
   - Sender name: `Pengu`
   - Host: `smtp.gmail.com`
   - Port: `465`
   - Username: the Gmail address
   - Password: the 16-letter app password (without spaces)
4. Click **Save**.

Gmail sends up to 500 emails a day, plenty for a group of friends. (Another free option is
[Brevo](https://www.brevo.com); Supabase lists it under SMTP providers.)

## 5. Tell Pengu where the server is

1. In Supabase open **Project Settings → API Keys**. Copy the **Publishable key**
   (it starts with `sb_publishable_`).
2. Open **Project Settings → Data API** (or the **Connect** button at the top) and copy the
   **Project URL** (`https://<something>.supabase.co`).
3. Put both into [`src/data/server.json`](../src/data/server.json):

   ```json
   {
       "url": "https://abcdefghijklmnop.supabase.co",
       "key": "sb_publishable_..."
   }
   ```

The publishable key is meant to be public and may be committed: it only lets apps call
the functions in `schema.sql`, which check who is signed in. **Never** put the
**secret key** (`sb_secret_...`) or the `service_role` key into Pengu or into git.

## 6. Try it

On the laptop:

```sh
bin/build
build/pengu /tmp/pengu-test/pengu.json     # a scratch island, your real one stays untouched
```

Open **HABITS → Friends**, enter your email, type in the code from the email, pick a
username, and open **My QR code**.

To test adding a friend you need a phone with the new Pengu (it has the **Scan** button):
scan the QR code on the laptop screen, and both lists show the other person. Also try
**Settings → Delete Account** once with a test account, to check that deleting works on
your project.

A second account on the laptop: start another scratch island with a different email,
e.g. `build/pengu /tmp/pengu-test2/pengu.json`.

## Good to know

- **Pausing:** free Supabase projects pause after 7 days without any use. Supabase emails
  you first; click **Restore project** in the dashboard and it works again (nothing is lost).
  While paused, Supabase answers every request with status 540, and Pengu says the server
  is asleep and has to be woken up in Supabase.
- **Who can see what:** friends see only your username. Nobody can search or list users.
  Emails stay inside Supabase Auth (**Authentication → Users** shows them to you as the owner).
- **Changing `schema.sql` later:** paste the new version into the SQL editor and run it again.
- **Tests for the server:** `server/test/run` checks `schema.sql` on a throwaway local
  Postgres (needs the `postgresql` package).
