# English, Arabic and Turkish: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Both apps show their interface in English, Arabic (mirrored) or Turkish, following the system or an in-app choice.

**Architecture:** On the Mac every visible string is a case of `enum Text`; `Text.say(lang)` holds the three
translations side by side. State keeps typed values (`Stage`, `Text`, `NetError`) and is turned into words only
when drawn or announced. Android uses string resources, and its view model holds `UiText(resId, args)`.

**Tech Stack:** Blood 0.0.26 with pkg/ui, AppKit; Kotlin, Compose, Android resources.

**Spec:** `docs/superpowers/specs/2026-12-29-multi-language-design.md`

## Global Constraints

- Languages: system, `en`, `ar`, `tr`. The first supported entry of the system's language list wins; otherwise English.
- The choice is stored per device and never enters backups or LAN sync.
- Digits are 0-9 in every language. HLS, EPG, M3U, Xtream, PiP and similar terms are not translated.
- Provider content is not translated. Names that `core` makes up (`All Channels`, `Movies · x`, `Series · x`) are
  translated only when shown; the stored value does not change because filters compare it.
- macOS links Apple frameworks only. New selectors go in `window/package.blood`.

## Review Focus

- Switching language while channel rows are memoized: rows must be redrawn in the new language (Task 2).
- A Latin name or a leading Latin term inside an Arabic sentence keeps the sentence's order (Task 1).
- A `library.json` written before this change, or holding an unknown language code, still loads (Task 1).
- A user playlist called "Built-in Test Streams" is not mistaken for the samples (Task 1).
- Window buttons must not cover controls in the mirrored layout (Task 2).

### Task 1: Typed state and the text table (Mac)

**Files:** create `app/text.blood`, `app/text_tests.blood`; modify `core/store.blood`, `app/model.blood`,
`app/run.blood`, `app/update.blood`, `relay/relay.blood`, `player/mac.blood`, `sources/session.blood` and their tests.

**Produces:** `enum Lang { En, Ar, Tr }`; `Lang.parse(code) -> Option<Lang>`; `Lang.pick([str]) -> Lang`;
`Lang.name`, `Lang.is_rtl`; `enum Text`; `Text.say(t, lang) -> str`; `App.lang(a)`, `App.t(a, Text) -> str`,
`App.say(mut a, Text)`; `enum Stage { Connecting, Live, Buffering, Paused, Failed }`; `App.samples: bool`;
`App.load_samples()`; `Library.language: str = ""`; `Msg.SetLanguage(str)`, `OpenLanguageDialog`, `CloseLanguageDialog`;
`RelayStatus.error: Option<NetError>`; `PlayState.Failed(Option<str>)`; `Watching.error: Option<Text>`;
`UpdateStage.Failed(Text)`.

- [ ] Tests: `ar-EG`, `tr_TR`, `[fr, ar]`, `[fr]` pick; Latin-first Arabic text starts with U+200F and inserted names are
  isolated; old and unknown-language libraries load; a playlist with the samples' name is not the samples;
  `SetLanguage` saves and the backup JSON has no `language`.
- [ ] Implement, run `blood test`, commit.

### Task 2: Translated, mirrored Mac interface

**Files:** `app/view.blood`, `app/run.blood`, `window/{appkit,menu,panels}.blood`, `window/package.blood`,
`program/main.blood`, `scripts/bundle`, tests, `tools/cov/main.blood`.

**Produces:** `preferred_languages() -> Vec<str>`; `AppMenu.install()` then `AppMenu.retitle(m, [MenuTitle])`;
panel functions take `(message, prompt)`; `render_look(page, out, lang)`; `bloodtv look <page> <out.png> [en|ar|tr]`.

- [ ] Test: a channel row and TV guide row drawn in one language change after `SetLanguage`; every look page renders in each language.
- [ ] Every string in the views goes through `a.t`. Roots get `direction`. URL, login and pairing fields stay left to right.
- [ ] Language button above About, opening a dialog with System, English, العربية, Türkçe.
- [ ] Look at every page in Arabic and Turkish; fix clipping. Commit.

### Task 3: Android

**Files:** create `AppLanguage.kt`, `UiText.kt`, `res/values-ar/strings.xml`, `res/values-tr/strings.xml`; modify
`strings.xml`, `MainActivity.kt`, `BloodTvViewModel.kt`, `build.gradle.kts` (missing translations fail the build).

- [ ] All visible text from resources; `%s` rather than `%d`; the clock uses `Locale.ROOT`.
- [ ] `attachBaseContext` applies the stored choice; the picker calls `recreate()`.
- [ ] `scripts/build_android` and lint pass; check on an emulator in the three languages. Commit.

### Task 4: Docs and release checks

- [ ] README feature line, `look` usage, CLAUDE.md/AGENTS.md rule for new strings.
- [ ] `blood check`, `blood lint`, `scripts/coverage`, `scripts/bundle`, `scripts/build_android`. Fresh review of the branch. Push, draft PR.
