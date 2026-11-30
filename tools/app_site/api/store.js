// The Gotchi store now serves ONLY our own prebuilt apps (private/apps/index.json).
// The upstream micropixel.ai catalog is intentionally disabled: it lists other
// developers' apps for different hardware, which installed empty on our Gotchis.
// To re-enable the upstream "More apps" section later, restore the fetch relay below.

export default async function handler(req, res) {
  res.setHeader('Cache-Control', 'no-store');
  res.status(200).json({ apps: [], devices: [] });
}
