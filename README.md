# FreeFileSync Modern Portable Fork (64-bit)

> **Upstream Fork Notice:** This repository is a **64-bit modern, portable fork** of [FreeFileSync](https://freefilesync.org/) (upstream baseline `v14.13`, copyright © Zenju).
> All architecture enhancements, concurrency upgrades, Fluent 2 UI modernization, true Portable Mode, Windows Volume Shadow Copy (VSS) locked-file support, and the complete native Win32 portability layer restoring the platform code stripped from the upstream source archive were designed and implemented by **Varun Agarwal ([`@varunagarwal-pro`](https://github.com/varunagarwal-pro))**.

[![Build Portable Releases](https://github.com/varunagarwal-pro/FreeFileSync/actions/workflows/build-portable.yml/badge.svg)](https://github.com/varunagarwal-pro/FreeFileSync/actions/workflows/build-portable.yml)
[![Upstream Hygiene Gate](https://github.com/varunagarwal-pro/FreeFileSync/actions/workflows/upstream-hygiene.yml/badge.svg)](https://github.com/varunagarwal-pro/FreeFileSync/actions/workflows/upstream-hygiene.yml)
[![Upstream GPLv3 + Sovereign AGPLv3](https://img.shields.io/badge/License-GPLv3%20%2B%20AGPLv3%20(%C2%A713)-blue.svg)](#licensing)

---

## Why This Fork Exists

The public FreeFileSync source archive only compiles on Linux and strips out the entire native Windows implementation (~24 OS/shell/filesystem modules), defaults to single-threaded local I/O, installs into system directories, and relies on legacy GTK styling and icons.

This fork engineered by **Varun Agarwal** transforms FreeFileSync into a **zero-install, 64-bit multi-threaded portable application for both Linux x64 and Windows x64**, while preserving a strict **4-Zone Upstream Isolation Architecture** so future upstream releases merge cleanly in minutes.

---

## Key Enhancements (By Varun Agarwal)

| Capability | Upstream Public Source (`14.13`) | This Fork (`varunagarwal-pro/FreeFileSync`) |
| :--- | :--- | :--- |
| **Native Windows x64 Implementation** | Stripped from public source tarball (fails immediately on `glib.h` / POSIX APIs) | **Complete native Win32 portability layer (`ext/win32/port/`)** across 17 sovereign modules + Win32 headers: `\\?\` long paths (>260 chars), COM `IFileOperation` Recycle Bin, `IShellItemImageFactory` Explorer thumbnails, `ReadDirectoryChangesW` RealTimeSync watcher, full NTFS ACL/Owner/Group copy, `RtlGetVersion`, `NormalizeString`, Winsock2 + `WSAPoll`, `BCryptGenRandom` |
| **Locked File Copy (Windows VSS)** | Not in public source | **On-demand Windows Volume Shadow Copy Service (VSS)** via WMI COM (`Win32_ShadowCopy::Create`) in `ext/win32/vss_snapshot.cpp`, automatically reading locked files (`ERROR_SHARING_VIOLATION` / `ERROR_LOCK_VIOLATION`) when elevated, with per-volume snapshot caching and automatic cleanup |
| **Parallel Scanning & Copy Engine** | Single-threaded local I/O default (`1` op) | **Auto-tuned multi-threaded work-stealing scanner** (`openat`/`fdopendir`/`fstatat` on Linux, `FindFirstFileExW` large-fetch on Windows) + **3-tier zero-copy engine** (`ioctl(FICLONE)` CoW -> 8 MiB `copy_file_range()` -> 2 MiB `POSIX_FADV_DONTNEED` on Linux; `CopyFileExW` + VSS on Windows) |
| **Theme-Aware Fluent 2 UI & Icons** | Legacy GTK styling + custom wxWidgets 3.3.4 patches | **Zero-conflict global `wxEventFilter` (`ext/ui_modernizer.cpp`)** applying WCAG-AA Fluent 2 Light/Dark palettes across all frames and dialogs, live theme-aware blended gridlines, Windows 11 DWM dark title bars + rounded corners, modern `Gtk3Styles.css`, and **200 HiDPI vector-rendered icons** (`overlays/icons/generate_icons.py`) |
| **True Portable Mode** | Writes to `~/.config/FreeFileSync` or `%APPDATA%` | **Self-contained `<AppDir>/Data/` storage** triggered via `portable.flag`, `FFS_PORTABLE=1`, or existing `<AppDir>/Data/GlobalSettings.xml`, with `[Portable]` title-bar badge |
| **Standard wxWidgets 3.3.0 Parity** | Requires Zenju's private wxWidgets 3.3.4 patches | Compiles cleanly against **unpatched standard wxWidgets 3.3.0** on both Ubuntu 24.04 (GCC 14) and Windows MSYS2 UCRT64 (GCC) with `-O3`, C++26, and LTO |
| **Automated Portable CI/CD** | Manual local builds | GitHub Actions builds, bundles shared libs/DLLs + license/changelog files, smoke-tests, and publishes **Linux x64 & Windows x64 portable `.zip` releases** with `SHA256SUMS.txt` |
| **Zero-Conflict Upstream Merging** | Direct edits cause heavy merge conflicts | **4-Zone Sovereign Overlay Architecture** (`upstream-mirror` untouched, 9 minimal `patches/upstream/*.patch` hooks, sovereign `ext/` + `overlays/` + `tools/`) enforced by `tools/check_upstream_hygiene.py` |

---

## Portable Bundle Layout

Both `FreeFileSync-Portable-v14.13-linux-x64.zip` and `FreeFileSync-Portable-v14.13-windows-x64.zip` unpack to a self-contained directory you can run from any folder or USB drive:

```text
FreeFileSync-Portable-v14.13-<platform>-x64/
├── Bin/                     # 64-bit FreeFileSync & RealTimeSync binaries + bundled runtime libs/DLLs
├── Resources/               # 200 HiDPI Icons.zip, Languages.zip, Gtk3Styles.css
├── Data/                    # All portable configs, logs, and GlobalSettings.xml
├── portable.flag            # Activates zero-install Portable Mode
├── FreeFileSync-Portable.sh # Linux launcher (sets FFS_PORTABLE=1)
├── License.txt              # Upstream GNU GPLv3 + third-party notices
├── LICENSE-AGPLv3.txt       # GNU AGPLv3 license for Varun Agarwal's sovereign modules
├── Changelog.txt            # Upstream changelog
├── README.md                # Documentation
└── SHA256SUMS.txt           # Binary integrity checksums
```

---

## Building from Source

### Linux x64 (Ubuntu 24.04 / GCC 14)
```bash
python3 overlays/icons/generate_icons.py
cp overlays/css/Gtk3Styles.css FreeFileSync/Build/Resources/Gtk3Styles.css
cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=g++-14
cmake --build build-linux -j"$(nproc)"
```

### Windows x64 (MSYS2 UCRT64)
```bash
python overlays/icons/generate_icons.py
cmake -S . -B build-win64 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-win64 -j"$(nproc)"
```

### Verify Upstream Hygiene Gate
```bash
python3 tools/check_upstream_hygiene.py
```

---

## Documentation

- **[`doc/PLAN.md`](doc/PLAN.md)** — Complete approved engineering roadmap and 4-Zone architecture specification.
- **[`doc/ARCHITECTURE.md`](doc/ARCHITECTURE.md)** — End-to-end architecture covering concurrency, fast-copy, VSS, native Win32 port, and Fluent 2 UI overlays.
- **[`doc/UPSTREAM-MERGE.md`](doc/UPSTREAM-MERGE.md)** — Low-effort, minimal-token runbook for porting future upstream FreeFileSync releases.
- **[`doc/AUDIT-REPORT.md`](doc/AUDIT-REPORT.md)** — Full engineering & adversarial audit log with every gap identified and resolved.

---

## Licensing

This repository is a **combined work governed by GNU GPLv3 and GNU AGPLv3 under GPLv3 Section 13 & AGPLv3 Section 13**:

| Repository Zone | Scope | Copyright & License |
| :--- | :--- | :--- |
| **Zone 1 & Zone 2** | Upstream FreeFileSync source (`zen/`, `wx+/`, `FreeFileSync/Source/` core, `xBRZ/`, `zenXml/`, `libcurl/`, `patches/upstream/`) | Copyright © Zenju — **GNU General Public License v3.0 (GPLv3)** (see [`License.txt`](License.txt)). Upstream GPLv3 code cannot be unilaterally relicensed and remains under GPLv3. |
| **Zone 3 & Zone 4** | Sovereign additions (`FreeFileSync/Source/ext/**`, `overlays/**`, `tools/**`, `tests/**`, `doc/**`, `.github/**`, `CMakeLists.txt`, `README.md`) | Copyright © Varun Agarwal (`varunagarwal-pro`) — **GNU Affero General Public License v3.0 (AGPLv3)** (see [`LICENSE-AGPLv3.txt`](LICENSE-AGPLv3.txt)). |
| **Distributed Binaries** | Portable Linux x64 and Windows x64 `.zip` releases | Combined under **GPLv3 §13 / AGPLv3 §13**: all portable bundles include `License.txt`, `LICENSE-AGPLv3.txt`, `Changelog.txt`, and `README.md` in compliance with GPLv3 §6 and AGPLv3 §6. Complete corresponding source code is published in this repository. |

## Developers & Co-Developers

- **Developer:** Varun Agarwal ([@varunagarwal-pro](https://github.com/varunagarwal-pro))
- **Co-Developers:** Gemini, Claude, GitHub Copilot
