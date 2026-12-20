#!/usr/bin/env python3
"""Change the texts of the CGotchi Text Buttons App from a Mac.

The Gotchi must be on Wi-Fi with Text Buttons open. Examples:

    textbuttons.py                        show both buttons
    textbuttons.py set 1 "Good morning!"  change button 1's text
    textbuttons.py set 2 "git pull\\n"     \\n presses Enter, \\t Tab, \\\\ is a backslash
    textbuttons.py name 1 "Greeting"      change button 1's label
    textbuttons.py press 2                type button 2 now (a test)
    textbuttons.py edit                   asks for each text in turn

The Gotchi is found by Bonjour; if that fails, pass --host <ip> (the IP is on
the Gotchi screen). The last address that worked is remembered.
Only US-keyboard characters are typed (letters, digits, punctuation).
"""

from __future__ import annotations

import argparse
import json
import os
import re
import select
import shutil
import socket
import subprocess
import sys
import time
from pathlib import Path

PORT = 7335
SERVICE = "_cgotchi-text._tcp"
INSTANCE = "CGotchi Text Buttons"
CONFIG = Path.home() / ".cgotchi" / "textbuttons.json"


def remembered_host() -> str | None:
    try:
        return json.loads(CONFIG.read_text()).get("host")
    except (OSError, ValueError):
        return None


def remember(host: str) -> None:
    CONFIG.parent.mkdir(parents=True, exist_ok=True)
    CONFIG.write_text(json.dumps({"host": host}))


def discover() -> str | None:
    """Looks up the Gotchi's Bonjour advert with macOS dns-sd."""
    if not shutil.which("dns-sd"):
        return None
    try:
        proc = subprocess.Popen(["dns-sd", "-L", INSTANCE, SERVICE, "local"],
                                stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
    except OSError:
        return None
    host = None
    deadline = time.time() + 4
    try:
        while time.time() < deadline and host is None:
            ready, _, _ = select.select([proc.stdout], [], [], 0.5)
            if ready:
                match = re.search(r"can be reached at (\S+?)\.?:(\d+)", proc.stdout.readline())
                if match:
                    host = match.group(1)
    finally:
        proc.kill()
    return host


def connect(host: str | None) -> socket.socket:
    candidates = [host] if host else [os.environ.get("CGOTCHI_HOST"), remembered_host(), discover()]
    for candidate in candidates:
        if not candidate:
            continue
        try:
            conn = socket.create_connection((candidate, PORT), timeout=4)
        except OSError:
            continue
        remember(candidate)
        return conn
    sys.exit("Gotchi not found. Open Text Buttons on it (Wi-Fi on), or pass --host <ip shown on its screen>.")


class Gotchi:
    def __init__(self, host: str | None):
        self.conn = connect(host)
        self.buffer = b""

    def line(self) -> str:
        while b"\n" not in self.buffer:
            data = self.conn.recv(4096)
            if not data:
                sys.exit("The Gotchi closed the connection.")
            self.buffer += data
        line, self.buffer = self.buffer.split(b"\n", 1)
        return line.decode("utf-8", "replace")

    def command(self, text: str) -> str:
        self.conn.sendall(text.encode("utf-8") + b"\n")
        reply = self.line()
        if reply.startswith("ERR"):
            sys.exit(f"Gotchi: {reply[4:]}")
        return reply

    def buttons(self) -> list[tuple[str, str, str]]:
        self.conn.sendall(b"GET\n")
        rows = []
        while (line := self.line()) != "END":
            number, name, text = (line.split("\t", 2) + ["", ""])[:3]
            rows.append((number, name, text))
        return rows


BUTTONS = [str(n) for n in range(1, 7)]


def encode(text: str) -> str:
    # Real line breaks and tabs (e.g. from $'...' in the shell) become escapes;
    # \n, \t and \\ typed by hand pass through as they are.
    return text.replace("\r\n", "\n").replace("\n", "\\n").replace("\t", "\\t")


def show(gotchi: Gotchi) -> None:
    for number, name, text in gotchi.buttons():
        print(f"{number}  {name}\n   {text}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--host", help="Gotchi IP address (shown on its screen)")
    sub = parser.add_subparsers(dest="action")
    sub.add_parser("show", help="show the buttons (default)")
    count_parser = sub.add_parser("count", help="set how many buttons the Gotchi shows (1-6)")
    count_parser.add_argument("number", choices=BUTTONS)
    set_parser = sub.add_parser("set", help="change a button's text")
    set_parser.add_argument("button", choices=BUTTONS)
    set_parser.add_argument("text", nargs="+")
    name_parser = sub.add_parser("name", help="change a button's label")
    name_parser.add_argument("button", choices=BUTTONS)
    name_parser.add_argument("label", nargs="+")
    press_parser = sub.add_parser("press", help="type a button's text now")
    press_parser.add_argument("button", choices=BUTTONS)
    sub.add_parser("edit", help="type new texts at prompts")
    args = parser.parse_args()

    gotchi = Gotchi(args.host)
    if args.action == "count":
        gotchi.command(f"COUNT {args.number}")
        print(f"The Gotchi now shows {args.number} button(s).")
    elif args.action == "set":
        gotchi.command(f"SET {args.button} {encode(' '.join(args.text))}")
        print(f"Button {args.button} updated.")
    elif args.action == "name":
        gotchi.command(f"NAME {args.button} {' '.join(args.label)[:24]}")
        print(f"Button {args.button} renamed.")
    elif args.action == "press":
        gotchi.command(f"PRESS {args.button}")
    elif args.action == "edit":
        for number, name, text in gotchi.buttons():
            print(f"\nButton {number} ({name}) now types:\n   {text}")
            new = input("New text (Enter keeps it, \\n = Enter key): ")
            if new:
                gotchi.command(f"SET {number} {encode(new)}")
            label = input(f"New label (Enter keeps \"{name}\"): ")
            if label:
                gotchi.command(f"NAME {number} {label[:24]}")
        print()
        show(gotchi)
    else:
        show(gotchi)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
