#!/usr/bin/env python3
"""
4-Zone Upstream Hygiene Gate for FreeFileSync Fork.
Verifies:
  1. FreeFileSync/Build/Resources/Icons.zip CRC32 integrity (exactly 200 entries)
  2. patches/upstream/*.patch validity
  3. Zone-1 boundary enforcement against upstream-mirror (if present in git)
"""

from __future__ import annotations

import subprocess
import sys
import zipfile
import zlib
from pathlib import Path

# Exact Zone-1 files allowed to carry minimal Zone-2 hook patches
ALLOWED_ZONE1_PATCHED_FILES = {
    "FreeFileSync/Source/Makefile",
    "FreeFileSync/Source/RealTimeSync/Makefile",
    "FreeFileSync/Source/application.cpp",
    "FreeFileSync/Source/RealTimeSync/application.cpp",
    "FreeFileSync/Source/ffs_paths.cpp",
    "FreeFileSync/Source/afs/native.cpp",
    "FreeFileSync/Source/base/comparison.cpp",
    "FreeFileSync/Source/base/synchronization.cpp",
    "zen/build_info.h",
    "zen/file_io.cpp",
    "zen/argon2.cpp",
    "xBRZ/src/xbrz.cpp",
    "wx+/dc.h",
    "wx+/grid.cpp",
    "wx+/darkmode.cpp",
    "wx+/image_holder.h",
    "wx+/window_tools.h",
    "zen/sys_error.h",
    "zen/file_access.h",
    "zen/file_io.h",
    "zen/file_path.h",
    "zen/guid.h",
    "zen/serialize.h",
    "zen/socket.h",
    "zen/symlink_target.h",
    "zen/time.h",
    "FreeFileSync/Source/RealTimeSync/folder_selector2.cpp",
    "FreeFileSync/Source/RealTimeSync/main_dlg.cpp",
    "FreeFileSync/Source/ui/folder_history_box.cpp",
    "FreeFileSync/Source/ui/version_check.cpp",
    "FreeFileSync/Source/afs/ftp.cpp",
    "FreeFileSync/Source/afs/gdrive.cpp",
    "FreeFileSync/Source/afs/sftp.cpp",
    "FreeFileSync/Source/base/dir_lock.cpp",
    "FreeFileSync/Source/ui/small_dlgs.cpp",
    "FreeFileSync/Source/ui/main_dlg.cpp",
    "FreeFileSync/Source/ui/file_view.h",
    "FreeFileSync/Source/ui/file_view.cpp",
    "FreeFileSync/Source/ui/file_grid.cpp",
    "FreeFileSync/Source/base/path_filter.cpp",
    "libcurl/curl_wrap.cpp",
    "libssh2/libssh2_wrap.h",
    "zen/format_unit.cpp",
    # Round-4 remediation & security/robustness Zone-2 patches (0017-0019)
    "FreeFileSync/Source/RealTimeSync/tray_menu.cpp",
    "FreeFileSync/Source/afs/abstract.cpp",
    "FreeFileSync/Source/base/algorithm.cpp",
    "FreeFileSync/Source/base/cmp_filetime.h",
    "FreeFileSync/Source/base/db_file.cpp",
    "FreeFileSync/Source/base/db_file.h",
    "FreeFileSync/Source/base/status_handler_impl.h",
    "FreeFileSync/Source/base/versioning.cpp",
    "FreeFileSync/Source/base/versioning.h",
    "FreeFileSync/Source/localization.cpp",
    "FreeFileSync/Source/parse_plural.h",
    "FreeFileSync/Source/ui/cfg_grid.cpp",
    "wx+/image_resources.cpp",
    "zen/dir_watcher.cpp",
    "zen/http.cpp",
    "zen/json.h",
    "zen/open_ssl.cpp",
    "zen/process_exec.cpp",
    "zen/zlib_wrap.cpp",
    "zenXml/zenxml/parser.h",
}

ALLOWED_ZONE4_REPLACED_RESOURCES = {
    "FreeFileSync/Build/Resources/Icons.zip",
    "FreeFileSync/Build/Resources/Gtk3Styles.css",
}

SOVEREIGN_PREFIXES = (
    "FreeFileSync/Source/ext/",
    "overlays/",
    "patches/",
    "tools/",
    "tests/",
    "doc/",
    ".github/",
    "CMakeLists.txt",
    "README.md",
    "LICENSE-AGPLv3.txt",
    ".gitattributes",
    ".gitignore",
    "CODE_SIGNING_POLICY.md",
    "kickoff.md",
    "varun.txt",
    "FreeFileSync/Build/Resources/Animal.dat",
)

EXPECTED_ICONS_COUNT = 200


def check_icons_zip(repo_root: Path) -> bool:
    icons_zip = repo_root / "FreeFileSync" / "Build" / "Resources" / "Icons.zip"
    if not icons_zip.exists():
        print(f"FAIL: Missing {icons_zip}", file=sys.stderr)
        return False
    with zipfile.ZipFile(icons_zip, "r") as zf:
        bad = zf.testzip()
        if bad is not None:
            print(f"FAIL: CRC error in Icons.zip on {bad}", file=sys.stderr)
            return False
        infos = zf.infolist()
        if len(infos) != EXPECTED_ICONS_COUNT:
            print(f"FAIL: Expected exactly {EXPECTED_ICONS_COUNT} icons in Icons.zip, found {len(infos)}", file=sys.stderr)
            return False
        for info in infos:
            if (zlib.crc32(zf.read(info.filename)) & 0xFFFFFFFF) != info.CRC:
                print(f"FAIL: CRC mismatch for {info.filename}", file=sys.stderr)
                return False
    print(f"PASS: Icons.zip verified ({len(infos)} entries, all CRC32 valid)")
    return True


def check_patches(repo_root: Path) -> bool:
    patch_dir = repo_root / "patches" / "upstream"
    patches = sorted(patch_dir.glob("*.patch"))
    if not patches:
        print(f"FAIL: No patches found in {patch_dir}", file=sys.stderr)
        return False
    for p in patches:
        if p.stat().st_size == 0:
            print(f"FAIL: Empty patch {p.name}", file=sys.stderr)
            return False
    print(f"PASS: Found {len(patches)} non-empty patches in patches/upstream/")
    return True


def check_zone1_boundaries(repo_root: Path) -> bool:
    try:
        subprocess.run(
            ["git", "rev-parse", "--verify", "upstream-mirror"],
            cwd=repo_root,
            check=True,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
    except subprocess.CalledProcessError:
        print("INFO: 'upstream-mirror' branch not present locally; skipping git diff boundary check.")
        return True

    diff_out = subprocess.check_output(
        ["git", "diff", "--name-only", "upstream-mirror", "HEAD"],
        cwd=repo_root,
        text=True,
    )
    violations: list[str] = []
    for rel in diff_out.splitlines():
        rel = rel.strip()
        if not rel:
            continue
        if rel.startswith(SOVEREIGN_PREFIXES):
            continue
        if rel in ALLOWED_ZONE1_PATCHED_FILES or rel in ALLOWED_ZONE4_REPLACED_RESOURCES:
            continue
        violations.append(rel)

    if violations:
        print("FAIL: Unauthorized Zone-1 upstream edits detected:", file=sys.stderr)
        for v in violations:
            print(f"  - {v}", file=sys.stderr)
        return False

    print("PASS: Zone-1 upstream boundaries clean (0 unauthorized edits)")
    return True


def main() -> int:
    repo_root = Path(__file__).resolve().parents[1]
    ok = True
    ok &= check_icons_zip(repo_root)
    ok &= check_patches(repo_root)
    ok &= check_zone1_boundaries(repo_root)
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
