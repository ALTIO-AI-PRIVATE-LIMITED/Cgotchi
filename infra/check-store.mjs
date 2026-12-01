import { createHash } from 'node:crypto';
import { readFileSync, statSync } from 'node:fs';

function readJson(file) {
  return JSON.parse(readFileSync(file, 'utf8'));
}

for (const file of ['index.html', 'logo.svg', '.vercelignore', 'api/file.js']) {
  if (!statSync(file).size) throw new Error(`Empty required store file: ${file}`);
}
for (const file of ['app_info.json', 'package.json', 'package-lock.json', 'vercel.json']) {
  readJson(file);
}

const { apps } = readJson('private/apps/index.json');
if (!Array.isArray(apps) || apps.length === 0) throw new Error('Store catalog is empty.');

for (const app of apps) {
  if (!/^apps\/[a-zA-Z0-9._-]+\.bundle\.bin$/.test(app.file)) {
    throw new Error(`Invalid bundle path: ${app.file}`);
  }
  const payload = readFileSync(`private/${app.file}`);
  const hash = createHash('sha256').update(payload).digest('hex');
  if (payload.length !== app.sizeBytes || hash !== app.sha256) {
    throw new Error(`Bundle does not match its catalog entry: ${app.file}`);
  }
}

const firmware = readJson('private/firmware/manifest.json');
for (const parts of [firmware.update, firmware.full]) {
  if (!Array.isArray(parts) || parts.length === 0) throw new Error('Firmware manifest is incomplete.');
  for (const { file } of parts) {
    if (!/^[a-zA-Z0-9._-]+\.bin$/.test(file) || !statSync(`private/firmware/${file}`).size) {
      throw new Error(`Invalid firmware file: ${file}`);
    }
  }
}

console.log(`Validated ${apps.length} app bundles and the firmware manifest.`);
