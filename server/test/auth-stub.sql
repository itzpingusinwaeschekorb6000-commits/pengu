-- A small stand-in for what Supabase provides, so schema.sql can be tested
-- on a plain local Postgres: the API roles, auth.users and auth.uid(), and
-- Supabase's default grants on the public schema (which schema.sql must
-- take back).

create role anon nologin;
create role authenticated nologin;

create schema auth;
grant usage on schema auth to anon, authenticated;

create table auth.users (
    id uuid primary key default gen_random_uuid(),
    email text
);

-- Supabase reads the signed-in user's id from the request's JWT; the tests
-- set it with: set request.jwt.claim.sub = '<uuid>'.
create function auth.uid() returns uuid
language sql stable
as $$ select nullif(current_setting('request.jwt.claim.sub', true), '')::uuid $$;

grant usage on schema public to anon, authenticated;
alter default privileges in schema public grant all on tables to anon, authenticated;
alter default privileges in schema public grant all on functions to anon, authenticated;
alter default privileges in schema public grant all on sequences to anon, authenticated;
