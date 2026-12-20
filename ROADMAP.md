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
- [x] A shared launcher core (`wpf/Dock.Launcher`, `GameProfile`; Dec 20 2026): STFS, the
      player's copy, Build Tools, build pipeline, updates, problem reports and RecompLauncher's
      `--prepare` / `--play`, with tests (`wpf/Dock.Launcher.Tests`). Taken from nbajam's copies
      (the newer toolchain checks) and NHL's updater (an undo that stops halfway keeps everything)
- [ ] Move the 3on3NHL and nbajam launchers onto `Dock.Launcher`: each keeps its window, its own
      paths and a profile (nbajam about 2,350 lines fewer, NHL about 2,050). Both were built and
      their `--prepare` checked on the core outside the games; not done from Dock UI, since both
      games have work in progress in their trees. NHL picks up nbajam's newer toolchain checks,
      the build tree under RecompLauncher's data folder and `--play` closing with the launcher
- [x] A shared settings sheet (`dock::SettingsSheet`, core layer, any SDK), lifted from NHL
      Legacy's F1 menu (Dec 12 2026). Games describe rows; the sheet draws and drives them
- [x] Move NHL Legacy's F1 menu onto `dock::SettingsSheet` (its rows stay in the game; Dec 12 2026)
- [x] No banding: every soft gradient blends per vertex instead of stacked layers (Dec 12 2026)
- [x] In-game panels take the launcher's accent (`dock-theme.ini`, `dock::LauncherAccent`)
- [x] Every game on Dock UI's current main (`tools/sync-games.ps1`, post-commit hook)
- [x] NHL Legacy's settings menu for the ReX layer's SDK: `AppOptions::settings_menu` opens it on
      F1 or Back + Start, with the SDK's common settings in NHL Legacy's rows and words, saved to
      the game's .toml, and a restart for "Next start" changes (`dock_settings_menu.h`; Dec 18 2026)
- [ ] A safe start for the menu's "Next start" video rows: put them back after a launch that
      never reaches `AppOptions::ready` (nbajam's video.pending does this for its own rows)
- [ ] Key rebinding rows (press a key to bind) in the sheet
- [x] Controller prompts that match the pad (`dock_pad.h`, `{pad:A}`): Xbox, PlayStation and
      Nintendo glyphs across the sheet, the achievements panel and toasts (Dec 13 2026)
- [ ] Report the controller used last from the SDK's SDL driver (`dock::ReportPad`), so a PC
      with two kinds connected shows the one in the player's hands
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
- [ ] NHL Legacy on `dock::rex13::InstallSettingsMenu`: `nhllegacy_menu.cpp` keeps only its own
      rows (frame rate, refresh rate, button prompts, check volume) and drops its copy of the menu.
      Not done from Dock UI: it is NHL Legacy's change to make and test in the game
- [ ] Achievement unlock toasts and the achievements panel on SDK 0.13. Needs an SDK patch: the
      SDK's own unlock toast is always created (`UISystem::AttachTitle`), the `achievements`
      overlay name is the SDK's, and achievement icons are decoded only inside it
      (`IAchievementRegistry` is implemented by the private `TitleContext`). The patch would let a
      title turn the SDK's toast off and hand over the icon bytes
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
| nhl legacy recomp | ReX (SDK 0.13) | Core only | none | Branch `claude/youthful-curie-36utn6` (Dec 13 2026): F9 via `dock_ui_rex13`, menu row; no latency (no pad-read call in SDK 0.13) | Its F1 settings menu runs on `dock::SettingsSheet` (which it gave Dock UI). Dock UI now has that menu and toasts for SDK 0.13 (`dock::rex13`, Dec 18 2026); moving the game onto them is still open. Achievements need an SDK patch  |
| mgtt / switch / lbp / automodellista | not ReX | Core only | none | — | Need their own toast host; the core layer works anywhere ImGui does  |
