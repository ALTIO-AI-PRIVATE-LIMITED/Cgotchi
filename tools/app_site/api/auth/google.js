import { createRemoteJWKSet, jwtVerify } from 'jose';
import { authConfigured, clearLogin, loginNonce, sessionCookie } from '../../lib/auth.js';

const googleKeys = createRemoteJWKSet(new URL('https://www.googleapis.com/oauth2/v3/certs'));

export default async function handler(req, res) {
  res.setHeader('Cache-Control', 'private, no-store');
  if (req.method !== 'POST') return res.status(405).end();
  if (!authConfigured()) return res.status(503).json({ error: 'Google sign-in is unavailable.' });
  const { credential } = req.body || {};
  if (typeof credential !== 'string' || !credential || credential.length > 8192 ||
      req.headers['content-type']?.split(';')[0] !== 'application/json') {
    return res.status(400).json({ error: 'Missing or invalid Google credential.' });
  }

  const nonce = loginNonce(req);
  if (!nonce) return res.status(401).json({ error: 'Sign-in expired. Reload the page and try again.' });
  let email;
  try {
    const { payload } = await jwtVerify(credential, googleKeys, {
      algorithms: ['RS256'],
      audience: process.env.GOOGLE_CLIENT_ID,
      issuer: ['https://accounts.google.com', 'accounts.google.com'],
      requiredClaims: ['exp', 'sub', 'iat'],
    });
    if (payload.nonce !== nonce || payload.email_verified !== true ||
        typeof payload.email !== 'string' || !payload.email || typeof payload.sub !== 'string' || !payload.sub) {
      return res.status(401).json({ error: 'Google sign-in could not be verified. Reload the page and try again.' });
    }
    email = payload.email.toLowerCase();
  } catch {
    return res.status(401).json({ error: 'Google sign-in could not be verified. Try again.' });
  }
  res.setHeader('Set-Cookie', [sessionCookie(email), clearLogin()]);
  res.status(200).json({ email });
}
