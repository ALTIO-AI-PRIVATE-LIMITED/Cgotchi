import { createHmac, randomBytes, timingSafeEqual } from 'node:crypto';

const SESSION = '__Host-gotchi_session';
const LOGIN = '__Host-gotchi_login';
const SESSION_SECONDS = 30 * 86400;
const LOGIN_SECONDS = 10 * 60;

export function authConfigured() {
  return Boolean(process.env.GOOGLE_CLIENT_ID && process.env.SESSION_SECRET?.length >= 32);
}

function cookie(name, value, seconds) {
  return `${name}=${value}; Path=/; HttpOnly; Secure; SameSite=Lax; Max-Age=${seconds}`;
}

function signature(name, data) {
  return createHmac('sha256', process.env.SESSION_SECRET).update(`${name}|${data}`).digest('base64url');
}

function signedCookie(name, value, seconds) {
  const data = `${Buffer.from(value).toString('base64url')}.${Date.now() + seconds * 1000}`;
  return cookie(name, `${data}.${signature(name, data)}`, seconds);
}

function readCookie(req, name) {
  if (!authConfigured()) return null;
  const prefix = `${name}=`;
  const entry = (req.headers.cookie || '').split(/;\s*/).find(part => part.startsWith(prefix));
  const match = entry?.slice(prefix.length).match(/^([\w-]+)\.(\d+)\.([\w-]{43})$/);
  if (!match) return null;
  const [, encoded, expires, sig] = match;
  if (Number(expires) <= Date.now()) return null;
  const expected = signature(name, `${encoded}.${expires}`);
  if (!timingSafeEqual(Buffer.from(sig), Buffer.from(expected))) return null;
  return Buffer.from(encoded, 'base64url').toString();
}

export function startLogin(req, res) {
  const existing = loginNonce(req);
  if (existing) return existing;
  const nonce = randomBytes(32).toString('base64url');
  res.setHeader('Set-Cookie', signedCookie(LOGIN, nonce, LOGIN_SECONDS));
  return nonce;
}

export function loginNonce(req) {
  return readCookie(req, LOGIN);
}

export function sessionCookie(email) {
  return signedCookie(SESSION, email, SESSION_SECONDS);
}

export function clearLogin() {
  return cookie(LOGIN, '', 0);
}

export function clearSession() {
  return cookie(SESSION, '', 0);
}

export function sessionEmail(req) {
  return readCookie(req, SESSION);
}

export function requireSession(req, res) {
  res.setHeader('Cache-Control', 'private, no-store');
  const email = sessionEmail(req);
  if (!email) res.status(401).json({ error: 'Sign in first' });
  return email;
}
