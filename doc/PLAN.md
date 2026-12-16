# 📋 FreeFileSync Fork — Final Implementation Plan

![Status](https://img.shields.io/badge/Status-Implemented-0E9F6E) ![Architecture](https://img.shields.io/badge/Architecture-4--Zone%20Overlay-0F6CBD) ![Targets](https://img.shields.io/badge/Targets-Linux%20x64%20%7C%20Windows%20x64-4F46E5)

> **Audience:** Human maintainers and AI coding agents.
> **Baseline:** `hkneptune/freefilesync` (`FreeFileSync 14.13`, commit `211948600a8d`).

---

## 🎯 1. Core Objectives

1. **Performance, Concurrency & 64-Bit Processing:**
   - Fix detached `-O3 -DNDEBUG` flags in upstream `Makefile`s and enable `-D_FILE_OFFSET_BITS=64` + LTO (`-flto=auto`).
   - Unlock multi-threaded directory scanning, binary comparison, and file synchronization (previously artificially capped to `1` thread in the open-source release).
   - Introduce 3-tier Linux zero-copy / CoW file copy (`ioctl(FICLONE)` → `copy_file_range()` 8 MiB chunks → 2 MiB userspace fallback with `POSIX_FADV_DONTNEED`) and `openat()`/`fstatat()` traversal.
   - Fix `posix_fadvise()` non-fatal error handling in `zen/file_io.cpp` and `arm64` reporting in `zen/build_info.h`.
2. **Theme-Aware Enterprise Fluent UI & HiDPI Icons (Zero-Conflict):**
   - Replace 200 legacy raster PNGs with crisp 4x-supersampled Fluent 2 geometric icons (`overlays/icons/generate_icons.py` → `Icons.zip` with CRC32 verification).
   - Modernize GTK3 controls (`overlays/css/Gtk3Styles.css`) and install a runtime `wxEventFilter` (`ext/ui_modernizer.cpp`) to style every frame and dialog in OS-aware Light/Dark Fluent palettes—leaving `gui_generated.cpp` and `main_dlg.cpp` **100% untouched**.
3. **True Portable Mode & Dual 64-Bit CI/CD Releases:**
   - Detect `portable.flag`, `FFS_PORTABLE=1`, or `<InstallDir>/Data/GlobalSettings.xml` via `ext/portable_paths.cpp`, isolating all config/logs/databases to `<InstallDir>/Data/`.
   - Build and test both **Linux x64** (`ubuntu-24.04`) and **Windows x64** (`windows-latest` MSYS2 UCRT64) portable `.zip` releases via `.github/workflows/build-portable.yml`.
4. **Day-One Zero-Conflict Upstream Mergeability:**
   - Enforce a strict **4-Zone Architecture** (`upstream-mirror` untouched, tiny `patches/upstream/*.patch` hooks, sovereign `ext/` modules, and `overlays/`) backed by `tools/upstream_sync.py` and `tools/check_upstream_hygiene.py`.

---

## 🗺️ 2. Phased Roadmap & Verification Gates

| Phase | Scope | Key Deliverables | Exit Gate |
|---|---|---|---|
| **Phase 1** | Upstream-Safe Foundation & Bug Fixes | `patches/upstream/0001..0003`, `tools/check_upstream_hygiene.py`, `tools/upstream_sync.py`, `CMakeLists.txt` | `check_upstream_hygiene.py` exits `0` |
| **Phase 2** | Portable Mode & Dual 64-Bit CI | `ext/portable_paths.{h,cpp}`, `ext/win32/*`, `.github/workflows/build-portable.yml`, `tests/smoke_test.py` | Linux x64 & Windows x64 `.zip` artifacts pass `smoke_test.py` |
| **Phase 3** | Parallel Scan, Compare, Sync & Zero-Copy | `ext/parallel_sync.h`, `ext/parallel_native_scan.{h,cpp}`, `ext/fast_copy.{h,cpp}`, `patches/upstream/0006` | Multi-threaded scan/compare/sync & CoW/`copy_file_range` active |
| **Phase 4** | Fluent UI Stylist & HiDPI Icons | `ext/ui_modernizer.{h,cpp}`, `overlays/css/Gtk3Styles.css`, `overlays/icons/generate_icons.py` | 200 CRC32-valid icons + Light/Dark Fluent styling active |
| **Phase 5** | Documentation & Final Delivery | `doc/PLAN.md`, `doc/ARCHITECTURE.md`, `doc/UPSTREAM-MERGE.md`, downloadable `.zip` | Full repo `.zip` verified & ready to push |

---

## ✅ 3. Phase-2 Add-On (Implemented)

- **Windows Volume Shadow Copy (VSS) & Locked File Copy:** Implemented inside `FreeFileSync/Source/ext/win32/vss_snapshot.{h,cpp}` and integrated into `win32_hal.cpp` with **zero Zone-1 edits**. Lazily creates per-volume WMI COM shadow copies (`Win32_ShadowCopy::Create`) only when `CopyFileExW` hits `ERROR_SHARING_VIOLATION` or `ERROR_LOCK_VIOLATION`, caches snapshots across parallel workers, and releases all snapshots automatically on exit.
