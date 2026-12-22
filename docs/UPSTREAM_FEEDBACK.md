# Upstream sync and feedback candidates

Review date: 2026-12-22. Upstream: LewisOrton/tailremote v2.4.0, f35f2523b973c085f096e1505306072e11428e99. Fork before merge: f72f9a6 (v2.3.3-preview.2).

## Contribution policy and licensing

The project ships GNU AGPL version 3. The README states that external PRs and proposed patches/implementations are not accepted; bug reports, reproduction steps, tests, diagnostics and feature/design directions are welcome. This maintenance policy does not restrict the AGPL permission to modify and redistribute a compliant fork. Keep license/attribution and make corresponding source available, including the applicable network-interaction source offer. Do not present fork test packages as official signed upstream releases.

No issue, comment or PR has been submitted as part of this sync. The following are drafts for review, expressed as user needs and reproduction scenarios rather than implementation patches.

## High-priority feature feedback

### Independent transmission limits in the browser

Problem: the user needs to compare original resolution with a lower-resolution stream at independently chosen FPS and bandwidth. Fit/1:1 display scaling controls presentation, while encoding dimensions, FPS and bitrate determine transport/decoder cost. The upstream Stream panel still offers Maxxing/Data Saver presets; the v2.4.0 offer-limit refresh helps but does not expose these independent choices.

Requested behavior: optional transmission resolution (automatic/native/720p/1080p/1440p), supported FPS cap and bandwidth cap, with actual received resolution/FPS/throughput shown alongside requested limits. Changes should survive reconnects and display switches, preserve aspect ratio, and avoid changing the host monitor mode. Leave preset defaults available.

Suggested validation: compare readable small text, scrolling and motion at fixed bandwidth; then change network conditions, switch displays and reconnect. Record received dimensions, decoded FPS, freezes and throughput. Actual hardware/codec limits may be lower than requested caps. Do not claim a performance improvement without comparable device measurements.

Existing discussions: #83 remains open (text clarity and actual/requested metrics). #71 is closed as not planned: the maintainer prefers automatic refresh-rate selection and explicitly invites reports of viewer refresh-rate misdetection. #43 is closed because existing Maxxing/adaptive FPS behavior was considered sufficient without comparative measurements. Do not repeat those manual-control requests as if they were undecided. Prefer a reproducible current-release report with actual/requested metrics and device/network evidence; keep manual controls in the fork if that product direction remains declined.

### Host-enforced view-only plus viewer opt-in

Problem: a sharing user may want observers to watch without injecting input or mutating clipboard/files/system state. A viewer may independently choose not to control. There is currently no upstream equivalent to the fork's complete two-sided permission policy.

Requested behavior: host sharing permission and viewer choice combine conservatively. A host set to view-only cannot be remotely upgraded. Video/audio, stream tuning and selecting existing displays remain available; input including binary text/magnify and SAS, clipboard/files and host display mutations are blocked. Downgrades must release held input and prevent already-pending asynchronous actions from executing later.

Suggested validation: test binary input, direct HTTP calls, omitted/foreign session identifiers, host and viewer toggles during pending offers/transfers/paste/display updates, and reconnects. This is a feature request within the documented authorized-viewer trust model, not an allegation that normal authorized control is a vulnerability.

Related discussion: #190 asks for independent clipboard/file-sync options. View-only is broader and should not be described as satisfying every independent sync-control requirement.

### Editable access token and readable sharing address

Problem: randomly generated codes are inconvenient for recurring trusted-LAN use. Users need a stable custom token and a clearly readable separation between server address and credential.

Requested behavior: custom token configuration with exact matching and persistence, existing random reset retained. Render address and token as visually separated segments; Copy/QR must contain the complete working URL without display decoration. Token changes should invalidate previous authentication. Keep local-only configuration and rate limiting.

Optional preference: allow short tokens only via explicit opt-in, with minimum four characters and no mandatory mixture of character categories. Default remains the stronger minimum. Discuss this separately from the core custom-token request because upstream intentionally accepts its generated six-character trusted-LAN codes and may prefer a different minimum policy.

Related discussion: #6 asks for direct-IP password support but predates current token authentication. Explain the remaining need as user-chosen/persistent credentials, not a claim that v2.4.0 Direct Mode has no authentication.

### Intel macOS preview builds

Problem: Intel macOS users have no official installer despite architecture-aware source builds. The fork uses separate macos-15-intel and arm64 CI jobs, executes native tests, verifies the packaged Mach-O architecture, and provides separate development packages.

Requested behavior: an official or explicitly best-effort x86_64 preview alongside arm64, with per-architecture verification and source/build provenance. Automated compilation/tests do not replace capture and GPU testing on actual Intel devices.

Existing discussion: #64 already requests this and explains prior maintainer constraints. Add real Intel-device diagnostics/test results there, rather than opening a duplicate or sending CI code patches.

## Partial overlap: optional Tailscale and simpler main UI

Upstream v2.4.0 now enables Direct by default when Tailscale is absent and adds LAN mDNS advertising. This addresses part of the original concern. The fork additionally makes Tailscale opt-in on fresh configurations even when installed, and emphasizes Start sharing / Connect by URL with network integration in secondary settings. That broader layout/default is a product preference; offer it as a design direction, acknowledge the upstream improvement, and do not demand replacement of the maintainer's preferred UI.

Related discussion: #208 already covers LAN discovery. Advertising now exists upstream; native peer-list discovery should be tested before asserting the entire issue is fixed or requesting another advertisement implementation.

## Already covered or unsuitable for repeated feedback

- Folder-read errors: v2.4.0 changelog records clean failure rather than silently successful partial drops (#200). Retain the fix and test it; do not report the old behavior as current.
- Data Saver/offer sizing: upstream commit 4211e28 refreshes offer resolution limits. The fork keeps independent live cap updates; report only a reproduced remaining gap.
- Direct default without Tailscale: upstream commit 40d509c implements it. A broader optional-network UI is the remaining preference.
- Persistent authentication: upstream c5b3790 adds persistent Direct cookies. The fork's random credentials and exact custom-marker revocation are design differences; only file a security report for a concrete current-release exploit within upstream's stated threat model, through private reporting.
- USB: explicitly excluded from this project and feedback scope.
- Fork-specific preview numbering, publishing workflows, fixed port preferences and unrelated refactors do not need upstream feedback.

## Merge integration checklist

- Preserve upstream binary control messages, presentation watchdog, codec negotiation and extracted panel module.
- Preserve fork manual stream limits, view-only policy and session headers in those paths.
- Preserve upstream Linux PipeWire/portal/Sway/software encoder/mDNS and Windows graphics/peer-auth updates.
- Preserve custom-token exactness, weak-policy validation, separate credentials and asynchronous revocation guards.
- Preserve both macOS architectures and restore only fork regression fixtures still required after upstream test consolidation.
- Verify native builds/tests exclusively through GitHub Actions; retain actual-device limitations in the final report.
