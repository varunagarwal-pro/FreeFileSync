# FreeFileSync Modern Portable Fork (64-bit)

> **Upstream Fork Notice:** This repository is a **64-bit modern, portable fork** of [FreeFileSync](https://freefilesync.org/) (upstream baseline `v14.14`, copyright © Zenju).
> All architecture enhancements, concurrency upgrades, modern comparison grid UX, OneDrive on-demand hydration, Fluent 2 UI modernization, true Portable Mode, Windows Volume Shadow Copy (VSS) locked-file support, GitHub Releases updater, and the complete native Win32 portability layer restoring the platform code stripped from the upstream source archive were designed and implemented by **Varun Agarwal ([`@varunagarwal-pro`](https://github.com/varunagarwal-pro))**.

[![Build Portable Releases](https://github.com/varunagarwal-pro/FreeFileSync/actions/workflows/build-portable.yml/badge.svg)](https://github.com/varunagarwal-pro/FreeFileSync/actions/workflows/build-portable.yml)
[![Upstream Hygiene Gate](https://github.com/varunagarwal-pro/FreeFileSync/actions/workflows/upstream-hygiene.yml/badge.svg)](https://github.com/varunagarwal-pro/FreeFileSync/actions/workflows/upstream-hygiene.yml)
[![Upstream GPLv3 + Sovereign AGPLv3](https://img.shields.io/badge/License-GPLv3%20%2B%20AGPLv3%20(Section%2013)-blue.svg)](#licensing)

---

## Why This Fork Exists

The public FreeFileSync source archive only compiles on Linux and strips out the entire native Windows implementation (~24 OS/shell/filesystem modules), defaults to single-threaded local I/O, installs into system directories, and relies on legacy GTK styling, flat non-collapsible comparison views, and legacy icons.

This fork engineered by **Varun Agarwal** transforms FreeFileSync into a **zero-install, 64-bit multi-threaded portable application for both Linux x64 and Windows x64**, while preserving a strict **4-Zone Upstream Isolation Architecture** so future upstream releases merge cleanly in minutes.

---

## Key Enhancements (By Varun Agarwal)

| Capability | Upstream Public Source (`14.14`) | This Fork (`varunagarwal-pro/FreeFileSync`) |
| :--- | :--- | :--- |
| **Native Windows x64 Implementation** | Stripped from public source tarball (fails immediately on `glib.h` / POSIX APIs) | **Complete native Win32 portability layer (`ext/win32/port/`)** across 17 sovereign modules + Win32 headers: `\\?\` extended long paths (>260 chars, including directory lock files), COM `IFileOperation` Recycle Bin, `IShellItemImageFactory` Explorer thumbnails, `ReadDirectoryChangesW` RealTimeSync watcher with safe overlapped shutdown synchronization, full NTFS ACL/Owner/Group copy, `RtlGetVersion`, `NormalizeString`, Winsock2 + `WSAPoll`, `BCryptGenRandom` |
| **OneDrive & Cloud Files Support** | Not in public source (cloud-only placeholders fail or crash on read) | **Automatic on-demand placeholder hydration (`ext/win32/port/cloud_hydrate_win32.h`)** via `cldapi.dll!CfHydratePlaceholder` with `OVERLAPPED` I/O, 200 ms cancel polling (`CancelIoEx`), and a 90-second stall timeout. Locally hydrated cloud files copy via a 2 MiB no-recall stream path. No files are auto-excluded—users keep full control over exclusions |
| **Locked File Copy (Windows VSS)** | Not in public source | **On-demand Windows Volume Shadow Copy Service (VSS)** via WMI COM (`Win32_ShadowCopy::Create`) in `ext/win32/vss_snapshot.cpp`, automatically reading locked files (`ERROR_SHARING_VIOLATION` / `ERROR_LOCK_VIOLATION`) when elevated, with per-volume snapshot caching and automatic cleanup |
| **Parallel Scanning & Copy Engine** | Single-threaded local I/O default (`1` op) | **Auto-tuned multi-threaded work-stealing scanner** (`openat`/`fdopendir`/`fstatat` on Linux; `GetFileInformationByHandleEx(FileIdBothDirectoryInfo)` on Windows for persistent 64-bit NTFS/ReFS File IDs powering **"Detect Moved Files"** with automatic `FindFirstFileExW` fallback and metadata-only followed file symlink resolution) + **adaptive per-volume seek-penalty detection** (`IOCTL_STORAGE_QUERY_PROPERTY`, `GetVolumePathNameW`/`GetVolumeNameForVolumeMountPointW`, `Hdd` → 1, `Remote`/non-native → throttled, `Ssd` → 2–8, wired into scan/compare/sync) + **3-tier zero-copy Linux engine** (`ioctl(FICLONE)` CoW -> sparse-aware `fallocate(FALLOC_FL_KEEP_SIZE)` -> 8 MiB `copy_file_range()` -> 2 MiB `POSIX_FADV_DONTNEED`) + **Windows `CopyFile2` fast-copy engine** (`COPY_FILE_NO_BUFFERING` ≥ 256 MiB, `COPY_FILE_REQUEST_COMPRESSED_TRAFFIC` Win 11 22H2+ SMB skipping 47 packed extensions, per-flag refusal cache, partial-destination cleanup, cross-retry progress high-water mark, 100 ns `sourceModTime`, Cloud Filter no-recall stream bypass, VSS retry) + header-only **`ext::ContiguousWatermark`** resume primitive |
| **Modern Comparison Grid & Filter Pills** | Flat non-collapsible folder list, neon green accents, icon-only filter toggles, no inline deltas | **Collapsible/expandable folder groups** (`▾` / `▸` click toggle + **Collapse All / Expand All Folders** context menu), **inline collapsed diff summary badges** (`+creates`, `→updates`, `−deletes`, `!conflicts`, total bytes), **full-row semantic diff tinting** with 3px left accent strips, **compact outlined vector action pills** (`→`, `←`, `−`, `⚠`, `=`), **labeled bottom filter pills with live counts**, **ISO-aligned timestamps**, **`<DIR>` & `—` empty-side placeholders**, and **inline file size deltas** (`+1.3 MB` / `-420 B`) |
| **Theme-Aware Fluent 2 UI, Header Bar & Icons** | Legacy GTK styling + custom wxWidgets 3.3.4 patches | **Zero-conflict global `wxEventFilter` (`ext/ui_modernizer.cpp`)** with layered dark/light surface hierarchy (recessed sidebar vs. elevated grid), **slim top header bar** with cobalt/emerald action buttons, **`[Portable]` pill badge**, **RealTimeSync quick-launcher**, and **live Dark/Light theme toggle**, Windows 11 DWM dark title bars + rounded corners, modern `Gtk3Styles.css`, **200 HiDPI vector-rendered icons** + custom app/header/logo artwork (`overlays/icons/generate_icons.py`), fork About dialog branding, and `Animal.dat` resource safeguard |
| **GitHub Releases Update Checker** | Queries `api.freefilesync.org` | **Self-hosted GitHub Releases updater (`ext/github_updater.h`)** checking `varunagarwal-pro/FreeFileSync` Releases (supports `v<version>-portable` tags) with graceful offline/error handling that suppresses `<unknown version>` false banners |
| **True Portable Mode** | Writes to `~/.config/FreeFileSync` or `%APPDATA%` | **Self-contained `<AppDir>/Data/` storage** triggered via `portable.flag`, `FFS_PORTABLE=1`, or existing `<AppDir>/Data/GlobalSettings.xml`, with `[Portable]` title-bar badge |
| **Standard wxWidgets 3.3.0 Parity** | Requires Zenju's private wxWidgets 3.3.4 patches | Compiles cleanly against **unpatched standard wxWidgets 3.3.0** on both Ubuntu 24.04 (GCC 14) and Windows MSYS2 UCRT64 (GCC) with `-O3`, C++26, and LTO |
| **Automated Portable CI/CD & Smoke Tests** | Manual local builds | GitHub Actions builds, bundles shared libs/DLLs + license/changelog files, runs `tests/smoke_test.py` (verifying 64-bit binaries, `Resources/Animal.dat`, `Icons.zip` CRC32, and `SHA256SUMS.txt`), and publishes **Linux x64 & Windows x64 portable `.zip` releases** on `v<version>-portable` tags or manual `workflow_dispatch` |
| **Security & Reliability Hardening (R4 Audit)** | Upstream defaults (disabled FTPS TLS verify, empty-CA TLS bypass, shell-escaped `xdg-open`/RTS macros, recursive XML/JSON/wildcard parsers, unvalidated Argon2/zlib/reparse buffers) | **4-round adversarial audit & remediation across Zone 1–3:** strict TLS verification in GitHub updater (`cacert.pem` + URL/body/JSON hardening), `curl_wrap.cpp` (never disables `VERIFYPEER`/`VERIFYHOST`), and FTPS (`VERIFYPEER=1`, `VERIFYHOST=2`, no `@SECLEVEL=1`, `CURLOPT_FTP_SKIP_PASV_IP=1`); POSIX single-quoted `escapeCommandArg()`, direct `execvp` for `xdg-open`, env-var RTS macro expansion, restricted Win32 handle inheritance; `FSCTL_GET_REPARSE_POINT` bounds/alignment checks; Argon2 parameter bounds + `OPENSSL_cleanse()`; 256 MiB `zlib` cap + little-endian header + LLP64 bounds; remote path-traversal & FTP CR/LF/NUL rejection; GDrive OAuth loopback bind (`127.0.0.1`), socket close/timeouts, HTML escaping; `ApplyPathFilter::recurse()` `continue;` fix; `FileVersioner` mutex; Win32 `HANDLE` double-close fix, `OVERLAPPED` cancel-wait safety, Recycle Bin `FOFX_RECYCLEONDELETE` protection, per-volume VSS creation lock + shutdown cleanup, long-path `flushFileBuffers()`/`getLockFileSize()`, transactional copy/DB temp preservation; iterative `O(N*M)` `matchesMask()`, XML/JSON depth caps, async-signal-safe RTS `SIGTERM` handler, loader-lock-free crash handler, hardened GitHub Actions CI & `tests/smoke_test.py` |
| **Zero-Conflict Upstream Merging** | Direct edits cause heavy merge conflicts | **4-Zone Sovereign Overlay Architecture** (`upstream-mirror` untouched, **18** minimal `patches/upstream/*.patch` hooks including `0016`–`0019`, sovereign `ext/` + `overlays/` + `tools/`) enforced by `tools/check_upstream_hygiene.py` and `tools/upstream_sync.py` (63 tracked Zone-1 hook entries) |

---

## Portable Bundle Layout

Both `FreeFileSync-Portable-v14.14-linux-x64.zip` and `FreeFileSync-Portable-v14.14-windows-x64.zip` unpack to a self-contained directory you can run from any folder or USB drive:

```text
FreeFileSync-Portable-v14.14-<platform>-x64/
├── Bin/                     # 64-bit FreeFileSync & RealTimeSync binaries + bundled runtime libs/DLLs
├── Resources/               # 200 HiDPI Icons.zip, Languages.zip, Animal.dat, Gtk3Styles.css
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
- **[`doc/ARCHITECTURE.md`](doc/ARCHITECTURE.md)** — End-to-end architecture covering concurrency, fast-copy, VSS, OneDrive hydration, native Win32 port, modern comparison grid, and Fluent 2 UI overlays.
- **[`doc/UPSTREAM-MERGE.md`](doc/UPSTREAM-MERGE.md)** — Low-effort, minimal-token runbook for porting future upstream FreeFileSync releases.
- **[`doc/AUDIT-REPORT.md`](doc/AUDIT-REPORT.md)** — Full engineering & adversarial audit log with every gap identified and resolved.

---

## Open-Source Concept & Algorithm Credits

In keeping with open-source principles, this fork gratefully acknowledges the projects whose concepts and algorithms inspired specific enhancements:

| Project | License | Concepts / Algorithms Adopted |
| :--- | :--- | :--- |
| **[FreeFileSync](https://freefilesync.org/)** (Zenju) | GPL-3.0 | Upstream synchronization engine, UI, and core baseline (`v14.14`). |
| **[Arke](https://github.com/Koimsurai/Arke)** (fork: [`varunagarwal-pro/Arke`](https://github.com/varunagarwal-pro/Arke)) | AGPL-3.0 | Windows `CopyFile2` fast-copy pattern, `COPY_FILE_NO_BUFFERING` (≥ 256 MiB) with fallback retry, `COPY_FILE_REQUEST_COMPRESSED_TRAFFIC` (Win 11 22H2+ SMB, 47-entry already-compressed extension list), and per-volume `IOCTL_STORAGE_QUERY_PROPERTY` seek-penalty detection (`fast_copy.rs`). |
| **[UltraCopier](https://github.com/alphaonex86/Ultracopier)** (fork: [`varunagarwal-pro/UltraCopier`](https://github.com/varunagarwal-pro/UltraCopier)) | GPL-3.0 | Linux `fallocate(FALLOC_FL_KEEP_SIZE)` preallocation strategy (avoiding `posix_fallocate()`'s silent zero-fill fallback) and `ext::ContiguousWatermark` for tracking contiguous-from-0 byte offsets across out-of-order async writes (adapted from `pipeline/ContiguousWatermark.h`). |

---

## Licensing

This repository is a **combined work governed by GNU GPLv3 and GNU AGPLv3 under GPLv3 Section 13 & AGPLv3 Section 13**:

| Repository Zone | Scope | Copyright & License |
| :--- | :--- | :--- |
| **Zone 1 & Zone 2** | Upstream FreeFileSync source (`zen/`, `wx+/`, `FreeFileSync/Source/` core, `xBRZ/`, `zenXml/`, `libcurl/`, `patches/upstream/`) | Copyright © Zenju — **GNU General Public License v3.0 (GPLv3)** (see [`License.txt`](License.txt)). Upstream GPLv3 code cannot be unilaterally relicensed and remains under GPLv3. |
| **Zone 3 & Zone 4** | Sovereign additions (`FreeFileSync/Source/ext/**`, `overlays/**`, `tools/**`, `tests/**`, `doc/**`, `.github/**`, `CMakeLists.txt`, `README.md`) | Copyright © Varun Agarwal (`varunagarwal-pro`) — **GNU Affero General Public License v3.0 (AGPLv3)** (see [`LICENSE-AGPLv3.txt`](LICENSE-AGPLv3.txt)). |
| **Distributed Binaries** | Portable Linux x64 and Windows x64 `.zip` releases | Combined under **GPLv3 Section 13 / AGPLv3 Section 13**: all portable bundles include `License.txt`, `LICENSE-AGPLv3.txt`, `Changelog.txt`, and `README.md` in compliance with GPLv3 Section 6 and AGPLv3 Section 6. Complete corresponding source code is published in this repository. |

---

## Code Signing Policy

Free code signing provided by [SignPath.io](https://signpath.io/), certificate by [SignPath Foundation](https://signpath.org/).

See [`CODE_SIGNING_POLICY.md`](CODE_SIGNING_POLICY.md) for the list of signed artifacts, team roles (`@varunagarwal-pro`), key protection, and privacy statement.
