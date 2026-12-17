#!/usr/bin/env python3
"""
0-Token Upstream Sync & Triage Packet Generator for FreeFileSync Fork.
Tracks hkneptune/freefilesync, classifies incoming commits into 4 lanes,
predicts patch conflicts via `git apply --check`, replays patches on `--apply`,
and writes temp/upstream_triage_packet.md.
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
    "FreeFileSync/Source/afs/native.cpp",
    "FreeFileSync/Source/base/comparison.cpp",
    "FreeFileSync/Source/base/synchronization.cpp",
    "FreeFileSync/Source/ui/file_view.h",
    "FreeFileSync/Source/ui/file_view.cpp",
    "FreeFileSync/Source/ui/file_grid.cpp",
    "FreeFileSync/Source/ui/main_dlg.cpp",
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


def check_patch_conflicts(repo: Path) -> list[tuple[str, bool, str]]:
    """Checks each patch in patches/upstream/*.patch via `git apply --check --reverse`."""
    results: list[tuple[str, bool, str]] = []
    for patch in sorted((repo / "patches" / "upstream").glob("*.patch")):
        proc = run_git(repo, "apply", "--check", "--reverse", str(patch), check=False)
        ok = proc.returncode == 0
        detail = "Clean" if ok else (proc.stderr.strip().splitlines()[0] if proc.stderr.strip() else "Conflict")
        results.append((patch.name, ok, detail))
    return results


def replay_patches(repo: Path) -> None:
    """Replays all patches/upstream/*.patch using 3-way merge where needed."""
    for patch in sorted((repo / "patches" / "upstream").glob("*.patch")):
        chk = run_git(repo, "apply", "--check", "--reverse", str(patch), check=False)
        if chk.returncode == 0:
            print(f"SKIP (already applied): {patch.name}")
            continue
        print(f"APPLY (3-way): {patch.name}")
        run_git(repo, "apply", "--3way", str(patch), check=True)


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

    patch_checks = check_patch_conflicts(repo)
    lines.extend(["", "## Current Patch Health (`git apply --check --reverse`)", "", "| Patch | Status | Detail |", "|---|---|---|"])
    for name, ok, detail in patch_checks:
        lines.append(f"| `{name}` | {'PASS' if ok else 'CONFLICT'} | {detail} |")

    packet_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"Wrote {packet_path} ({len(commits)} pending commits, {len(patch_checks)} patches checked)")

    if args.apply and not args.dry_run and commits:
        print("Applying upstream merge + 3-way patch replay...")
        run_git(repo, "merge", "--no-edit", target_ref)
        replay_patches(repo)
        subprocess.run([sys.executable, "overlays/icons/generate_icons.py"], cwd=repo, check=True)
        css_src = repo / "overlays" / "css" / "Gtk3Styles.css"
        css_dst = repo / "FreeFileSync" / "Build" / "Resources" / "Gtk3Styles.css"
        css_dst.write_bytes(css_src.read_bytes())
        subprocess.run([sys.executable, "tools/check_upstream_hygiene.py"], cwd=repo, check=True)
        print("Upstream merge, patch replay, and hygiene verification completed.")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
