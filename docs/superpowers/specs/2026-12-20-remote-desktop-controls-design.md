# Remote desktop controls design

Approved by the user on 2026-12-20. USB is an independent project and excluded.

## Scope

Expose transmission resolution (auto, 720p, 1080p, 1440p, native), fps (auto, 30, 60, 90, 120), and bitrate cap (auto or 1-50 Mbps) independently of browser fit/actual scaling. Preserve aspect ratio and even dimensions. Hardware/codec limits win; actual stats remain visible. Persist per-display preferences and apply them during offers, live updates, display switching and reconnects. Native resolution means source pixels.

Both host and viewer have view-only controls. Effective viewOnly = hostViewOnly OR requestedViewOnly. Host policy is persisted and locally configurable, never remotely relaxed. View-only sessions receive video/audio, can adjust their own stream and select an existing display. They cannot inject input, SAS/unlock, access clipboard or files, wake other machines, install updates, or mutate host displays. Enforce in native data-channel handlers AND HTTP handlers. Downgrading releases held input and clears pending input/clipboard work.

Default host UI emphasizes start/stop sharing and connecting by URL. Tailscale management moves to secondary network settings. Fresh configurations use direct LAN/VPN mode without a Tailscale prerequisite; preserve saved network preferences. Do not launch Tailscale setup/discovery automatically when it is not selected.

Support a custom access token of 8-64 ASCII letters/digits/underscore/hyphen through local settings and POST /api/direct, preserving random generation. Custom tokens are exact and case-sensitive. Separate random HttpOnly session cookies from the reusable token. Invalidate cookie sessions when the token changes or sharing is disabled. Preserve local-key/origin checks, rate limiting and token-link flows.

Follow-up approved on 2026-12-21: add persisted allowWeakToken, default false. When enabled, custom tokens may contain 4-64 URL-safe ASCII characters, including only digits or only letters; no character-category combinations are required. With the option disabled the custom minimum remains eight. Explicit custom tokens are marked tokenIsCustom so even six-character values compare exactly; generated legacy short codes retain their normalization. Disabling weak tokens rejects an active custom token shorter than eight unless the same update replaces or rotates it. Policy validation is atomic. Display the base address followed by a decorative divider and a token label; copy and QR use the complete valid token-bearing URL without decorative characters. Publish the update as v2.3.3-preview.2, with both macOS architectures.

## Cross-platform wire contract

- GET /api/status: top-level viewOnly boolean describing host policy.
- POST /api/sharing (local authenticated only): accepts and returns a viewOnly boolean.
- POST /api/direct: optional token string alongside enabled, port, rotateToken.
- POST /api/offer: optional viewOnly boolean; answer includes effective viewOnly.
- POST /api/sessions/:id/access: accepts requested viewOnly; returns effective viewOnly. Caller must own session. Changes notify viewer with type session-access and viewOnly boolean.
- POST /api/sessions/:id/stream and /display: accept maxWidth/maxHeight together (320-16384), or both null to clear a previous cap. Existing fps/bitrate fields remain compatible.
- Viewer attaches X-TailRemote-Session to session, clipboard and transfer requests. Host checks ownership and permission before executing. Missing headers cannot bypass restrictions: use caller-owned session state, or deny ambiguous sensitive requests from callers with restricted sessions. Local administration stays separate.
- Forbidden view-only requests return HTTP 403 and code view-only.

## Validation

No local native compilation, compiler syntax checks or dependency source builds. Native builds and platform tests run exclusively on GitHub Actions. Local JavaScript tests and source/minifier checks are permitted. Push a feature branch; CI builds/tests all hosts without publishing releases.
