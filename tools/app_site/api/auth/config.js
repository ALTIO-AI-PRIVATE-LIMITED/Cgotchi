import { authConfigured, startLogin } from '../../lib/auth.js';

export default function handler(req, res) {
  res.setHeader('Cache-Control', 'private, no-store');
  if (req.method !== 'GET') return res.status(405).end();
  if (!authConfigured()) return res.status(503).json({ error: 'Google sign-in is unavailable.' });
  res.status(200).json({ googleClientId: process.env.GOOGLE_CLIENT_ID, nonce: startLogin(req, res) });
}
