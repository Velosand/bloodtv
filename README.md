<div align="center">

# BloodTV

**A 2.1 MB native macOS IPTV player — zero Electron, zero FFmpeg, zero external dylibs.**

Built in [Blood](https://github.com/anomalyco/blood) with Apple's native `AVFoundation`, `Metal`, and `NSURLSession`, plus a pure-Blood local MPEG-TS → Live HLS relay.

<p>
  <a href="https://github.com/isbkch/bloodtv/releases/latest"><img src="https://img.shields.io/github/v/release/isbkch/bloodtv?label=download&amp;labelColor=1A1A22&amp;color=C82342" alt="Latest release"></a>
  <img src="https://img.shields.io/badge/macOS-15%2B_Apple_Silicon-C82342?labelColor=1A1A22" alt="macOS 15+ Apple Silicon">
  <img src="https://img.shields.io/badge/bundle_size-2.1_MB-C82342?labelColor=1A1A22" alt="2.1 MB app bundle">
  <img src="https://img.shields.io/badge/external_dylibs-0-2ECC71?labelColor=1A1A22" alt="Zero external dylibs">
  <img src="https://img.shields.io/badge/test_coverage-99%25-2ECC71?labelColor=1A1A22" alt="99% LLVM PGO test coverage">
  <img src="https://img.shields.io/badge/made_in-Blood_0.0.25-C82342?labelColor=1A1A22" alt="Made in Blood">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-PolyForm_Noncommercial_1.0.0-3B82F6?labelColor=1A1A22" alt="PolyForm Noncommercial 1.0.0"></a>
</p>

**[⬇ Download BloodTV for macOS (Apple Silicon)](https://github.com/isbkch/bloodtv/releases/latest)**

<img src="docs/images/guide.png" width="880" alt="BloodTV channel guide showing playlists, channel groups, favorites, fuzzy search, and HLS / TS-to-HLS stream badges">

</div>

---

## Why BloodTV?

Most desktop IPTV apps either wrap a browser in Electron (150–300 MB, sluggish on huge playlists) or bundle heavyweight media stacks like FFmpeg/VLC (50–120 MB of dylibs). **BloodTV** takes a radically leaner, macOS-native approach inspired by [Bloodstream](https://github.com/erik-kroon/bloodstream):

| | BloodTV | Typical Electron / Web IPTV | Bundled VLC / FFmpeg Apps |
| :--- | :--- | :--- | :--- |
| **App bundle size** | **2.1 MB** | 150–300 MB | 50–120 MB |
| **Third-party dylibs** | **0** (Apple system frameworks only) | Chromium + Node | libvlc / libav* / libmpv |
| **Video decoding** | Hardware `AVFoundation` + `AVPlayerLayer` | WebView / software mux | Mixed |
| **UI rendering** | Native Metal GPU (`blood` `ui`) | HTML/CSS/JS DOM | Qt / AppKit |
| **Raw MPEG-TS (`.ts`)** | Pure-Blood local TS → Live HLS relay | Often unsupported | Supported |
| **Custom HTTP headers** | Local secret-token HLS/TS proxy | Blocked by CORS | Supported |
| **Privacy** | No accounts, no cookies, no telemetry | Varies | Varies |

### Key Advantages

- **2.1 MB native binary, zero external dependencies:** Links strictly against Apple system frameworks (`AVFoundation`, `AppKit`, `CFNetwork`, `Foundation`, `Metal`, `QuartzCore`). No Homebrew packages or bundled codecs required.
- **Plays raw MPEG-TS IPTV feeds on `AVFoundation`:** Apple's `AVPlayer` doesn't natively play raw `.ts` live streams. BloodTV includes a pure-Blood **188-byte MPEG-TS → Live HLS segmenter** (`core/ts.blood` + `relay/relay.blood`) that syncs `0x47` packets, extracts PAT/PMT and video PIDs, cuts clean segments on H.264/HEVC keyframe & RAI boundaries using 90 kHz PTS timestamps, and serves a sliding-window live `.m3u8` over `127.0.0.1`.
- **Zero-copy hardware video compositing:** An `AVPlayerLayer`-backed `NSView` sits directly underneath Blood's transparent Metal `UiMetalView` (`window/plane.blood`). macOS composites video frames natively at 60fps with minimal CPU and battery draw while Blood renders translucent OSD controls and the quick-zap mini-guide on top.
- **Smart stream routing:**
  - Clean `https://` HLS (`.m3u8`) and MP4 streams go **straight to `AVPlayer`** (`HLS Direct` / `MP4 Direct`).
  - HLS feeds needing custom `User-Agent` / `Referer` headers or plain `http://` route through the **localhost HLS proxy** (`HLS Relay`), rewriting nested variant and segment URLs transparently.
  - Raw `.ts` and extensionless IPTV live endpoints stream through the **live MPEG-TS → HLS segmenter** (`TS -> HLS Relay`).
- **Single-connection friendly channel zapping:** Switching channels bumps an atomic generation counter that cancels the previous upstream `NSURLSession` stream immediately, preventing HTTP 403/509 kicks on single-connection IPTV accounts.
- **Real-world M3U / M3U8 support:** Handles `#EXTINF` attributes (`tvg-id`, `tvg-name`, `tvg-logo`, `group-title`, including commas inside quoted values), `#EXTGRP`, `#EXTVLCOPT:http-user-agent` / `http-referrer`, and Kodi-style `url|User-Agent=...&Referer=...` pipe options — from both local files (native `NSOpenPanel`) and remote URLs.
- **Instant fuzzy search & keyboard control:** Built-in fuzzy ranking (`pkg/fuzzy`), group filters, persistent favorites and recents, and full keyboard navigation.
- **Private by default:** Ephemeral `NSURLSession` (no cookies, no disk cache), localhost relay protected by a per-launch 128-bit random secret path token, and zero telemetry.

---

## Screenshots

### Live Player & Quick Channel Zap Mini-Guide
Translucent top/bottom playback controls and a slide-in channel zapper rendered by Metal directly over `AVPlayerLayer`:

<p align="center">
  <img src="docs/images/player.png" width="880" alt="BloodTV live player overlay with Quick Channel Zap mini-guide, live status, route badge, and playback controls">
</p>

### Add M3U / M3U8 Playlist Dialog
Paste any remote playlist URL or local `.m3u` path (or press `Cmd+O` for the native macOS file picker):

<p align="center">
  <img src="docs/images/dialog.png" width="880" alt="BloodTV Add M3U / M3U8 Playlist dialog">
</p>

---

## Install (Prebuilt Binary)

1. **[Download the latest `.dmg` from GitHub Releases](https://github.com/isbkch/bloodtv/releases/latest)** (macOS 15+, Apple Silicon — 1.5 MB DMG / 1.0 MB ZIP).
2. Open the disk image and drag **BloodTV.app** into **Applications**.
3. Since this release is ad-hoc signed (not yet Apple-notarized), clear macOS Gatekeeper quarantine once before first launch:

```sh
xattr -cr /Applications/BloodTV.app
open /Applications/BloodTV.app
```

---

## Build From Source

### Requirements

- **macOS 15+** on **Apple Silicon** (`arm64`)
- **Xcode Command Line Tools** (`xcode-select --install`)
- **[Blood](https://github.com/anomalyco/blood) `0.0.25`**:

```sh
curl -fsSLO https://github.com/anomalyco/blood/raw/HEAD/tools/install/install.sh && sh install.sh
export PATH="$HOME/.blood/bin:$PATH"
```

### Build & Run

```sh
git clone https://github.com/isbkch/bloodtv.git
cd bloodtv

# Run all unit & loopback integration tests
blood test

# Run tests + LLVM PGO coverage gate (enforces >= 90% function coverage)
./scripts/coverage

# Build & sign the standalone 2.1 MB macOS app bundle (build/BloodTV.app)
./scripts/bundle

# Launch BloodTV
open build/BloodTV.app
```

You can also pass a local `.m3u`/`.m3u8` file or playlist URL directly on the command line:

```sh
./build/BloodTV.app/Contents/MacOS/bloodtv /path/to/channels.m3u
./build/BloodTV.app/Contents/MacOS/bloodtv https://example.com/playlist.m3u
```

To regenerate headless Metal GPU screenshots of the UI without opening a window:

```sh
./build/BloodTV.app/Contents/MacOS/bloodtv look guide docs/images/guide.png
./build/BloodTV.app/Contents/MacOS/bloodtv look player docs/images/player.png
./build/BloodTV.app/Contents/MacOS/bloodtv look dialog docs/images/dialog.png
```

---

## Keyboard Shortcuts

| Shortcut | Action |
| :--- | :--- |
| `Cmd+O` | Open local `.m3u` / `.m3u8` file (`NSOpenPanel`) |
| `Cmd+L` | Open Add Playlist URL dialog |
| `Cmd+F` | Toggle native fullscreen |
| `Space` | Play / Pause |
| `Up` / `Down` | Previous / Next channel (zap) |
| `G` | Toggle Quick Channel Zap mini-guide over video |
| `I` | Show / hide player OSD |
| `M` | Mute / Unmute |
| `-` / `=` | Volume down / Volume up |
| `Esc` | Close dialog or return to channel guide |

---

## Architecture

BloodTV is organized into 7 small, cleanly separated Blood packages:

| Package | Responsibility |
| :--- | :--- |
| [`core/`](core/) | Pure logic (zero FFI): M3U/M3U8 parser, library/groups/favorites/fuzzy search, and 188-byte MPEG-TS → Live HLS segmenter |
| [`sources/`](sources/) | macOS `NSURLSession` networking (one-shot HTTP GET + live chunked streaming with custom headers) |
| [`relay/`](relay/) | Localhost-only secret-token HTTP server serving live segmented `.m3u8`/`.ts` and proxied HLS playlists |
| [`player/`](player/) | Native macOS `AVFoundation` (`AVPlayer`, `AVPlayerItem`, display sleep prevention) |
| [`window/`](window/) | AppKit bridge: `AVPlayerLayer` video plane under `UiMetalView`, `NSOpenPanel`, fullscreen toggle |
| [`app/`](app/) | Application state (`model.blood`), Metal GPU views (`view.blood`), main event loop & headless `look` (`run.blood`) |
| [`program/`](program/) | Thin CLI & app entry point (`main.blood`) |

---

## Testing & Coverage

BloodTV ships with **19 unit and loopback integration tests** across every package (`core`, `sources`, `relay`, `player`, `window`, `app`) plus an LLVM PGO-instrumented coverage gate ([`scripts/coverage`](scripts/coverage)) that enforces **≥ 90% function coverage**:

| Package | Function Coverage | What's Tested |
| :--- | :---: | :--- |
| `bloodtv` (`app/`) | **100.0%** (33/33) | All `Msg` transitions, headless Metal UI (`guide`, `player`, `dialog`), `run_playlist_fetcher`, full scripted `run_gui_with` loop |
| `bloodtv.core` | **100.0%** (24/24) | M3U/M3U8 parser (BOM, quotes, `#EXTGRP`, `#EXTVLCOPT`, pipe headers), favorites/recents/fuzzy search, 188-byte MPEG-TS → live HLS segmenter (H.264/HEVC, PTS wrap) |
| `bloodtv.relay` | **100.0%** (17/17) | Localhost HTTP server (`live.m3u8`, `seg-N.ts`, `HEAD`, `400`/`404`/`405`), live TS upstream pump, HLS header proxy & `.m3u8` URL rewriter |
| `bloodtv.player` | **100.0%** (9/9) | `CMTime`/`Moment` math, `AVPlayer` open/play/pause/volume/mute/tend/state/idempotent close |
| `bloodtv.sources` | **100.0%** (8/8) | Real loopback `NSURLSession` one-shot GET & live chunked streaming (`200`, `404`, `503`, `TooLarge`, `Cancelled`, `BadUrl`) |
| `bloodtv.window` | **75.0%** (3/4) | `AVPlayerLayer` attachment & teardown on hidden `NSWindow`, fullscreen check/toggle (only interactive `NSOpenPanel.runModal` excluded) |
| **Total** | **98.9%** (94/95) | Enforced via `./scripts/coverage` (`blood build --pgo=generate` + `llvm-profdata`) |

---

## Built On & Inspiration

- Inspired by [Bloodstream](https://github.com/erik-kroon/bloodstream) by Erik Kroon.
- Built with [Blood](https://github.com/anomalyco/blood) (`ui`, `ui.app`, `fuzzy`) and [mackit](https://github.com/erik-kroon/mackit).
- BloodTV does not provide, host, or endorse any IPTV streams or playlists (the built-in sample entries are standard public developer test streams from Apple, Mux, and Akamai).

---

## License

BloodTV is licensed under the **[PolyForm Noncommercial License 1.0.0](LICENSE)**.

- **100% free** to use, copy, modify, and redistribute for **any noncommercial purpose** (personal entertainment, hobby projects, learning, research, education, charities, and non-profits).
- **Commercial use is not permitted** without a separate commercial license from the copyright holder (`isbkch@gmail.com`).
