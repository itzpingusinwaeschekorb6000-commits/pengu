create table if not exists public.profiles (
    id uuid primary key references auth.users (id) on delete cascade,
    username text not null unique check (username ~ '^[a-z0-9_]{3,20}$'),
    created_at timestamptz not null default now()
);

create table if not exists public.friend_codes (
    code text primary key,
    user_id uuid not null references public.profiles (id) on delete cascade,
    expires_at timestamptz not null
);
create index if not exists friend_codes_user_id on public.friend_codes (user_id);

create table if not exists public.friendships (
    user_a uuid not null references public.profiles (id) on delete cascade,
    user_b uuid not null references public.profiles (id) on delete cascade,
    created_at timestamptz not null default now(),
    primary key (user_a, user_b),
    check (user_a < user_b)
);
create index if not exists friendships_user_b on public.friendships (user_b);

alter table public.profiles enable row level security;
alter table public.friend_codes enable row level security;
alter table public.friendships enable row level security;
revoke all on table public.profiles, public.friend_codes, public.friendships from public, anon, authenticated;

create schema if not exists pengu_private;
revoke all on schema pengu_private from public;

create or replace function pengu_private.caller() returns uuid
language plpgsql stable set search_path = ''
as $$
declare
    uid uuid := auth.uid();
begin
    if uid is null then
        raise exception 'not_signed_in';
    end if;
    return uid;
end $$;

create or replace function pengu_private.caller_with_username() returns uuid
language plpgsql stable set search_path = ''
as $$
declare
    uid uuid := pengu_private.caller();
begin
    if not exists (select 1 from public.profiles where id = uid) then
        raise exception 'no_username';
    end if;
    return uid;
end $$;

create or replace function public.me() returns json
language plpgsql stable security definer set search_path = ''
as $$
declare
    uid uuid := pengu_private.caller();
begin
    return json_build_object('id', uid, 'username', (select username from public.profiles where id = uid));
end $$;

create or replace function public.set_username(new_username text) returns json
language plpgsql volatile security definer set search_path = ''
as $$
declare
    uid uuid := pengu_private.caller();
    name text := lower(btrim(coalesce(new_username, '')));
begin
    if name !~ '^[a-z0-9_]{3,20}$' then
        raise exception 'username_invalid';
    end if;
    begin
        insert into public.profiles (id, username) values (uid, name)
        on conflict (id) do update set username = excluded.username;
    exception when unique_violation then
        raise exception 'username_taken';
    end;
    return json_build_object('username', name);
end $$;

create or replace function public.create_friend_code() returns json
language plpgsql volatile security definer set search_path = ''
as $$
declare
    uid uuid := pengu_private.caller_with_username();
    new_code text := replace(gen_random_uuid()::text, '-', '');
    lifetime interval := interval '10 minutes';
    expires timestamptz := now() + lifetime;
begin
    delete from public.friend_codes
    where user_id = uid
      and (expires_at <= now()
           or code not in (select code from public.friend_codes
                           where user_id = uid and expires_at > now()
                           order by expires_at desc limit 1));
    insert into public.friend_codes (code, user_id, expires_at) values (new_code, uid, expires);
    -- expires_in lets devices with a wrong clock count down correctly.
    return json_build_object('code', new_code, 'expires_at', expires,
                             'expires_in', extract(epoch from lifetime)::int);
end $$;

create or replace function public.redeem_friend_code(friend_code text) returns json
language plpgsql volatile security definer set search_path = ''
as $$
declare
    uid uuid := pengu_private.caller_with_username();
    owner uuid;
    inserted integer;
begin
    select user_id into owner from public.friend_codes
    where code = lower(btrim(friend_code)) and expires_at > now();
    if owner is null then
        raise exception 'code_invalid';
    end if;
    if owner = uid then
        raise exception 'own_code';
    end if;
    insert into public.friendships (user_a, user_b)
    values (least(uid, owner), greatest(uid, owner))
    on conflict do nothing;
    get diagnostics inserted = row_count;
    return json_build_object('id', owner,
                             'username', (select username from public.profiles where id = owner),
                             'added', inserted > 0);
end $$;

create or replace function public.list_friends()
returns table (id uuid, username text, since timestamptz)
language plpgsql stable security definer set search_path = ''
as $$
declare
    uid uuid := pengu_private.caller();
begin
    return query
        select p.id, p.username, f.created_at
        from public.friendships f
        join public.profiles p on p.id = case when f.user_a = uid then f.user_b else f.user_a end
        where uid in (f.user_a, f.user_b)
        order by p.username;
end $$;

create or replace function public.remove_friend(friend_id uuid) returns void
language plpgsql volatile security definer set search_path = ''
as $$
declare
    uid uuid := pengu_private.caller();
begin
    delete from public.friendships
    where user_a = least(uid, friend_id) and user_b = greatest(uid, friend_id);
end $$;

create or replace function public.delete_account() returns void
language plpgsql volatile security definer set search_path = ''
as $$
declare
    uid uuid := pengu_private.caller();
begin
    delete from auth.users where id = uid;
end $$;

revoke all on function
    pengu_private.caller(), pengu_private.caller_with_username()
from public, anon, authenticated;
revoke all on function
    public.me(), public.set_username(text), public.create_friend_code(),
    public.redeem_friend_code(text), public.list_friends(),
    public.remove_friend(uuid), public.delete_account()
from public, anon;
grant execute on function
    public.me(), public.set_username(text), public.create_friend_code(),
    public.redeem_friend_code(text), public.list_friends(),
    public.remove_friend(uuid), public.delete_account()
to authenticated;
