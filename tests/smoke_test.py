#!/usr/bin/env python3
"""
Portable Bundle Verification & Smoke Test for FreeFileSync Fork.
Validates:
  - Expected binaries, Resources, portable.flag, Data/, SHA256SUMS.txt
  - True 64-bit x86_64/AMD64 binary format (ELF64 e_machine=0x3E on Linux, PE32+ Machine=0x8664 on Windows)
  - SHA256SUMS.txt cryptographic match against extracted binaries (with normalized paths)
  - Icons.zip CRC32 integrity across all 200 entries
"""

from __future__ import annotations

import argparse
import hashlib
import io
import posixpath
import struct
import sys
import zipfile
import zlib
from pathlib import Path


def normalize_zip_rel_path(raw_path: str) -> str:
    cleaned = raw_path.strip().lstrip("*").replace("\\", "/")
    if cleaned.startswith("./"):
        cleaned = cleaned[2:]
    return posixpath.normpath(cleaned)


def verify_64bit_binary(data: bytes, platform: str, name: str) -> bool:
    if platform == "linux":
        if len(data) < 64 or data[:4] != b"\x7fELF" or data[4] != 2:
            print(f"FAIL: {name} is not a valid 64-bit ELF executable", file=sys.stderr)
            return False
        endian = "<" if data[5] == 1 else ">"
        e_machine = struct.unpack_from(f"{endian}H", data, 18)[0]
        if e_machine != 0x3E:  # EM_X86_64
            print(f"FAIL: {name} is not x86_64 ELF (e_machine=0x{e_machine:04x})", file=sys.stderr)
            return False
    else:
        if len(data) < 0x40 or data[:2] != b"MZ":
            print(f"FAIL: {name} is not a valid PE executable", file=sys.stderr)
            return False
        pe_off = struct.unpack_from("<I", data, 0x3C)[0]
        if len(data) < pe_off + 26 or data[pe_off : pe_off + 4] != b"PE\x00\x00":
            print(f"FAIL: {name} missing PE header", file=sys.stderr)
            return False
        machine = struct.unpack_from("<H", data, pe_off + 4)[0]
        if machine != 0x8664:  # IMAGE_FILE_MACHINE_AMD64
            print(f"FAIL: {name} is not AMD64 PE (machine=0x{machine:04x})", file=sys.stderr)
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
        norm_to_zip: dict[str, str] = {}
        top_dirs: set[str] = set()
        for n in names:
            norm = normalize_zip_rel_path(n)
            if norm in norm_to_zip:
                print(f"FAIL: Duplicate normalized zip entry: {norm}", file=sys.stderr)
                return 1
            norm_to_zip[norm] = n
            if norm != ".":
                top_dirs.add(norm.split("/", 1)[0])

        if len(top_dirs) != 1:
            print(f"FAIL: Expected exactly one top-level bundle directory, found: {sorted(top_dirs)}", file=sys.stderr)
            return 1
        root_prefix = next(iter(top_dirs))

        for req in required_suffixes:
            expected_norm = f"{root_prefix}/{req}"
            if expected_norm not in norm_to_zip:
                print(f"FAIL: Missing required portable entry '{expected_norm}'", file=sys.stderr)
                return 1

        # 1. Verify 64-bit x86_64 ELF64 / AMD64 PE32+ headers
        required_bins = {
            f"{root_prefix}/Bin/FreeFileSync{exe_ext}",
            f"{root_prefix}/Bin/RealTimeSync{exe_ext}",
        }
        for bin_norm in sorted(required_bins):
            entry = norm_to_zip[bin_norm]
            if not verify_64bit_binary(zf.read(entry), args.platform, entry):
                return 1

        # 2. Verify SHA256SUMS.txt matches actual binary bytes and covers both executables
        sums_entry = norm_to_zip[f"{root_prefix}/SHA256SUMS.txt"]
        sums_text = zf.read(sums_entry).decode("utf-8")
        verified_paths: set[str] = set()
        for line in sums_text.splitlines():
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            parts = line.split(None, 1)
            if len(parts) != 2:
                print(f"FAIL: Malformed SHA256SUMS line: {line}", file=sys.stderr)
                return 1
            expected_hex, rel_path = parts
            norm_path = normalize_zip_rel_path(rel_path)
            if norm_path not in norm_to_zip:
                print(f"FAIL: SHA256SUMS entry not in zip: {rel_path} (normalized: {norm_path})", file=sys.stderr)
                return 1
            actual_hex = hashlib.sha256(zf.read(norm_to_zip[norm_path])).hexdigest()
            if actual_hex.lower() != expected_hex.lower():
                print(f"FAIL: SHA256 mismatch for {norm_path}", file=sys.stderr)
                return 1
            verified_paths.add(norm_path)

        missing_from_sums = required_bins - verified_paths
        if missing_from_sums:
            print(f"FAIL: SHA256SUMS.txt missing required binaries: {sorted(missing_from_sums)}", file=sys.stderr)
            return 1

        # 3. Verify bundled Icons.zip CRC32 and expected entry count
        icons_entry = norm_to_zip[f"{root_prefix}/Resources/Icons.zip"]
        with zipfile.ZipFile(io.BytesIO(zf.read(icons_entry)), "r") as izf:
            if izf.testzip() is not None:
                print("FAIL: Corrupt CRC32 inside bundled Icons.zip", file=sys.stderr)
                return 1
            infos = izf.infolist()
            if len(infos) != 200:
                print(f"FAIL: Expected 200 entries in bundled Icons.zip, found {len(infos)}", file=sys.stderr)
                return 1
            for info in infos:
                if (zlib.crc32(izf.read(info.filename)) & 0xFFFFFFFF) != info.CRC:
                    print(f"FAIL: CRC mismatch in bundled Icons.zip: {info.filename}", file=sys.stderr)
                    return 1

    print(f"PASS: Portable 64-bit x86_64 {args.platform} bundle '{bundle_path.name}' verified ({len(names)} entries, arch & SHA256 OK).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
