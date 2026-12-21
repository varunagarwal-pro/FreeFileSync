# Code Signing Policy

Free code signing provided by [SignPath.io](https://signpath.io/), certificate by [SignPath Foundation](https://signpath.org/).

## Signed Artifacts

This policy applies exclusively to official Windows x64 portable binaries compiled from this public repository (`https://github.com/varunagarwal-pro/FreeFileSync`) via GitHub Actions (`.github/workflows/build-portable.yml`):

- `FreeFileSync.exe` (inside `FreeFileSync-Portable-v*-windows-x64.zip`)
- `RealTimeSync.exe` (inside `FreeFileSync-Portable-v*-windows-x64.zip`)

Upstream FreeFileSync source code (© Zenju, GPLv3) is combined with Varun Agarwal's sovereign modifications (AGPLv3) in accordance with GPLv3 Section 13 and AGPLv3 Section 13. Complete corresponding source code is published in this repository.

## Team Roles

- **Fork Maintainer, Committer, Reviewer:** Varun Agarwal (`@varunagarwal-pro`)
- **Signing Approver:** Varun Agarwal (`@varunagarwal-pro`)

All repository access and SignPath roles require Multi-Factor Authentication (MFA). Every production signing request requires explicit approval.

## Key Protection & Privacy

- Private signing keys are stored solely inside SignPath's Hardware Security Modules (HSM) and are never accessible to build agents or developer workstations.
- This portable fork contains zero telemetry, zero advertising, and collects no personal data.
- To report a security issue or request revocation of a compromised build, open an issue at `https://github.com/varunagarwal-pro/FreeFileSync/issues`.
