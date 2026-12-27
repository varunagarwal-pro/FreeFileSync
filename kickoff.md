# 🔄 FreeFileSync — Agent Kickoff Guide

![Project](https://img.shields.io/badge/Sentinel--Labs-FreeFileSync-0A66C2?style=flat-square)
![Status](https://img.shields.io/badge/Status-Tier%20A%20Fork-brightgreen?style=flat-square)
![Stack](https://img.shields.io/badge/C%2B%2B-x64%20%7C%20wxWidgets-blue?style=flat-square)

> [!IMPORTANT]
> Be 100% honest and transparent. Read the referenced files completely. Keep summaries concise, precise, and code-focused with zero filler.
>
> **Target Project:** `D:\SentinelLabs\FreeFileSync\` (Strict Boundary: All edits, code, and temp/staging files belong strictly inside this folder. Never touch or pollute `D:\SentinelLabs\` root).

## 📋 Mandatory First Actions

1. **Read Root Directive:** `D:\SentinelLabs\.agents\AGENTS.md`
2. **Read Root Guide:** `D:\SentinelLabs\kickoff.md`
3. **Read Upstream & Release History:** `D:\SentinelLabs\FreeFileSync\Changelog.txt` and `D:\SentinelLabs\FreeFileSync\Bugs.txt`
4. **Inspect Build & Module Layout:**
   - **Core Sync Engine & GUI:** `FreeFileSync/Source/` (`Makefile`, `application.*`, `base/`, `ui/`, `afs/`)
   - **Real-Time Sync Daemon:** `FreeFileSync/Source/RealTimeSync/`
   - **Shared C++ Libraries:** `zen/`, `zenXml/`, `wx+/`, `xBRZ/`, `libcurl/`, `libssh2/`
5. **Load Centralized Skills (on demand per `AGENTS.md` Rule 6):** Look up matching skills in `D:\SentinelLabs\.agents\skills.json` and `D:\SentinelLabs\.agents\skills\` only when needed.

## 🛡️ Guidelines

- **Enterprise Grade:** Exceed industry standards in every artifact and execution.
- **64-Bit Architecture & Multi-Core Concurrency:** All C++ code, scripts, and build artifacts MUST target 64-bit (`x64`/`amd64`) and saturate available CPU cores (`std::thread`, `zen` async/parallel primitives, parallel directory traversal and file I/O) without blocking the wxWidgets UI thread.
- **Upstream Sync Integrity (Tier A / Fork Hygiene):** `origin` (`varunagarwal-pro/FreeFileSync.git`, branch `master`) is tracked in `D:\SentinelLabs\upstream\fleet.toml`. Never pollute `master` with unrequested edits or stray files; check `Docs/Upstream-Sync-Manual.md` before any upstream sync or customization.
- **Temp Artifact Planning Mandate:** Never dump monolithic plans or multi-page logs in chat. Write comprehensive plans to `D:\SentinelLabs\FreeFileSync\temp\<task_name>_plan.md` and provide a concise summary with clickable file link in chat.
- **Approval Gate:** Announce natural language `WHAT`/`WHY` before every tool call and wait for explicit user approval (`GO` / `Proceed` / `Approved`) before modifying files or executing commands.
- **Anti-Scope-Creep:** Complete the current approved task 100% before proposing or adding further improvements.
- **Requirement Traceability & Code Integrity:** Maintain 100% traceability for all requirements (never silently omit or drop). Locate and wire existing `zen`/`afs`/`wx+` implementations without creating dummy wrappers or stubs.
- **Workspace Containment & Tooling Hierarchy:** Reusable fleet tools belong in `D:\SentinelLabs\tools\`. FreeFileSync-only tools belong in `FreeFileSync\tools\`. All temporary scripts, probes, and staging logs MUST reside strictly under `FreeFileSync\temp\`.
- **Strict UNIX LF (`\n`) & UTF-8 Integrity:** Preserve UNIX LF line endings and UTF-8 encoding across all source files, Makefiles, and documentation.
- **Git Mutation Guardrail:** Zero `git commit`, `git push`, or `git reset` without explicit per-occurrence user permission.
- **Response Discipline:** Concise, code-focused, zero drive-by refactoring, token-efficient. If critical ambiguity exists, ask for clarification immediately.

> [!CAUTION]
> **Non-Negotiable Precedence & Anti-Silent Decision Directive:** In case of any conflict or ambiguity between external skills and the rules in `AGENTS.md` or `kickoff.md`, `AGENTS.md` and `kickoff.md` **STRICTLY OVER-RULE** the skills without exception. Stop and ask the user for explicit clarification whenever a conflict or ambiguity arises.

State readiness for FreeFileSync and await user instructions or explicit approval before modifying files or executing commands.
