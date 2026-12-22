#!/usr/bin/env python3
"""Publish the built Cheeko Gotchi firmware into tools/app_site/private/firmware.

Run after building the board's firmware:
    build_firmware.py v1 build/host-esp32s3-gotchi
    build_firmware.py v2 build/host-esp32s3-gotchi-v2
Writes the update parts (bootloader, partition table, OTA data, app) and that
board's entry in manifest.json; the site detects the board and picks the entry.
"Update" leaves the App Store alone; "Full reset" erases the chip first and
flashes the same parts, so the Gotchi starts with no apps.
"""
import datetime
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

BOARD, BUILD = sys.argv[1], Path(sys.argv[2]).resolve()
SOURCE = BUILD.parents[1]  # the checkout the firmware was built from
OUT = Path(__file__).resolve().parent / "private/firmware"


def main():
    if BOARD not in ("v1", "v2"):
        sys.exit("board must be v1 or v2")
    OUT.mkdir(parents=True, exist_ok=True)
    args = json.loads((BUILD / "flasher_args.json").read_text())
    update = []
    for offset, rel in sorted(args["flash_files"].items(), key=lambda item: int(item[0], 16)):
        name = f"{BOARD}-{Path(rel).name}"
        shutil.copyfile(BUILD / rel, OUT / name)
        update.append({"file": name, "offset": int(offset, 16)})
    cmake = (SOURCE / "firmware/espressif/CMakeLists.txt").read_text()
    version = re.search(r'set\(PROJECT_VER "([^"]+)"\)', cmake).group(1)
    commit = subprocess.run(["git", "rev-parse", "--short", "HEAD"], cwd=SOURCE, capture_output=True, text=True).stdout.strip()
    path = OUT / "manifest.json"
    manifest = json.loads(path.read_text())
    manifest["boards"][BOARD] = {"version": version, "commit": commit, "built": datetime.date.today().isoformat(),
                                 "update": update, "full": update}
    path.write_text(json.dumps(manifest, indent=2))
    print(json.dumps(manifest, indent=2))


if __name__ == "__main__":
    main()
