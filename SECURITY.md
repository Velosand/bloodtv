# Security Policy

## Reporting a Vulnerability

If you discover a security vulnerability in BloodTV, please report it privately rather than opening a public issue:

- Use [GitHub Security Advisories](https://github.com/isbkch/bloodtv/security/advisories/new) on `isbkch/bloodtv` to submit a private report.

Include as much detail as possible (steps to reproduce, affected platform/version, and potential impact). We will acknowledge receipt and work on a fix before public disclosure.

## Scope & Caveats

- BloodTV is built with Anomaly's Blood (currently pre-alpha). Upstream notes that Blood's `std.crypto` and TLS implementations are unaudited; BloodTV uses `std.crypto` for LAN library sync and release checksum verification rather than high-assurance cryptographic workloads.
- Supported releases are the latest tagged release on the `main` branch.
