# Thinking Orb

A glowing orb that shows what an AI is doing: it breathes when idle, ripples while listening,
swirls and morphs while thinking, and pops green when done.

| Control | Action |
|---|---|
| Tap / BOOT | Next state: idle, listening, thinking, done |
| Hold 1 s | Demo mode: cycles the states on its own (good for filming) |
| VOL- / VOL+ | Change colour (remembered) |

```sh
python3 tools/cgotchi --transport usb run guest/apps/thinking-orb
```
