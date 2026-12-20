# Remote Desktop Controls Implementation Plan

> For agentic workers: use focused workers for disjoint platform directories; review each deliverable and run integrated GitHub Actions validation.

**Goal:** Configurable streaming, custom tokens, optional Tailscale and host-enforced view-only on three platforms.

**Architecture:** Native hosts own authorization/capture limits; browser owns preferences and controls. Platform tasks are independent after pinning the shared HTTP contract.

**Tech Stack:** JavaScript, Swift/AppKit, C++/Win32, C/Wayland, GitHub Actions.

**Spec:** docs/superpowers/specs/2026-12-20-remote-desktop-controls-design.md

## Global Constraints

- No USB implementation.
- No local native compilation; builds/tests use GitHub Actions.
- Preserve aspect ratio and existing auth/origin/local-key checks.
- Host view-only cannot be bypassed through binary input or HTTP.
- Do not publish releases or modify main.

## Task 1: macOS

Files: macos/Sources/TailRemote/{HostController.swift,Server.swift,DirectNetwork.swift,Support.swift,Media/*,UI/*}; macos/Tests/HostHTTPServerTests/*.

Interfaces: implement every shared wire contract in the spec, persisted host/session policy, live geometry, custom token and random cookie sessions.

- [x] Add behavioral tests for input/HTTP denial, token exactness and revocation.
- [x] Implement host/session policy at execution boundaries.
- [x] Update capture constraints, including explicit clearing and display switches.
- [x] Add sharing, view-only, token and URL controls; make Tailscale secondary.
- [x] Review source; Actions compiles and runs native tests.

## Task 2: Windows

Files: windows/host/{Host*,DirectNetwork*,SettingsStore*,rtc/*,media/*}; windows/panel/*; windows/tests/*.

Interfaces: same shared wire contract as Task 1, independently implemented.

- [x] Add authorization, token and geometry behavior tests.
- [x] Enforce policy on binary/JSON input, privileged actions and sensitive HTTP routes.
- [x] Add token editing and random cookie sessions with revocation.
- [x] Make sharing/URL viewing primary; persist policy; make Tailscale secondary.
- [x] Review source; Actions compiles and runs Windows tests.

## Task 3: Linux

Files: linux/src/{host/*,tr_settings*,panel/*}; linux/tests/*.

Interfaces: same shared wire contract as Tasks 1-2.

- [x] Add authorization, token and persisted-settings tests.
- [x] Enforce policy on input and sensitive HTTP routes with safe downgrade.
- [x] Update capture constraints and display switches.
- [x] Add token/view-only controls; make Tailscale secondary and optional.
- [x] Review source; Actions compiles and runs Linux tests.

## Task 4: Browser

Files: web/{app.js,panels.js,session.js,api.js,transfer*.js,input*.js,index.html,style.css,i18n.js}; web/stream-settings.js; tests/stream-settings.test.mjs.

Interfaces: shared spec request/response state and X-TailRemote-Session.

- [x] Test validated sizing, fps/bitrate, persistence and permission behavior.
- [x] Centralize preferences and aspect-preserving sizing.
- [x] Add independent controls and update initial/live/display-switch payloads.
- [x] Add viewer view-only and host-policy indication; clear input/clipboard work.
- [x] Use safe storage and attach session headers to sensitive requests.
- [x] Run JavaScript tests and minifier checks.

## Task 5: Integration and remote validation

Files: .github/workflows/{ci-checks.yml,build-windows.yml}; docs/DEVELOPMENT.md.

- [x] Enable feature-branch checks and full three-platform builds.
- [x] Upload unsigned test artifacts without publishing releases.
- [x] Review summaries/diffs and correct cross-platform mismatches.
- [x] Commit/push feature branch; fix Actions failures until green.
- [x] Record test results, artifact links and runtime limitations.

## Validation record

- Production code: 8f84ccd. The later 0233b5b only changes Windows HTTP contract tests.
- CI Checks passed: https://github.com/zocs/tailremote/actions/runs/50668328327
- Windows build/tests/packaging passed: https://github.com/zocs/tailremote/actions/runs/50669111638
- JavaScript: 161 tests. macOS: 217 tests and release contracts. Linux: 18 tests and 17 sanitizer tests. TailRTC: 9 tests per crypto backend.
- Local native compilation: none.
- Scoped independent reviews confirmed that all identified authorization and viewer-state issues are addressed.
- Preview packages are development builds; native capture permissions, lock screens and hardware behavior still require device testing. Linux host-to-viewer file download remains unimplemented.
