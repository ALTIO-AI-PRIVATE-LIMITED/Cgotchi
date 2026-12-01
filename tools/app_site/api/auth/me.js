import { clearLogin, clearSession, sessionEmail } from '../../lib/auth.js';
import { isAdmin } from '../../lib/submissions.js';

export default function handler(req, res) {
  res.setHeader('Cache-Control', 'private, no-store');
  if (req.method === 'POST') {
    if (req.headers['content-type']?.split(';')[0] !== 'application/json') return res.status(415).end();
    res.setHeader('Set-Cookie', [clearSession(), clearLogin()]);
    return res.status(200).json({ email: null });
  }
  if (req.method !== 'GET') return res.status(405).end();
  const email = sessionEmail(req);
  const analyticsEnabled = Boolean(email) && process.env.VERCEL_ENV === 'production';
  res.status(email ? 200 : 401).json({ email, admin: isAdmin(email), analyticsEnabled });
}
