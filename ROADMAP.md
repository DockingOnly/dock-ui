# Dock UI roadmap

Live page: https://claude.ai/artifact/1y8cJgC4YyDxQSfFzwCpWm, drawn from
`docs/roadmap/roadmap.json` (`docs/roadmap/index.html` is the page). When this file changes,
change the JSON to match and republish both files.

## What's left

### In Dock UI

- [ ] Check in a game what was only compile-checked here (Dec 19 2026). `dock::rex13::WatchPads`:
      no game calls it yet, and its Windows SDL path was built against stand-in headers. The safe
      start in `dock::App` on SDK 0.10: the core's part has tests, the `dock::App` part none. The
      first game to use each checks it
- [ ] Pad reads off Windows on SDK 0.13: the menu's Back + Start, the achievements panel and
      `WatchPads` find SDL by its DLL, so Linux builds read no pad there

### In the games and launchers

- [ ] Try 3on3NHL's launcher on `Dock.Wpf` on Windows, then merge it (branch
      `claude/dock-wpf-launcher`, Dec 20 2026: Dock's glass, achievements page and toasts, as
      nbajam's has. It builds and publishes; nobody has run it yet)
- [ ] Move the 3on3NHL and nbajam launchers onto `Dock.Launcher`: each keeps its window, its own
      paths and a profile (nbajam about 2,350 lines fewer, 3on3NHL about 2,050). Both were built
      and their `--prepare` checked on the core outside the games; not done from Dock UI, since
      both games have work in progress in their trees. 3on3NHL picks up nbajam's newer toolchain
      checks, the build tree under RecompLauncher's data folder and `--play` closing with the
      launcher. NHL Legacy's launcher (its M6) is the first written on the core
- [ ] nbajam's video.pending onto Dock UI's safe start (`dock::App`, SDK 0.10)
- [ ] Build and try 3on3NHL's performance overlay (branch `claude/dock-performance-overlay`,
      written Dec 20 2026 but not built: that needs the game's SDK and files), then merge it
- [ ] The back-ports still open (table below): blur-recomp and nflblitz-recomp in game, the
      NHL Legacy launcher, and a toast host for each game not on ReX

### In the ReXGlue SDK

- [ ] Frame generation, so the performance window's frame gen row has something to report
- [ ] The in-game blur in the Vulkan presenter (Linux builds): `patches/rexglue/0031` is D3D12 only
- [ ] A hook before SDK 0.13 reads `app.config_file`, so safe start covers
      `dock::rex13::InstallSettingsMenu` too (the SDK holds "Next start" values itself there)
- [ ] A pad-read call on SDK 0.13, for the performance window's input latency row (NHL Legacy
      shows none)

## Setup

- [x] Extract `src/dock` from 3on3NHL-recomp into this repo (core and ReX layers, CMake
      INTERFACE libraries, style guide).
- [x] Switch 3on3NHL-recomp to the submodule (`thirdparty/dock-ui`, link `dock_ui_rex`,
      delete `src/dock`): done on its `feature/secret-characters` branch, reaches main with it.
- [x] GitHub remote: https://github.com/DockingOnly/dock-ui (public)
- [x] License: PolyForm Strict 1.0.0 from `4b40c8c` (Dec 19 2026); versions up to `8592f66` stay
      under MIT

## Components

- [x] Toasts (notice, reward, achievement unlock)
- [x] Achievements panel (F7)
- [x] Status and paused cards (drawn by the game with core helpers)
- [x] One-step setup for ReX games (`dock::App`)
- [x] Controller support in the achievements panel
- [x] Fonts beyond Windows (open families found on the system or shipped by the game)
- [x] Bundle an open font (Inter 4.1, OFL) so Linux builds look the same without installed fonts
- [x] Shared launcher library `wpf/Dock.Wpf`: theme, buttons, progress bar, scroll bars,
      achievements page (`AchievementsView`, `AchievementStore`) and toasts
- [x] nbajam's launcher on `Dock.Wpf` (Dec 10 2026)
- [x] A shared launcher core (`wpf/Dock.Launcher`, `GameProfile`; Dec 20 2026): STFS, the
      player's copy, Build Tools, build pipeline, updates, problem reports and RecompLauncher's
      `--prepare` / `--play`, with tests (`wpf/Dock.Launcher.Tests`). Taken from nbajam's copies
      (the newer toolchain checks) and NHL's updater (an undo that stops halfway keeps everything)
- [x] Xbox 360 disc images in the launcher core (`XdvdfsImage`; Dec 20 2026): a full dump (XGD1,
      XGD2, XGD3) or a trimmed `.iso`, read and unpacked without extract-xiso, `$SystemUpdate`
      left out. `GameProfile.OnDisc` for games that came on a disc (NHL Legacy). Checked on NHL
      Legacy's disc: the same files as extract-xiso
- [x] `GameConfig` reads and writes the game's `.toml` by table (Dec 20 2026): an SDK 0.13 game
      saves its settings as tables, so `title.game_root` comes back as `game_root` under
      `[title]`. The launcher lost the disc image after any in-game settings change, and a
      rebuild wrote the dotted key above `[title]` again, which toml++ refuses (the game then
      read no settings at all). A key is now found and replaced wherever the file keeps it, and a
      new one goes into its table; flat top-level keys (nbajam's) work as before
- [x] A shared settings sheet (`dock::SettingsSheet`, core layer, any SDK), lifted from NHL
      Legacy's F1 menu (Dec 12 2026). Games describe rows; the sheet draws and drives them
- [x] Move NHL Legacy's F1 menu onto `dock::SettingsSheet` (its rows stay in the game; Dec 12 2026)
- [x] No banding: every soft gradient blends per vertex instead of stacked layers (Dec 12 2026)
- [x] In-game panels take the launcher's accent (`dock-theme.ini`, `dock::LauncherAccent`)
- [x] Every game on Dock UI's current main (`tools/sync-games.ps1`, post-commit hook)
- [x] NHL Legacy's settings menu for the ReX layer's SDK: `AppOptions::settings_menu` opens it on
      F1 or Back + Start, with the SDK's common settings in NHL Legacy's rows and words, saved to
      the game's .toml, and a restart for "Next start" changes (`dock_settings_menu.h`; Dec 18 2026)
- [x] A safe start for the menu's "Next start" rows on SDK 0.10 (Dec 19 2026): a launch that tries
      them and never reaches `AppOptions::ready` hands the next one the lines that last worked
      (`dock::NoteSafeStart` / `CheckSafeStart` / `ConfirmSafeStart` in the core, `dock::App`,
      `<game>.toml.safe-start`)
- [x] Key rebinding rows (press a key to bind) in the sheet (Dec 18 2026): `SettingRow::keys` and
      `SettingRow::listen` in the core; the host reads the key. On SDK 0.13,
      `dock::rex13::KeyRows` builds them for the menus' keys (`ui.bind.*`) and the keyboard as a
      controller (`hid.keybind_*`), reading keys from ImGui (the SDK's key capture sees none while
      a menu holds the keyboard). Controller buttons can't be remapped: SDK 0.13 has no setting
      for it
- [x] Controller prompts that match the pad (`dock_pad.h`, `{pad:A}`): Xbox, PlayStation and
      Nintendo glyphs across the sheet, the achievements panel and toasts (Dec 13 2026)
- [x] Prompts follow the controller pressed last, with two kinds connected (`dock_input.h` on
      SDK 0.10, `rex13/dock_pads.h` on 0.13; Dec 13 2026)
- [x] A performance overlay (`dock::DebugWindow`, `dock::perf`; F9 on `dock::App` cycles a frame
      counter, a window and off): frame rate, frame time graph, lows, jitter, pacing, measured
      input latency, frame generation rate (Dec 13 2026). Each game adds
      `dock::perf::FrameSwapped()` to its swap hook
- [x] The performance overlay for SDK 0.13 games (`dock_ui_rex13`,
      `dock::rex13::InstallPerformanceOverlay`; Dec 13 2026)
- [x] The settings menu on SDK 0.13 (`dock_ui_rex13`, `dock::rex13::InstallSettingsMenu`; Dec 18
      2026): NHL Legacy's menu with its SDK rows, F1 / Back + Start, saving, restart and exit
- [x] Toasts on SDK 0.13 (`dock::rex13::ShowNotice`; Dec 18 2026): notices, drawn by the same
      `dock::ToastStack` as on SDK 0.10
- [x] NHL Legacy on `dock::rex13::InstallSettingsMenu` (Dec 19 2026): `nhllegacy_menu.cpp` keeps
      only its own rows and words, and dropped its copy of the menu. The menu gained what NHL's
      copy had grown since: game rows that replace an SDK row or go `after` one, the Keys tab
      (`key_rows`), the Achievements row, controller connect toasts, restart-pending and
      save-failed toasts, Sharpening and Output device rows, ultrawide window sizes, F4 unbinding,
      the `notice` script step, `RestartGame()`
- [x] Achievement unlock toasts and the achievements panel on SDK 0.13 (Dec 18 2026,
      `dock_ui_rex13`, `dock::rex13::InstallAchievements`): the list and unlocks from the title's
      achievement manager, icons from its XDBF (`GetTitleXDBF`), XN_SYS_UI while open, the list
      and icons written for `Dock.Wpf`'s page. The panel itself is core
      (`dock::AchievementsSheet`). Needs NHL Legacy's SDK patch 0027, which lets a program take the
      `achievements` overlay and turn the SDK's toast off (`ui.achievement_toast`)
- [x] `dock::rex13::App` (Dec 18 2026): an SDK 0.13 game derives from it, as SDK 0.10 games do
      from `dock::App`: theme and fonts, toasts, the achievements panel, the performance overlay
      when asked for
- [x] `dock::rex13::WatchPads` off `IInputSystem::GetState`, which can deadlock from the UI thread
      (NHL Legacy found it, LOG 2026-12-14; Dec 19 2026): it takes the `IUISystem`, and each look
      runs there and reads every pad through SDL (`host::ReadPads`, `src/rex13/dock_host_pad.cpp`).
      Windows only, as the host pad reads are
- [x] Real backdrop blur in launchers (`wpf/Dock.Wpf/DockGlass.cs`)
- [x] Real backdrop blur in game, via an SDK render pass (`patches/rexglue/0031`, D3D12;
      checked in nbajam Dec 11 2026)

## Back-ports

| Game | Engine | In-game | Launcher | Performance overlay | Notes |
|---|---|---|---|---|---|
| 3on3NHL-recomp | ReX | Done (submodule) | Branch `claude/dock-wpf-launcher` (Dec 20 2026), on `feature/secret-characters`: builds, not run on Windows yet | Branch `claude/dock-performance-overlay` (Dec 20 2026), on `feature/secret-characters` and Dock UI `3656da0`: F9 in place of its own counter, the swap `sub_822D4C00`, latency, `show_fps` moved to `performance_overlay`. Not built yet | Origin; on the submodule since its `feature/secret-characters` branch  |
| nbajam-recomp (OFE Plus) | ReX | Done (Dec 10 2026) | Done (Dec 10 2026) | Branch `claude/youthful-curie-36utn6` (Dec 13 2026), on the settings menu branch: F9, Settings > Display row, latency | First game on `dock::App`; unlock toasts stay out while RecompLauncher shows its popup. The game writes `584111EC.list.json` and icons for the launcher's page  |
| blur-recomp | ReX | Not yet | none | — |  |
| nflblitz-recomp | ReX | Not yet | none | — |  |
| nhl legacy recomp | ReX (SDK 0.13) | Done (Dec 18 2026) | Not yet (M6) | F9 via `dock_ui_rex13`, menu row; no latency (no pad-read call in SDK 0.13) | On `dock::rex13::App`: toasts, the achievements panel (F7, SDK patch 0027). On `dock::rex13::InstallSettingsMenu` (Dec 19 2026): its F1 menu keeps only NHL's own rows and words  |
| mgtt / switch / lbp / automodellista | not ReX | Core only | none | — | Need their own toast host; the core layer works anywhere ImGui does  |
