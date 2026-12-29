# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

BloodTV is an IPTV player: a native macOS app (Apple Silicon, macOS 15+) and a Linux x86_64 app, both written in [Blood](https://github.com/anomalyco/blood), and an Android TV app (Kotlin/Compose + Media3) that shares the Blood parsing core through a C-ABI library.

## Commands

Blood is pinned to `0.0.26` in `workspace.blood` and lives in `~/.blood/bin` (add it to `PATH`). `blood guide` covers the language offline.

```sh
blood check                      # typecheck & ownership, whole workspace
blood lint
blood test                       # all tests
blood test relay                 # one package (or a file: relay/relay_tests.blood)
blood test -k "resolve_url"      # one test, by substring of its name
blood test --list

./scripts/coverage               # blood test + PGO coverage; fails under 90% function coverage
./scripts/bundle                 # build/BloodTV.app, ad-hoc signed (--dmg to package)
./scripts/build_android          # cross-compiles core_ffi, then builds the release APK into build/
./scripts/setup_linux_deps       # Linux only (sudo): Clang >= 19, dev packages, mpv, wgpu-native v29
./scripts/bundle_linux           # Linux tarball + .deb into build/

# Render a UI page to PNG without opening a window
./build/BloodTV.app/Contents/MacOS/bloodtv look guide out.png [en|ar|tr]
# pages: guide tvguide player airplay dialog xtream epg float update about language sync series notice narrow
```

`build_android` needs the Android SDK 35, NDK 27, CMake 3.22.1 and JDK 21. On Linux, set `BLOOD_CC` to a Clang >= 19 when the system one is older. CI runs `blood check`, `scripts/coverage` and `scripts/bundle` on macOS; `setup_linux_deps`, `blood check`, `scripts/coverage` and `scripts/bundle_linux` on Linux; and `scripts/build_android` on Linux.

## Architecture

Packages, from the bottom up: `core` (pure logic, no capabilities or FFI) → `sources` (NSURLSession; libcurl on Linux), `player` (AVPlayer; mpv on Linux), `window` (AppKit; zenity/kdialog and XDG paths on Linux) → `relay` → `app` → `program` (`main`). Each `package.blood` declares its capabilities and an allowlist of FFI symbols, so a new Objective-C selector or C function must be added there too.

### App state and effects

`app/` is a message/effect loop:

- `model.blood`: `App.hear(msg)` does the state transitions. It does no I/O; it pushes `Effect`s onto `a.pending`.
- `view.blood`: draws from `App` and emits `Msg`s.
- `run.blood`: `run_gui_with` starts the background tasks and calls `window_loop`, which drains worker results into `App` and executes the pending effects.

Fetching playlists, EPG, logos and updates happens in forked workers. Each has a job queue and an inbox, both `Shared<Mutex<Vec<…>>>`, polled by the loop. `Shared` and `Relay` values are linear: every `.share()` needs a matching release.

`run_gui_with` also accepts a scripted `Vec<Msg>` and a support-directory override, which is how the tests drive the whole loop headlessly.

State lives in `~/Library/Application Support/BloodTV` (Linux: `$XDG_DATA_HOME/BloodTV`, default `~/.local/share/BloodTV`): `library.json` (sources, favorites, resume positions), `cache.db` (SQLite playlist and EPG cache, stale after 6 hours) and `logos/`.

### Playback path (macOS)

`Relay.prepare` picks the URL that AVPlayer opens:

- `https://` HLS or direct files with no custom headers: played directly.
- Other HLS (plain HTTP, or custom User-Agent/Referer): proxied through the localhost relay, which rewrites playlist URLs.
- Everything else, including raw `.ts` and extensionless URLs: `run_pump` streams it into `core`'s `TsSegmenter`, served as live HLS.

Each channel change bumps `active_gen`, and work holding an older generation stops. This matters because many IPTV accounts allow only one connection, so any new upstream work must check the generation.

Video is an `AVPlayerLayer` view inserted below Blood's `UiMetalView` (`window/plane.blood`); the UI is drawn transparently on top.

### Playback path (Linux)

`Player` (`player/player.blood`) hides the platform. On Linux, `.PlayChannel` skips `Relay.prepare`: `MpvPlayer.open` connects to mpv's JSON IPC socket (starting `mpv --idle` through `setsid -f` the first time) and sends `loadfile … replace` with the channel's User-Agent and Referer, so a channel change reuses the running mpv. `StopPlayback` and app exit call `Player.quit`; closing mpv's window surfaces `Failed("mpv closed")`, which returns to the guide. Networking (`sources/`) runs on libcurl through `curl_shim.c`.

### Keeping macOS code out of Linux builds

A Linux build fails if any `@target(os: "macos")` symbol is reachable. Every macOS-only entry point starts with `if !(std.os.target() is .MacOs) { … }`, written inline: Blood does not prune the branch when the check sits in a helper function. Linux-only services (`Curl`, `LinuxShell`) are provided next to their macOS counterparts in every `provide` list.

`relay/sync.blood` is a separate server that is reachable on the LAN. It hands the library backup to Android TV using a pairing code and QR.

### Android

`core_ffi` exports stateless `bloodtv_*` functions that take bytes or JSON and return a malloc'd JSON string. Android does its own networking and playback; only parsing, EPG and search come from Blood. Adding or changing an export touches:

1. `core_ffi/ffi.blood` (the `*_json_str` function and its `@export` wrapper)
2. `android/app/src/main/cpp/bloodtv_jni.c` (calls go between `blood_thread_enter`/`blood_thread_leave`, and the result is released with `bloodtv_free`)
3. `NativeCore.kt` (the `external fun` and JSON decoding)

`bloodtv_core.h` and `jniLibs/` are generated by `scripts/build_android` and gitignored.

## Project rules

- The macOS app links only Apple system frameworks; CI fails on any other dylib. The Linux binary links only system libraries plus the bundled `libwgpu_native.so` (in `/usr/lib/bloodtv` for the `.deb`).
- Shared IPTV logic (parsing, EPG, search) belongs in `core/`, exposed through `core_ffi/`, so both platforms get it.
- Every on-screen string exists in English, Arabic and Turkish: on macOS as a `Text` case in `app/text.blood`, on Android in `values/`, `values-ar/` and `values-tr/` (release lint fails on a missing one). The macOS local-network prompt is translated in `scripts/bundle`. Provider content is never translated.
- Arabic mirrors the layout. On macOS, wrap any text that can break onto a second line in `paragraph()`, or the toolkit clips it. Check new screens with `look <page> <out.png> ar`; `narrow` is the smallest window with long names.
- Coverage is measured by a separate harness, `tools/cov/main.blood`, not by the `*_tests.blood` files. New functions need a call there as well as a test.
- The version is hardcoded in several places. For a bump, run `git grep` for the old version; it appears in `scripts/`, `core_ffi/ffi.blood` and its test, `tools/cov/main.blood`, the Android Gradle and Kotlin files (also raise `versionCode`), and the README and its release badge.
- After publishing a GitHub release, run `scripts/update_tap <version>` to update the Homebrew cask in `isbkch/homebrew-tap`. It needs the release's macOS `.zip` and `SHA256SUMS.txt`.
- The in-app updater (`app/update.blood`) accepts only builds matching the pinned bundle identifier and Developer ID team, so changing either breaks updates for installed copies.
