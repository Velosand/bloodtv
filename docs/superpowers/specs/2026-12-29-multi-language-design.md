# English, Arabic and Turkish

Status: approved 2026-12-29.

## Why

Users are asking for BloodTV in their own language. The interface of both apps (macOS and Android TV)
becomes available in English, Arabic and Turkish. Channel names, groups and programme titles stay as the
provider sends them.

## Behaviour

- The app follows the system language, or English when the system language is not one of the three.
- A picker (System, English, العربية, Türkçe) sits in the Mac sidebar and the Android side menu. It applies
  immediately and is saved on each device. It is not part of backups or LAN sync.
- It covers menus, dialogs, notices, errors, file panels and the Mac menu bar.
- Arabic is fully mirrored and keeps the digits 0-9. HLS, EPG, M3U, Xtream and similar terms stay as they are.

## Approaches

1. **Each app has its own translations (chosen).** The Mac uses a Blood text table in which a missing
   translation does not compile. Android uses `values`, `values-ar` and `values-tr`.
2. One shared table in `core`, exported through `core_ffi`: a single list, but the wording of the two apps
   differs a lot and Android loses its lint check for missing translations.
3. Translation files loaded at launch: easier for contributors, but gaps only show at run time.

## Constraints

- Some English text drives logic on the Mac (`stage == "Live"`, `"Built-in Test Streams"`). It must become
  typed state before anything is translated.
- `ui.Direction.RightToLeft` on a root style mirrors a whole window; tried on the guide, TV guide and player.
- Android's minimum is API 28 and the system per-app language setting starts at 33, so the app applies its own locale.

## Not included

Translated README or website, other languages, Arabic-Indic digits, search that ignores Arabic or Turkish
spelling variants, translating provider content.

## Checks

Tests cover all three languages; every screen is checked by screenshot in each. A native speaker should read
the translations before release.
