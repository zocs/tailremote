# Weak token option and readable sharing address

User-approved follow-up. USB remains excluded. Native compilation and native tests run only in GitHub Actions.

- Persist allowWeakToken with default false on all hosts. Custom length is 8-64 normally, 4-64 when enabled. Pure numeric or alphabetic values are valid; no composition requirement.
- Persist tokenIsCustom to keep custom six-character values exact. Legacy generated six-character tokens retain normalization.
- Validate complete configuration atomically. Reject disabling weak tokens with an active custom value shorter than eight unless the same update replaces or rotates it.
- Revoke authentication on token or custom-marker changes. Preserve origin, local-administration and rate-limiting boundaries.
- Native interfaces provide the opt-in and show address, decorative divider, then token. Copy and QR use the undecorated complete URL.
- Add regression tests for boundaries, persistence, disable transitions, exact six-character matching and URL formatting.
- Build/test macOS arm64 and x86_64, Windows x64 and Linux x86_64 using existing Actions.
- Publish v2.3.3-preview.2 with all four platform packages and updated SHA-256 checksums after validation.
