import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { sessionEmail } from '../lib/auth.js';

const types = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.json': 'application/json',
  '.png': 'image/png',
  '.jpg': 'image/jpeg',
};

export default async function handler(req, res) {
  res.setHeader('Cache-Control', 'private, no-store');
  res.setHeader('X-Content-Type-Options', 'nosniff');
  if (req.method !== 'GET' && req.method !== 'HEAD') return res.status(405).end();

  const { asset } = req.query;
  if (typeof asset !== 'string' ||
      !/^(?:index\.html|app\.js|gotchi-usb\.js|app_info\.json|covers\/[\w.-]+\.png|help\/usb-port\.jpg)$/.test(asset)) {
    return res.status(404).end();
  }
  if (!sessionEmail(req)) {
    if (asset !== 'index.html') return res.status(401).json({ error: 'Sign in first' });
    res.setHeader('Location', '/sign-in.html');
    return res.status(302).end();
  }

  let contents;
  try {
    contents = await readFile(path.join(process.cwd(), asset));
  } catch {
    return res.status(404).end();
  }
  res.setHeader('Content-Type', types[path.extname(asset)]);
  res.setHeader('Content-Length', contents.length);
  if (req.method === 'HEAD') return res.status(200).end();
  res.status(200).send(contents);
}
