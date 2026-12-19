# Dock UI roadmap

## Now

- [x] Extract `src/dock` from 3on3NHL-recomp into this repo (core and ReX layers, CMake
      INTERFACE libraries, style guide).
- [x] Switch 3on3NHL-recomp to the submodule (`thirdparty/dock-ui`, link `dock_ui_rex`,
      delete `src/dock`): done on its `feature/secret-characters` branch, reaches main with it.
- [x] GitHub remote: https://github.com/DockingOnly/dock-ui (public)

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
- [ ] Move the 3on3NHL and nbajam launchers onto `Dock.Wpf` (nbajam done Dec 10 2026; 3on3NHL left)
- [ ] A shared launcher core: build pipeline, toolchain, STFS, updater are ~90% the same in both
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
      `<game>.toml.safe-start`). nbajam's video.pending does this for its own rows and can move
      onto it
- [ ] The same safe start on SDK 0.13 (`dock::rex13::InstallSettingsMenu`), where the SDK holds
      "Next start" values itself: needs a hook before the SDK reads `app.config_file`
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
- [ ] Frame generation in the SDK, so the window's frame gen row has something to report
- [x] Real backdrop blur in launchers (`wpf/Dock.Wpf/DockGlass.cs`)
- [x] Real backdrop blur in game, via an SDK render pass (`patches/rexglue/0031`, D3D12;
      checked in nbajam Dec 11 2026)
- [ ] The same blur in the Vulkan presenter (Linux builds)

## Back-ports

| Game | Engine | In-game | Launcher | Performance overlay | Notes |
|---|---|---|---|---|---|
| 3on3NHL-recomp | ReX | Done (submodule) | Not yet | Waiting for `feature/secret-characters` on GitHub (its `main` predates Dock UI); then `dock/dock_performance.h`, the swap `sub_822D4C00`, and its own F9 counter retired | Origin; on the submodule since its `feature/secret-characters` branch  |
| nbajam-recomp (OFE Plus) | ReX | Done (Dec 10 2026) | Done (Dec 10 2026) | Branch `claude/youthful-curie-36utn6` (Dec 13 2026), on the settings menu branch: F9, Settings > Display row, latency | First game on `dock::App`; unlock toasts stay out while RecompLauncher shows its popup. The game writes `584111EC.list.json` and icons for the launcher's page  |
| blur-recomp | ReX | Not yet | none | — |  |
| nflblitz-recomp | ReX | Not yet | none | — |  |
| nhl legacy recomp | ReX (SDK 0.13) | Done (Dec 18 2026) | Not yet (M6) | F9 via `dock_ui_rex13`, menu row; no latency (no pad-read call in SDK 0.13) | On `dock::rex13::App` (branch `claude/rex13-app`): toasts, the achievements panel (F7, SDK patch 0027), key rows in its own F1 menu, which still keeps its own copy of the menu  |
| mgtt / switch / lbp / automodellista | not ReX | Core only | none | — | Need their own toast host; the core layer works anywhere ImGui does  |
