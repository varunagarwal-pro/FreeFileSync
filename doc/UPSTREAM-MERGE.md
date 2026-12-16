# 🔄 Upstream Merge & Low-Token Sync Runbook

![Sync Strategy](https://img.shields.io/badge/Sync-0--Token%204--Lane-0E9F6E) ![Upstream](https://img.shields.io/badge/Upstream-hkneptune%2Ffreefilesync-0F6CBD)

> **Purpose:** Keep this fork **100% up to date** with every commit in `hkneptune/freefilesync` with **near-zero AI token burn** and **zero lost customizations**.
> **Rule #1 for Humans & AI Agents:** Never manually edit Zone-1 upstream files. All custom code belongs in `FreeFileSync/Source/ext/` (Zone 3) or `overlays/` (Zone 4).

---

## 🚦 1. The 4-Lane Commit Classification

`tools/upstream_sync.py` scans `upstream-mirror..upstream/master` (**0 AI tokens**) and assigns every incoming commit to one of four lanes:

| Lane | Commit Type | Resolution | AI Token Cost |
|---|---|---|---|
| **Lane 1** | Docs, `Changelog.txt`, `Languages.zip` | Auto-merged verbatim | **0 tokens** |
| **Lane 2** | Any untouched Zone-1 `.cpp`/`.h` (`main_dlg.cpp`, `gui_generated.cpp`, `afs/*`, etc.) | Auto-merged verbatim | **0 tokens** |
| **Lane 3** | One of the 11 files in `patches/upstream/*.patch` | Replayed automatically via `git apply -3` | **0 tokens** (unless context shifted) |
| **Lane 4** | `Icons.zip`, `Gtk3Styles.css`, or a shifted hook line in Lane 3 | Re-run `overlays/icons/generate_icons.py` or adjust the 1–3 line hook | **Minimal** (single targeted edit) |

---

## 🛠️ 2. Step-by-Step Upstream Merge Procedure (Copy-Paste Ready)

### Step 1: Generate the 0-Token Triage Packet
```bash
python3 tools/upstream_sync.py --upstream-url https://github.com/hkneptune/freefilesync.git --dry-run
cat temp/upstream_triage_packet.md
```

### Step 2: Merge Upstream & Replay Zone-4 Overlays
If `temp/upstream_triage_packet.md` shows only Lane 1–2 commits (or clean Lane 3 merges):
```bash
git fetch upstream master
git merge --no-edit upstream/master
python3 overlays/icons/generate_icons.py
cp overlays/css/Gtk3Styles.css FreeFileSync/Build/Resources/Gtk3Styles.css
```

### Step 3: Verify 4-Zone Hygiene (Mandatory Before Push)
```bash
python3 tools/check_upstream_hygiene.py
```
If `check_upstream_hygiene.py` passes (`PASS: Zone-1 upstream boundaries clean`), commit and push—GitHub Actions will immediately build and test both Linux x64 and Windows x64 portable `.zip` bundles.

---

## 🤖 3. AI Agent Protocol (When a Lane-3 Conflict Occurs)

If `git merge upstream/master` reports a conflict in one of the 11 hooked files:
1. **Read only** the conflicted file's `<<<<<<<` / `>>>>>>>` hunk and the corresponding `patches/upstream/000*.patch` file—do **not** scan the whole repository.
2. Keep upstream's new logic intact and re-insert the 1–3 line `ext::...` hook.
3. Refresh the patch file so `patches/upstream/` stays exact:
   ```bash
   git diff upstream/master -- <file> > patches/upstream/<patch-name>.patch
   ```
4. Re-run `python3 tools/check_upstream_hygiene.py` and push.

---

## ⏰ 4. Automated Weekly Canary

`.github/workflows/upstream-sync-canary.yml` runs every Monday at `06:00 UTC` (and on manual dispatch), executes `tools/upstream_sync.py --dry-run`, and uploads `temp/upstream_triage_packet.md` as a GitHub Actions artifact so you know the exact status of upstream before opening any coding session.
