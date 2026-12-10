-- Tests for schema.sql, run by server/test/run on a throwaway Postgres.
-- Each check raises an exception when it fails, which stops the run.

\set ON_ERROR_STOP 1
set client_min_messages = warning;

\set a '00000000-0000-0000-0000-00000000000a'
\set b '00000000-0000-0000-0000-00000000000b'
\set c '00000000-0000-0000-0000-00000000000c'
\set d '00000000-0000-0000-0000-00000000000d'

create schema test;
grant usage on schema test to anon, authenticated;

create function test.check(ok boolean, what text) returns void
language plpgsql as $$
begin
    if ok is not true then
        raise exception 'FAILED: %', what;
    end if;
end $$;

create function test.expect_error(statement text, expected text) returns void
language plpgsql as $$
begin
    begin
        execute statement;
    exception when others then
        if sqlerrm <> expected then
            raise exception 'FAILED: expected "%" from %, got "%"', expected, statement, sqlerrm;
        end if;
        return;
    end;
    raise exception 'FAILED: expected "%" from %, but it worked', expected, statement;
end $$;

grant execute on all functions in schema test to anon, authenticated;

insert into auth.users (id, email) values
    (:'a', 'a@example.com'), (:'b', 'b@example.com'),
    (:'c', 'c@example.com'), (:'d', 'd@example.com');

-- Signed out: nothing is callable, no table is readable.
set role anon;
select test.expect_error('select public.me()', 'permission denied for function me');
select test.expect_error('select public.create_friend_code()', 'permission denied for function create_friend_code');
select test.expect_error('select * from public.profiles', 'permission denied for table profiles');

-- The authenticated role without a user id.
set role authenticated;
set request.jwt.claim.sub = '';
select test.expect_error('select public.me()', 'not_signed_in');

-- A: a new account has no username yet, and needs one for friend codes.
set request.jwt.claim.sub = :'a';
select test.check(public.me()->>'id' = :'a', 'me() returns the caller''s id');
select test.check(public.me()->>'username' is null, 'a new account has no username');
select test.expect_error('select public.create_friend_code()', 'no_username');

-- Usernames: 3-20 characters a-z, 0-9 and _, stored lowercase.
select test.expect_error($$select public.set_username('ab')$$, 'username_invalid');
select test.expect_error($$select public.set_username('has space')$$, 'username_invalid');
select test.expect_error($$select public.set_username('lena-1')$$, 'username_invalid');
select test.expect_error($$select public.set_username('jürgen')$$, 'username_invalid');
select test.expect_error($$select public.set_username(repeat('a', 21))$$, 'username_invalid');
select test.expect_error($$select public.set_username('')$$, 'username_invalid');
select test.expect_error($$select public.set_username(null)$$, 'username_invalid');
select test.check(public.set_username('  Lena ')->>'username' = 'lena', 'username is trimmed and lowercased');
select test.check(public.set_username('lena')->>'username' = 'lena', 'saving the same username again works');
select test.check(public.me()->>'username' = 'lena', 'me() returns the username');

-- B cannot take it, in any case.
set request.jwt.claim.sub = :'b';
select test.expect_error($$select public.set_username('LENA')$$, 'username_taken');
select test.check(public.set_username('max_2')->>'username' = 'max_2', 'B picks max_2');
select test.check(public.set_username('max')->>'username' = 'max', 'B changes to max');

set request.jwt.claim.sub = :'c';
select public.set_username('carl');

-- A's friend code: 32 hex characters, valid for 10 minutes.
set request.jwt.claim.sub = :'a';
select public.create_friend_code() as code_json \gset
select (:'code_json'::json)->>'code' as code_a \gset
select test.check(:'code_a' ~ '^[0-9a-f]{32}$', 'a code is 32 hex characters');
select test.check(((:'code_json'::json)->>'expires_at')::timestamptz
                  between now() + interval '9 minutes 59 seconds' and now() + interval '10 minutes 1 second',
                  'a code is valid for 10 minutes');
select test.expect_error(format('select public.redeem_friend_code(%L)', :'code_a'), 'own_code');

-- B scans it: friends on both sides.
set request.jwt.claim.sub = :'b';
select public.redeem_friend_code(:'code_a') as redeemed \gset
select test.check((:'redeemed'::json)->>'username' = 'lena', 'redeeming returns the friend''s username');
select test.check((:'redeemed'::json)->>'id' = :'a', 'redeeming returns the friend''s id');
select test.check(((:'redeemed'::json)->>'added')::boolean, 'the first scan adds the friend');
select test.check(not (public.redeem_friend_code(:'code_a')->>'added')::boolean, 'a second scan adds nothing');
select test.check(array(select username from public.list_friends()) = array['lena'], 'B sees lena');
set request.jwt.claim.sub = :'a';
select test.check(array(select username from public.list_friends()) = array['max'], 'A sees max');
select test.check((select since from public.list_friends()) <= now(), 'list_friends has the date');

-- Codes that are unknown, malformed or expired don't work.
set request.jwt.claim.sub = :'c';
select test.expect_error($$select public.redeem_friend_code('ffffffffffffffffffffffffffffffff')$$, 'code_invalid');
select test.expect_error($$select public.redeem_friend_code('x')$$, 'code_invalid');
select test.expect_error($$select public.redeem_friend_code(null)$$, 'code_invalid');
reset role;
update public.friend_codes set expires_at = now() - interval '1 second' where code = :'code_a';
set role authenticated;
set request.jwt.claim.sub = :'c';
select test.expect_error(format('select public.redeem_friend_code(%L)', :'code_a'), 'code_invalid');

-- D has no username yet and cannot add friends.
set request.jwt.claim.sub = :'a';
select public.create_friend_code()->>'code' as code_a2 \gset
set request.jwt.claim.sub = :'d';
select test.expect_error(format('select public.redeem_friend_code(%L)', :'code_a2'), 'no_username');

-- C adds A; A's friends are sorted by username.
set request.jwt.claim.sub = :'c';
select public.redeem_friend_code(:'code_a2');
set request.jwt.claim.sub = :'a';
select test.check(array(select username from public.list_friends()) = array['carl', 'max'], 'friends are sorted by name');

-- Asking for codes again and again keeps at most 2 live ones.
select public.create_friend_code();
select public.create_friend_code();
select public.create_friend_code();
reset role;
select test.check((select count(*) from public.friend_codes where user_id = :'a') <= 2, 'at most 2 codes per user are kept');

-- App users never touch the tables directly, not even their own rows.
set role authenticated;
set request.jwt.claim.sub = :'a';
select test.expect_error('select * from public.profiles', 'permission denied for table profiles');
select test.expect_error('select * from public.friend_codes', 'permission denied for table friend_codes');
select test.expect_error('select * from public.friendships', 'permission denied for table friendships');
select test.expect_error(format($$insert into public.friendships (user_a, user_b) values (%L, %L)$$, :'a', :'d'),
                         'permission denied for table friendships');
select test.expect_error(format($$update public.profiles set username = 'boss' where id = %L$$, :'a'),
                         'permission denied for table profiles');

-- Removing a friend ends it for both; removing a stranger is harmless.
set request.jwt.claim.sub = :'b';
select public.remove_friend(:'a');
select public.remove_friend(:'d');
select test.check(array(select username from public.list_friends()) = '{}'::text[], 'B has no friends left');
set request.jwt.claim.sub = :'a';
select test.check(array(select username from public.list_friends()) = array['carl'], 'A only has carl left');

-- Deleting the account removes everything of A.
select public.delete_account();
reset role;
select test.check(not exists (select 1 from auth.users where id = :'a'), 'the auth user is gone');
select test.check(not exists (select 1 from public.profiles where id = :'a'), 'the profile is gone');
select test.check(not exists (select 1 from public.friend_codes where user_id = :'a'), 'the codes are gone');
select test.check(not exists (select 1 from public.friendships where :'a' in (user_a, user_b)), 'the friendships are gone');
set role authenticated;
set request.jwt.claim.sub = :'c';
select test.check(array(select username from public.list_friends()) = '{}'::text[], 'carl lost lena');
-- The name is free again.
select test.check(public.set_username('lena')->>'username' = 'lena', 'a deleted account''s name can be taken');

\echo all server tests passed
