# 🏗️ FreeFileSync Fork — System Architecture

![Status](https://img.shields.io/badge/Architecture-4--Zone%20Sovereign%20Overlay-0F6CBD) ![C++](https://img.shields.io/badge/C%2B%2B-26%20(64--bit)-0E9F6E) ![UI](https://img.shields.io/badge/UI-Fluent%202%20Light%2FDark-4F46E5)

> **Machine-Readable Contract for AI Agents:**
> - **NEVER** edit Zone-1 files directly unless updating a minimal hook in `patches/upstream/*.patch`.
> - **ALWAYS** place new features, platform HAL code, and UI stylists inside `FreeFileSync/Source/ext/`.
> - **ALWAYS** run `python3 tools/check_upstream_hygiene.py` before committing.

---

## 🧩 1. The 4-Zone Architecture

```mermaid
flowchart TB
    subgraph Z4["Zone 4: Overlays, CI & Tooling (0 Upstream Conflicts)"]
        O1["overlays/icons/generate_icons.py → Icons.zip (200 HiDPI PNGs)"]
        O2["overlays/css/Gtk3Styles.css · CMakeLists.txt · .github/workflows/*"]
        O3["tools/{upstream_sync,check_upstream_hygiene}.py · tests/smoke_test.py"]
    end

    subgraph Z3["Zone 3: Sovereign Extensions — FreeFileSync/Source/ext/ (0 Conflicts)"]
        E1["portable_paths.{h,cpp} (Portable Mode &lt;AppDir&gt;/Data/)"]
        E2["parallel_native_scan.{h,cpp} · fast_copy.{h,cpp} · parallel_sync.h"]
        E3["ui_modernizer.{h,cpp} (Global wxEventFilter Fluent Stylist)"]
        E4["win32/{win32_hal,vss_snapshot}.{h,cpp} · ffs_win32_manifest.xml"]
    end

    subgraph Z2["Zone 2: Minimal Patch Queue — patches/upstream/*.patch (6 Tiny Hooks)"]
        P1["0001 Makefile -O3/LTO · 0002 build_info · 0003 posix_fadvise"]
        P2["0004 ffs_paths.cpp · 0005 application.cpp · 0006 parallel/copy hooks"]
    end

    subgraph Z1["Zone 1: Verbatim Upstream Mirror (hkneptune/freefilesync)"]
        U1["FreeFileSync/Source/{ui,base,afs}/* (~99k LOC untouched)"]
        U2["zen/* · wx+/* · zenXml/* · libcurl/* · libssh2/* · xBRZ/*"]
    end

    Z4 -->|"Builds & validates"| Z3
    Z3 <-->|"1-to-3 line hooks"| Z2
    Z2 -->|"git apply -3"| Z1
```

### Exact File Ownership Map

| Zone | Paths | Mutability Rule |
|---|---|---|
| **Zone 1** | All upstream files not listed in `ALLOWED_ZONE1_PATCHED_FILES` | **Read-Only** (synced verbatim from `upstream-mirror`) |
| **Zone 2** | `patches/upstream/0001..0006` (11 files total, ~12.7 KB diff) | **Minimal Hooks Only** (auto-checked by CI) |
| **Zone 3** | `FreeFileSync/Source/ext/**` | **Fork-Owned** (all custom C++26 logic lives here) |
| **Zone 4** | `overlays/**`, `tools/**`, `tests/**`, `doc/**`, `.github/**`, `CMakeLists.txt` | **Fork-Owned** (CI, icons, CSS, docs, sync automation) |

---

## ⚡ 2. Concurrency, 64-Bit & Zero-Copy I/O Pipeline

1. **Auto-Tuned Parallelism (`ext/parallel_sync.h`):**
   - `getEffectiveParallelOps(configuredOps, isLocalNative)` replaces hardcoded `1` thread limits with `clamp(hw_concurrency / 2, 2, 8)` when left at default `1`, while honoring explicit user `deviceParallelOps` up to `32`.
2. **Work-Stealing Parallel Directory Scan (`ext/parallel_native_scan.cpp`):**
   - Linux: Uses `openat()` + `fdopendir()` + `fstatat(dirFd, name, &st, AT_SYMLINK_NOFOLLOW)` to eliminate repeated full-path VFS lookups.
   - Windows x64: Uses `FindFirstFileExW(..., FindExInfoBasic, FIND_FIRST_EX_LARGE_FETCH)` with `\\?\` long-path support.
   - Callback Thread Safety: Kernel I/O runs concurrently across all workers; `AFS::TraverserCallback` invocations are serialized via `cbMtx_`.
3. **3-Tier Zero-Copy File Copy (`ext/fast_copy.cpp`):**
   - **Tier 1 (Linux CoW):** `ioctl(fdDst, FICLONE, fdSrc)` for instant copy-on-write reflinks on Btrfs/XFS/bcachefs.
   - **Tier 2 (Linux In-Kernel Zero-Copy):** `copy_file_range()` in **8 MiB** chunks—eliminates userspace copies and enables SMB/NFS server-side copy while keeping progress and cancellation responsive.
   - **Tier 3 (Adaptive Fallback):** 2 MiB aligned userspace `read()`/`write()` with `POSIX_FADV_DONTNEED` cache eviction for files `>= 32 MiB` and `futimens()` nanosecond timestamp preservation.
   - **Windows x64:** `CopyFileExW` with `COPY_FILE_FAIL_IF_EXISTS`, live `ProgressRoutine` delta reporting, and automatic **VSS Locked-File Copy** (`vss_snapshot.cpp`) that lazily creates and caches a per-volume `Win32_ShadowCopy` snapshot whenever `ERROR_SHARING_VIOLATION` or `ERROR_LOCK_VIOLATION` is encountered (releasing all snapshots cleanly on exit).
4. **Multi-Threaded Sync & Binary Compare:**
   - `base/comparison.cpp` restores multi-slot `maxOps` per device pair.
   - `base/synchronization.cpp` (`FolderPairSyncer::runPass`) spawns `syncThreads` workers over the existing `Workload` + `singleThread`/`parallelScope` architecture.

---

## 🎨 3. Zero-Conflict Fluent UI Architecture

- **Global Event Filter (`ext/ui_modernizer.cpp`):** Installed with a single line in `Application::OnInit()` (`FreeFileSync` and `RealTimeSync`). Intercepts `wxEVT_SHOW` on every `wxTopLevelWindow` and `wxEVT_SYS_COLOUR_CHANGED` for live OS theme switching.
- **Fluent 2 Light & Dark Palettes:**
  - Light: Canvas `#F3F5F8`, Surface `#FFFFFF`, Border `#E2E7F0`, Ink `#181C24`, Accent `#0F6CBD`.
  - Dark: Canvas `#1B1E26`, Surface `#232732`, Border `#313746`, Ink `#E8ECF4`, Accent `#4CA6FF`.
- **Native OS Polish:** `overlays/css/Gtk3Styles.css` on Linux GTK3; `DwmSetWindowAttribute` (`DWMWA_USE_IMMUTABLE_DARK_MODE` + `DWMWCP_ROUND`) on Windows 11.
- **HiDPI Vector Icons (`overlays/icons/generate_icons.py`):** Renders 200 icons at exact `wx+/image_resources.cpp` dimensions using 4x supersampled anti-aliasing and verifies every ZIP entry's CRC32.

---

## 📦 4. Portable Mode & Dual 64-Bit CI/CD

- **Detection Order (`ext/portable_paths.cpp`):** `FFS_PORTABLE=1` → `<AppDir>/portable.flag` → `<AppDir>/Data/GlobalSettings.xml`.
- **Isolation:** Redirects `fff::getConfigDirPath()` to `<AppDir>/Data/`, writing zero files to `~/.config/FreeFileSync` or `%AppData%\FreeFileSync`.
- **CI Packaging (`.github/workflows/build-portable.yml`):**
  - Linux x64 (`ubuntu-24.04`): Bundles non-glibc shared libraries in `Bin/lib/` with `patchelf --set-rpath '$ORIGIN/lib'`.
  - Windows x64 (`windows-latest` MSYS2 UCRT64): Bundles required UCRT64 DLLs alongside `FreeFileSync.exe` and `RealTimeSync.exe`.
  - Both emit `SHA256SUMS.txt` and pass `tests/smoke_test.py`.
