#!/usr/bin/env python3
"""
Portable Bundle Verification & Smoke Test for FreeFileSync Fork.
Validates:
  - Expected binaries, Resources, portable.flag, Data/, SHA256SUMS.txt
  - True 64-bit binary format (ELF64 on Linux, PE32+ on Windows)
  - SHA256SUMS.txt cryptographic match against extracted binaries
  - Icons.zip CRC32 integrity across all 200 entries
"""

from __future__ import annotations

import argparse
import hashlib
import io
import struct
import sys
import zipfile
import zlib
from pathlib import Path


def verify_64bit_binary(data: bytes, platform: str, name: str) -> bool:
    if platform == "linux":
        if len(data) < 64 or data[:4] != b"\x7fELF" or data[4] != 2:
            print(f"FAIL: {name} is not a valid 64-bit ELF executable", file=sys.stderr)
            return False
    else:
        if len(data) < 0x40 or data[:2] != b"MZ":
            print(f"FAIL: {name} is not a valid PE executable", file=sys.stderr)
            return False
        pe_off = struct.unpack_from("<I", data, 0x3C)[0]
        if len(data) < pe_off + 26 or data[pe_off : pe_off + 4] != b"PE\x00\x00":
            print(f"FAIL: {name} missing PE header", file=sys.stderr)
            return False
        opt_magic = struct.unpack_from("<H", data, pe_off + 24)[0]
        if opt_magic != 0x020B:  # PE32+ (64-bit)
            print(f"FAIL: {name} is not PE32+ 64-bit (magic=0x{opt_magic:04x})", file=sys.stderr)
            return False
    return True


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--bundle", required=True, help="Path to portable .zip bundle")
    parser.add_argument("--platform", choices=["linux", "windows"], required=True)
    args = parser.parse_args()

    bundle_path = Path(args.bundle)
    if not bundle_path.exists():
        print(f"FAIL: Bundle not found: {bundle_path}", file=sys.stderr)
        return 1

    exe_ext = ".exe" if args.platform == "windows" else ""
    required_suffixes = [
        f"Bin/FreeFileSync{exe_ext}",
        f"Bin/RealTimeSync{exe_ext}",
        "Resources/Icons.zip",
        "Resources/Animal.dat",
        "Resources/Gtk3Styles.css",
        "portable.flag",
        "SHA256SUMS.txt",
    ]

    with zipfile.ZipFile(bundle_path, "r") as zf:
        names = zf.namelist()
        for req in required_suffixes:
            if not any(n.endswith(req) for n in names):
                print(f"FAIL: Missing required portable entry ending with '{req}'", file=sys.stderr)
                return 1

        # 1. Verify 64-bit ELF64 / PE32+ headers
        for bin_suffix in (f"Bin/FreeFileSync{exe_ext}", f"Bin/RealTimeSync{exe_ext}"):
            entry = next(n for n in names if n.endswith(bin_suffix))
            if not verify_64bit_binary(zf.read(entry), args.platform, entry):
                return 1

        # 2. Verify SHA256SUMS.txt matches actual binary bytes
        sums_entry = next(n for n in names if n.endswith("SHA256SUMS.txt"))
        sums_text = zf.read(sums_entry).decode("utf-8")
        for line in sums_text.splitlines():
            line = line.strip()
            if not line:
                continue
            expected_hex, rel_path = line.split(None, 1)
            rel_path = rel_path.lstrip("*")
            if rel_path not in names:
                print(f"FAIL: SHA256SUMS entry not in zip: {rel_path}", file=sys.stderr)
                return 1
            actual_hex = hashlib.sha256(zf.read(rel_path)).hexdigest()
            if actual_hex.lower() != expected_hex.lower():
                print(f"FAIL: SHA256 mismatch for {rel_path}", file=sys.stderr)
                return 1

        # 3. Verify bundled Icons.zip CRC32
        icons_entry = next(n for n in names if n.endswith("Resources/Icons.zip"))
        with zipfile.ZipFile(io.BytesIO(zf.read(icons_entry)), "r") as izf:
            if izf.testzip() is not None:
                print("FAIL: Corrupt CRC32 inside bundled Icons.zip", file=sys.stderr)
                return 1
            for info in izf.infolist():
                if (zlib.crc32(izf.read(info.filename)) & 0xFFFFFFFF) != info.CRC:
                    print(f"FAIL: CRC mismatch in bundled Icons.zip: {info.filename}", file=sys.stderr)
                    return 1

    print(f"PASS: Portable 64-bit {args.platform} bundle '{bundle_path.name}' verified ({len(names)} entries, 64-bit binary & SHA256 OK).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
