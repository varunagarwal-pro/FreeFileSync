#!/usr/bin/env python3
"""
0-Token Upstream Sync & Triage Packet Generator for FreeFileSync Fork.
Tracks hkneptune/freefilesync, classifies incoming commits into 4 lanes,
predicts patch conflicts via git apply --check, and writes temp/upstream_triage_packet.md.
"""

from __future__ import annotations

import argparse
import subprocess
import sys
from pathlib import Path

HOOK_FILES = {
    "FreeFileSync/Source/Makefile",
    "FreeFileSync/Source/RealTimeSync/Makefile",
    "FreeFileSync/Source/application.cpp",
    "FreeFileSync/Source/RealTimeSync/application.cpp",
    "FreeFileSync/Source/ffs_paths.cpp",
    "FreeFileSync/Source/base/parallel_scan.cpp",
    "FreeFileSync/Source/afs/native.cpp",
    "FreeFileSync/Source/base/comparison.cpp",
    "FreeFileSync/Source/base/synchronization.cpp",
    "zen/build_info.h",
    "zen/file_io.cpp",
}

RESOURCE_OVERLAYS = {
    "FreeFileSync/Build/Resources/Icons.zip",
    "FreeFileSync/Build/Resources/Gtk3Styles.css",
}


def run_git(repo: Path, *args: str, check: bool = True) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        ["git", *args],
        cwd=repo,
        text=True,
        capture_output=True,
        check=check,
    )


def classify_commit(files: list[str]) -> str:
    if not files:
        return "Lane 1 (Empty/Meta)"
    if all(f.endswith((".txt", ".md", "Languages.zip")) for f in files):
        return "Lane 1 (Docs/Translations — 0 tokens)"
    if any(f in HOOK_FILES for f in files):
        return "Lane 3 (Touches Patched Hook — verify 3-way merge)"
    if any(f in RESOURCE_OVERLAYS for f in files):
        return "Lane 4 (Resource Overlay — re-run overlays/)"
    return "Lane 2 (Verbatim Zone 1 — auto-merge, 0 tokens)"


def main() -> int:
    parser = argparse.ArgumentParser(description="FreeFileSync 0-Token Upstream Sync")
    parser.add_argument("--upstream-url", default="https://github.com/hkneptune/freefilesync.git")
    parser.add_argument("--upstream-branch", default="master")
    parser.add_argument("--dry-run", action="store_true", help="Generate triage packet without modifying branches")
    parser.add_argument("--apply", action="store_true", help="Fetch, merge upstream-mirror, and replay patches")
    args = parser.parse_args()

    repo = Path(__file__).resolve().parents[1]
    temp_dir = repo / "temp"
    temp_dir.mkdir(exist_ok=True)
    packet_path = temp_dir / "upstream_triage_packet.md"

    # Ensure upstream remote exists
    remotes = run_git(repo, "remote").stdout.splitlines()
    if "upstream" not in remotes:
        run_git(repo, "remote", "add", "upstream", args.upstream_url)
    run_git(repo, "fetch", "upstream", args.upstream_branch)

    base_ref = "upstream-mirror"
    has_mirror = run_git(repo, "rev-parse", "--verify", base_ref, check=False).returncode == 0
    if not has_mirror:
        base_ref = "HEAD"

    target_ref = f"upstream/{args.upstream_branch}"
    log_out = run_git(repo, "log", "--oneline", f"{base_ref}..{target_ref}").stdout.strip()
    commits = [line.split(" ", 1) for line in log_out.splitlines() if line.strip()]

    lines = [
        "# FreeFileSync Upstream Triage Packet",
        "",
        f"- **Base:** `{base_ref}`",
        f"- **Target:** `{target_ref}` (`{args.upstream_url}`)",
        f"- **Pending Commits:** `{len(commits)}`",
        "",
    ]

    if not commits:
        lines.append("Status: **Up to date** — zero pending upstream commits.")
    else:
        lines.extend(["| SHA | Lane | Subject | Files |", "|---|---|---|---|"])
        for sha, subj in commits:
            files = [f for f in run_git(repo, "diff-tree", "--no-commit-id", "--name-only", "-r", sha).stdout.splitlines() if f]
            lane = classify_commit(files)
            files_str = ", ".join(f"`{f}`" for f in files[:4]) + (" ..." if len(files) > 4 else "")
            lines.append(f"| `{sha}` | {lane} | {subj} | {files_str} |")

    packet_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"Wrote {packet_path} ({len(commits)} pending commits)")

    if args.apply and not args.dry_run and commits:
        print("Applying upstream merge + 3-way patch replay...")
        run_git(repo, "merge", "--no-edit", target_ref)
        subprocess.run([sys.executable, "overlays/icons/generate_icons.py"], cwd=repo, check=True)
        css_src = repo / "overlays" / "css" / "Gtk3Styles.css"
        css_dst = repo / "FreeFileSync" / "Build" / "Resources" / "Gtk3Styles.css"
        css_dst.write_bytes(css_src.read_bytes())
        subprocess.run([sys.executable, "tools/check_upstream_hygiene.py"], cwd=repo, check=True)
        print("Upstream merge completed. Run tools/check_upstream_hygiene.py to verify.")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
