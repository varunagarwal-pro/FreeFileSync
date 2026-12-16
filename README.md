# ⚡ FreeFileSync Modern Portable Edition (64-Bit)

> [!IMPORTANT]
> **Fork Notice:** This repository is a **community fork** of the official open-source [FreeFileSync](https://freefilesync.org/) project (mirrored via [`hkneptune/freefilesync`](https://github.com/hkneptune/freefilesync), baseline **v14.13**, GPLv3). All original core synchronization algorithms, licensing, and credit belong to Zenju.

![Version](https://img.shields.io/badge/Upstream-FreeFileSync%2014.13-0F6CBD) ![C++](https://img.shields.io/badge/C%2B%2B-26%20(64--bit%20%2B%20LTO)-0E9F6E) ![UI](https://img.shields.io/badge/UI-Fluent%202%20Light%2FDark-4F46E5) ![Portable](https://img.shields.io/badge/Releases-Linux%20x64%20%7C%20Windows%20x64%20.zip-D97706) ![License](https://img.shields.io/badge/License-GPLv3-slate)

---

## 🚀 Why This Fork Is Better Than the Original Open-Source Build

| Capability | Original Open-Source Build | This Modern Portable Fork |
|---|---|---|
| **Compiler Optimization** | Missing `\` in both `Makefile`s detaches `-O3 -DNDEBUG` | Fixed `-O3 -DNDEBUG -D_FILE_OFFSET_BITS=64 -flto=auto` (GCC 14+ C++26) |
| **Directory Scanning** | Single-threaded (`parallelOps = 1`) + full-path `lstat()` | **Work-stealing multi-threaded scanner** (`openat`/`fstatat` on Linux, `FindFirstFileExW` large-fetch on Windows) |
| **File Copy Engine** | 256 KB userspace `read()`/`write()` | **3-tier zero-copy pipeline**: Linux CoW `FICLONE` → 8 MiB `copy_file_range()` → 2 MiB fallback + `POSIX_FADV_DONTNEED`; Windows `CopyFileExW` + `\\?\` long paths |
| **Locked File Copy (Windows)** | Stripped from public source | **Automatic Volume Shadow Copy (VSS)** via lazy per-volume WMI COM snapshots (`ERROR_SHARING_VIOLATION` / `ERROR_LOCK_VIOLATION`) |
| **Parallel Sync & Binary Compare** | Capped to `1` thread per device | **Auto-tuned multi-threaded** (`2–8` threads default, up to `32` configured) over FreeFileSync's work-stealing `Workload` |
| **UI / UX & Icons** | 2011–2023 low-res raster PNGs + minimal 34-line CSS | **Theme-aware Fluent 2 Light/Dark UI** (`wxEventFilter` runtime stylist + Win11 DWM dark title bars + modern GTK3 CSS) & **200 crisp HiDPI vector-rendered icons** |
| **Distribution Mode** | Strict installer / `~/.config/FreeFileSync` | **True Portable Mode** (`portable.flag` → `<AppDir>/Data/`, zero system writes) + automated **Linux x64 & Windows x64 `.zip`** CI releases |
| **Upstream Maintainability** | High merge-conflict risk on custom forks | **4-Zone Brave-Style Architecture** (only 10 upstream files carry tiny hooks; 0-token `tools/upstream_sync.py` + automated CI hygiene gate) |

---

## 📦 Portable Mode (Zero Installation)

Download the `.zip` for your platform from **GitHub Releases** (or workflow artifacts), extract anywhere, and run:

- **Linux x64:** `./FreeFileSync-Portable.sh`
- **Windows x64:** `Bin\FreeFileSync.exe`

When `portable.flag` is present next to the app (or `FFS_PORTABLE=1` is set), all settings, logs, and sync databases stay strictly inside `<AppDir>/Data/` with zero writes to `~/.config` or `%AppData%`.

---

## 🏗️ Building Locally

```bash
# 1. Apply Zone-4 icon & CSS overlays
python3 overlays/icons/generate_icons.py
cp overlays/css/Gtk3Styles.css FreeFileSync/Build/Resources/Gtk3Styles.css

# 2. Configure & build (Linux x64 with GCC 14+)
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=g++-14
cmake --build build -j"$(nproc)"

# 3. Verify 4-zone upstream hygiene
python3 tools/check_upstream_hygiene.py
```

---

## 📚 Documentation (Human & AI-Agent Friendly)

- [`doc/PLAN.md`](doc/PLAN.md) — Approved implementation roadmap, scope, and Phase-2 VSS completion.
- [`doc/ARCHITECTURE.md`](doc/ARCHITECTURE.md) — 4-Zone architecture, concurrency & zero-copy I/O pipeline, Fluent UI stylist, and portable packaging.
- [`doc/UPSTREAM-MERGE.md`](doc/UPSTREAM-MERGE.md) — 0-token 4-lane upstream sync runbook and conflict-resolution protocol.
- [`doc/AUDIT-REPORT.md`](doc/AUDIT-REPORT.md) — Comprehensive engineering audit against the approved plan and all fixes applied.
