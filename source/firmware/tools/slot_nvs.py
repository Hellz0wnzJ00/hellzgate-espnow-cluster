#!/usr/bin/env python3
"""Create an offline NVS image for a standalone Master or Node."""

import argparse
import csv
import getpass
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("role", choices=("master", "node"))
    parser.add_argument("--slot", type=int, help="1 through 20 for a Node")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()

    if args.role == "node" and args.slot not in range(1, 21):
        parser.error("A Node requires a unique --slot between 1 and 20.")
    if args.role == "master" and args.slot is not None:
        parser.error("The Master has no Node slot.")
    if args.out.exists():
        parser.error("The output file already exists.")

    sdk = Path(os.environ.get("IDF_PATH", ""))
    generator = sdk / "components/nvs_flash/nvs_partition_generator/nvs_partition_gen.py"
    if not generator.is_file():
        parser.error("Activate the pinned ESP-IDF environment first.")

    ssid = input("Hotspot SSID: ")
    password = getpass.getpass("Hotspot password: ")
    if not 1 <= len(ssid.encode("utf-8")) <= 32 or any(ord(c) < 32 or ord(c) == 127 for c in ssid):
        parser.error("Use a printable SSID of 1 to 32 UTF-8 bytes.")
    if not 8 <= len(password) <= 63 or any(not 32 <= ord(c) <= 126 for c in password):
        parser.error("Use 8 to 63 printable ASCII characters for the password.")

    with tempfile.TemporaryDirectory(prefix="hellzgate-nvs-") as temp:
        config = Path(temp) / "settings.csv"
        with config.open("w", newline="", encoding="utf-8") as handle:
            rows = csv.writer(handle)
            rows.writerow(("key", "type", "encoding", "value"))
            rows.writerow(("hgsense", "namespace", "", ""))
            rows.writerow(("ssid", "data", "string", ssid))
            rows.writerow(("password", "data", "string", password))
            if args.role == "node":
                rows.writerow(("hellzgate", "namespace", "", ""))
                rows.writerow(("node_id", "data", "u8", args.slot - 1))
        image = Path(temp) / "settings.bin"
        subprocess.run(
            [sys.executable, str(generator), "generate", str(config), str(image), "0x5000"],
            check=True,
        )
        with args.out.open("xb") as output:
            output.write(image.read_bytes())

    print("Created a private NVS image. NVS offset 0x9000, size 0x5000.")


if __name__ == "__main__":
    main()

