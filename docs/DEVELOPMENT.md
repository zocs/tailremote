# Development, Packaging & Testing

This document covers building TailRemote from source, signing/notarizing macOS releases, and running end-to-end tests.

---

## Build from Source

### macOS
Requires Xcode Command Line Tools (Swift 5.10+) on Apple Silicon (macOS 13.0+):

```sh
./macos/install.sh
open ~/Applications/TailRemote.app
```

This builds `TailRemote.app`, installs it to `~/Applications/TailRemote.app`, and symlinks the CLI to `/opt/homebrew/bin/tailremote`.

Settings are persisted in `~/Library/Application Support/TailRemote/settings.json`.

### Windows
Requires CMake 3.24+ and Visual Studio 2022 Build Tools. See [windows/README.md](../windows/README.md) for full Windows setup and build instructions:

```powershell
.\windows\build.ps1 -Architecture x64
```

### Omarchy / Arch Linux
Requires CMake, Ninja, GCC, `wayland`, `wayland-protocols`, `libpipewire`, `wl-clipboard`, and `curl`:

```sh
./tailrtc/scripts/build_mbedtls_min.sh
cmake -S linux -B linux/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build linux/build
ctest --test-dir linux/build --output-on-failure
```

### Slim WebRTC Source Build (macOS Benchmark / Receiver Harness Only)
Production macOS, Windows, and Linux builds use the in-tree C `tailrtc/` engine. If you want to run the macOS head-to-head `MediaTransport` benchmark against libwebrtc M158 as a reference receiver:

```sh
# macOS: build slim WebRTC.xcframework for the reference receiver / benchmark harness
./scripts/webrtc/build-macos.sh
TAILREMOTE_WEBRTC_LOCAL_PATH=/path/to/WebRTC.xcframework swift test --package-path macos
```

---

## Packaging & Notarization (macOS Release)

To build a signed `.dmg` and `.zip` for distribution (requires a `Developer ID Application` certificate):

```sh
# One-time setup for Apple notarization credentials
xcrun notarytool store-credentials tailremote \
  --apple-id <your-apple-id> \
  --team-id <YOUR_TEAM_ID> \
  --password <app-specific-password>

# Build, sign with hardened runtime, notarize, and staple
NOTARY_PROFILE=tailremote ./macos/release.sh
```

Output artifacts are written to `macos/dist/`.

---

## End-to-End Tests

With a virtual display active on macOS, run the visual input fixture on the host:

```sh
swift tests/e2e/input-fixture.swift
```

On the viewer machine (Chrome + Node.js 22+):

```sh
HEADED=1 node tests/e2e/viewer.mjs "$HOST_URL/display/virtual" --fixture
```


## Fork development: remote desktop controls

All native compilation and native tests for the remote desktop controls branch run on GitHub Actions. Push feat/remote-desktop-controls to run CI Checks (Web, Linux, macOS) and Build Windows (Unsigned). These workflows produce test artifacts without publishing a release. No local native compilation is required.

macOS preview builds cover both Apple Silicon (arm64) and Intel (x86_64). CI runs each architecture on its matching hosted runner, uses separate dependency caches and artifact names, and checks the packaged Mach-O architecture before upload. The Intel package is named TailRemote-2.3.3-preview.2-macos-x86_64.zip.

The browser Stream panel independently controls transmission resolution, frame rate and an integer bandwidth cap from 1 to 50 Mbps. Automatic or original transmission resolution is separate from Fit/1:1 display scaling. Host hardware and negotiated codec limits determine the actual stream; current measurements appear in the panel. Changes persist across reconnects and display switches.

The host sharing settings provide view-only and an editable 8-64 character access token (ASCII letters, digits, underscores and hyphens). The browser has its own view-only control. Effective permission is the intersection of host and viewer choices: a host that allows only viewing cannot be remotely upgraded. In view-only mode, video/audio and per-session streaming/display selection remain available, while input, clipboard, files, unlock and host display mutations are blocked. Random login cookies are distinct from the reusable access token and are revoked when it changes.

Enable Allow weak password in the host token settings to accept 4-64 character custom tokens, including pure digits such as 1234. The option is disabled by default; neither mode requires a mixture of letters and numbers. Disabling it while a short custom token is active requires replacing the token with at least eight characters or generating a new random token. Custom tokens compare exactly, including six-character numeric values.

Sharing displays the base address and token as separate visual segments. Copy Link and the QR code contain the full token-bearing URL, without decorative dividers. The separation is only for readability.

Fresh configurations use LAN/VPN sharing; Tailscale is optional under Network settings. Existing saved choices remain valid. LAN/VPN mode retains its existing HTTP transport model; use your existing encrypted VPN for connections beyond a trusted LAN. USB redirection is outside this fork change.

Test artifacts are unsigned or ad-hoc signed development builds. The Linux artifact includes web assets; start it with --web-dir pointing to the extracted web directory. The macOS ZIP contains the application bundle; Windows artifacts contain the portable/setup packages. A successful Actions build validates compilation and automated tests; real capture, permissions, lock screens and touch behavior still require device testing.
