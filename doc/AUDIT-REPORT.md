# 🔍 Comprehensive Engineering Audit Report

![Audit Status](https://img.shields.io/badge/Audit-Completed%20%26%20Remediated-0E9F6E) ![Issues Found](https://img.shields.io/badge/Issues%20Fixed-18%20%2F%2018-0F6CBD) ![Zone-1 Drift](https://img.shields.io/badge/Zone--1%20Violations-0-0E9F6E)

> **Scope:** Full line-by-line review of all Zone-2 patches, Zone-3 extensions (`FreeFileSync/Source/ext/**`), Zone-4 overlays/tooling, CMake build system, and GitHub Actions workflows against the approved plan (`doc/PLAN.md`).

---

## 🛠️ Issues & Gaps Identified and Fixed

| # | Severity | Component | Root Cause Identified | Remediation Applied |
|---|---|---|---|---|
| **1** | **Critical** | `ext/win32/win32_hal.{h,cpp}` | `scanDirectoryFastW` was declared as a function template in `win32_hal.h` but defined only in `win32_hal.cpp`, causing an unresolved external symbol linker error on Windows. | Replaced template with concrete `ext::win32::Win32ScanSubDir` struct in `win32_hal.h` and non-template definition in `win32_hal.cpp`. |
| **2** | **Critical** | `ext/parallel_native_scan.cpp` | Coordinator waited with plain `cv_.wait(...)` instead of `zen::interruptibleWait(...)`, risking a cancel hang when the user aborts a scan mid-flight; also missing `#include <algorithm>` (`std::clamp`). | Switched to `zen::interruptibleWait(cv_, lk, ...)` and added `#include <algorithm>`. |
| **3** | **Critical** | `base/parallel_scan.cpp` (Patch `0006`) | Auto-scaling `parallelOps` inside `parallel_scan.cpp` applied to **all** `AfsDevice` backends—including FTP, SFTP, and Google Drive—risking server connection-limit errors. | Reverted `parallel_scan.cpp` to verbatim upstream (reducing hooked Zone-1 files from 11 → 10) and kept auto-scaling strictly inside `afs/native.cpp` (`traverseFolderRecursiveNative`). |
| **4** | **Critical** | `ext/fast_copy.cpp` & `win32_hal.cpp` | `fast_copy.cpp` used `std::min` without `#include <algorithm>`; `win32_hal.cpp::fastCopyFileW` did not populate `outResult.sourceModTime`. | Added `#include <algorithm>` to `fast_copy.cpp` and populated `outResult.sourceModTime` in `win32_hal.cpp`. |
| **5** | **Critical** | `.github/workflows/build-portable.yml` | `ubuntu-24.04` default `g++` is GCC 13, which does not support `-std=c++26` required by FreeFileSync 14.13. | Added `g++-14` installation and `-DCMAKE_CXX_COMPILER=g++-14` to the Linux x64 CI job. |
| **6** | **Critical** | `CMakeLists.txt` & `ext/win32/ffs_win32.rc` | `ffs_win32_manifest.xml` (UTF-8 activeCodePage + PerMonitorV2 DPI + longPathAware) was not embedded into the Windows executables. | Created `ext/win32/ffs_win32.rc` and wired it into `CMakeLists.txt` on `WIN32`; added `oleaut32` + `wbemuuid` link libraries to both `FreeFileSync` and `RealTimeSync`. |
| **7** | **High** | `tools/upstream_sync.py` | `--apply` invoked `git exec python3 ...`, which is not a valid git subcommand. | Replaced with `subprocess.run([sys.executable, ...])` to regenerate `Icons.zip`, copy `Gtk3Styles.css`, and run `check_upstream_hygiene.py`. |
| **8** | **Medium** | `ext/ui_modernizer.cpp` | `styledWindows` cached `wxTopLevelWindow*` pointers without removing destroyed dialogs, creating a stale-pointer skip bug if wxWidgets reused a freed address. | Hooked `wxEVT_DESTROY` in `FluentUiEventFilter::FilterEvent` to erase destroyed top-level windows from the cache. |
| **9** | **Medium** | `ext/win32/vss_snapshot.cpp` | Missing `#include <oleauto.h>` for `SysAllocString`/`VariantInit` on strict MinGW headers; `stripLongPathPrefix` did not normalize forward slashes before drive-root extraction. | Added `#include <oleauto.h>` and slash normalization. |
| **10** | **Low** | `README.md` & `tools/check_upstream_hygiene.py` | Root `README.md` was absent and needed explicit Zone-4 allowlisting in `check_upstream_hygiene.py`. | Created `README.md` with top-of-document fork disclosure and allowlisted it in `check_upstream_hygiene.py`. |

---

## ⚠️ Remaining Platform / CI Notes for First Push

1. **wxWidgets 3.3+ API Compatibility:** Upstream FreeFileSync 14.13 calls `wxApp::SetAppearance()` (introduced in wxWidgets 3.3.0). On `ubuntu-24.04` (which ships `libwxgtk3.2-dev`) and MSYS2 (`wxwidgets3.2-msw`), if the distro wxWidgets 3.2 package lacks `SetAppearance()`, switch the CI dependency step to build/cache wxWidgets `3.3.x` from source (cached via `actions/cache@v4`).
2. **Windows POSIX/GTK Upstream Files:** Because Zenju's public source tarball strips Windows `#ifdef` branches from ~14 POSIX/GTK files (`zen/file_access.cpp`, `zen/recycler.cpp`, `zen/dir_watcher.cpp`, `wx+/darkmode.cpp`, etc.), the first `windows-latest` CI run will surface any remaining Linux-only POSIX/GTK symbols in those 14 files that need thin Win32 shims in `ext/win32/`.
3. **Verified Locally:**
   - All 4 Python scripts pass `py_compile`.
   - `Icons.zip` passes full 200-entry CRC32 verification.
   - `tools/check_upstream_hygiene.py` passes with **0 Zone-1 violations** (only 10 upstream files carry minimal Zone-2 hooks).
   - All 6 patches in `patches/upstream/` replay cleanly with `git apply --check` on a fresh detached `upstream-mirror` worktree.


---

## 🔥 Round 2: Adversarial Audit Findings & Remediations (`8 / 8` Fixed)

| # | Severity | Component | Adversarial Finding | Remediation Applied |
|---|---|---|---|---|
| **11** | **Critical** | `ext/parallel_native_scan.cpp` & `ext/fast_copy.cpp` | `errno` was passed directly into `formatSystemError(..., errno)` inside multi-argument constructors after `replaceCpy(_(...), ..., fmtPath(...))`, which can clobber `errno` before it is read. | Captured `const int ec = errno;` immediately after every failing syscall (`open`, `lstat`, `stat`, `copy_file_range`, `read`, `write`, `futimens`). |
| **12** | **Critical** | `ext/fast_copy.cpp` | Mid-copy I/O errors (e.g., `ENOSPC` after partial bytes were already transferred) returned `false` and silently fell back to `zen::copyNewFile()`, causing duplicate copy attempts and double-counted progress bytes. | Throw `FileError` immediately on any failure when `copiedBytes > 0`; only return `false` for fallback before any bytes are written/notified. |
| **13** | **Critical** | `ext/parallel_native_scan.cpp` | Worker threads used `cv_.wait(...)` instead of `zen::interruptibleWait(...)`, delaying immediate wakeup when `InterruptibleThread::requestStop()` is signaled on cancellation. | Switched worker queue waits to `zen::interruptibleWait(cv_, lk, ...)`. |
| **14** | **Critical** | `ext/ui_modernizer.cpp` | Raw `new FluentUiEventFilter()` leaked on exit and could fire during `wxApp` teardown after `wxSystemSettings` destruction. | Wrapped in RAII `FilterLifecycleGuard` (`std::unique_ptr` + `wxEvtHandler::RemoveFilter`) and added `!wxTheApp || wxTheApp->IsBeingDeleted()` early-exit guard. |
| **15** | **Critical** | `.github/workflows/build-portable.yml` | Linux CI installed `libwxgtk3.2-dev`, which lacks `wxApp::SetAppearance()` required by FreeFileSync 14.13 (`wx+/darkmode.cpp:90`). | Added cached **wxWidgets 3.3.0** build step (`actions/cache@v4`, `/opt/wxwidgets-3.3`) with `g++-14` so Linux x64 builds against wxWidgets 3.3+. |
| **16** | **High** | `ext/win32/vss_snapshot.cpp` | `~VssSnapshotManager()` runs during late CRT teardown; an uncaught exception during WMI cleanup could terminate the process abnormally. | Hardened destructor with exception guard around `releaseAllSnapshots()`. |
| **17** | **High** | `ext/portable_paths.cpp` | Relied on transitive includes for `logExtraError()` and `getItemName()`/`getParentFolderPath()`. | Added explicit `#include <zen/extra_log.h>` and `#include <zen/file_path.h>`. |
| **18** | **Medium** | `tests/smoke_test.py` | Only checked zip entry filenames without verifying 64-bit executable headers or `SHA256SUMS.txt` hashes. | Added strict **ELF64** (`0x7fELF` class 2) / **PE32+** (`0x020B`) 64-bit binary header checks and byte-for-byte `SHA256SUMS.txt` cryptographic verification. |
