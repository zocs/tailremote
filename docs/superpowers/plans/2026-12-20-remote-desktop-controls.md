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

- [ ] Add behavioral tests for input/HTTP denial, token exactness and revocation.
- [ ] Implement host/session policy at execution boundaries.
- [ ] Update capture constraints, including explicit clearing and display switches.
- [ ] Add sharing, view-only, token and URL controls; make Tailscale secondary.
- [ ] Review source; Actions compiles and runs native tests.

## Task 2: Windows

Files: windows/host/{Host*,DirectNetwork*,SettingsStore*,rtc/*,media/*}; windows/panel/*; windows/tests/*.

Interfaces: same shared wire contract as Task 1, independently implemented.

- [ ] Add authorization, token and geometry behavior tests.
- [ ] Enforce policy on binary/JSON input, privileged actions and sensitive HTTP routes.
- [ ] Add token editing and random cookie sessions with revocation.
- [ ] Make sharing/URL viewing primary; persist policy; make Tailscale secondary.
- [ ] Review source; Actions compiles and runs Windows tests.

## Task 3: Linux

Files: linux/src/{host/*,tr_settings*,panel/*}; linux/tests/*.

Interfaces: same shared wire contract as Tasks 1-2.

- [ ] Add authorization, token and persisted-settings tests.
- [ ] Enforce policy on input and sensitive HTTP routes with safe downgrade.
- [ ] Update capture constraints and display switches.
- [ ] Add token/view-only controls; make Tailscale secondary and optional.
- [ ] Review source; Actions compiles and runs Linux tests.

## Task 4: Browser

Files: web/{app.js,panels.js,session.js,api.js,transfer*.js,input*.js,index.html,style.css,i18n.js}; web/stream-settings.js; tests/stream-settings.test.mjs.

Interfaces: shared spec request/response state and X-TailRemote-Session.

- [ ] Test validated sizing, fps/bitrate, persistence and permission behavior.
- [ ] Centralize preferences and aspect-preserving sizing.
- [ ] Add independent controls and update initial/live/display-switch payloads.
- [ ] Add viewer view-only and host-policy indication; clear input/clipboard work.
- [ ] Use safe storage and attach session headers to sensitive requests.
- [ ] Run JavaScript tests and minifier checks.

## Task 5: Integration and remote validation

Files: .github/workflows/{ci-checks.yml,build-windows.yml}; docs/DEVELOPMENT.md.

- [ ] Enable feature-branch checks and full three-platform builds.
- [ ] Upload unsigned test artifacts without publishing releases.
- [ ] Review summaries/diffs and correct cross-platform mismatches.
- [ ] Commit/push feature branch; fix Actions failures until green.
- [ ] Record test results, artifact links and runtime limitations.
