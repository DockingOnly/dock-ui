# Dock UI roadmap

## Now

- [x] Extract `src/dock` from 3on3NHL-recomp into this repo (core and ReX layers, CMake
      INTERFACE libraries, style guide).
- [ ] Switch 3on3NHL-recomp to the submodule (`thirdparty/dock-ui`, link `dock_ui_rex`,
      delete `src/dock`). Wait until its current feature branch is committed.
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
- [ ] Move NHL Legacy's F1 menu onto `dock::SettingsSheet` (its rows stay in the game)
- [ ] Settings rows for the ReX layer's SDK: a `dock::App` option that opens the sheet with the
      SDK's common video/audio/controller settings, so a game gets a menu with no code
- [ ] Key rebinding rows (press a key to bind) in the sheet
- [x] Real backdrop blur in launchers (`wpf/Dock.Wpf/DockGlass.cs`)
- [x] Real backdrop blur in game, via an SDK render pass (`patches/rexglue/0031`, D3D12;
      checked in nbajam Dec 11 2026)
- [ ] The same blur in the Vulkan presenter (Linux builds)

## Back-ports

| Game | Engine | In-game | Launcher | Notes |
|---|---|---|---|---|
| 3on3NHL-recomp | ReX | Done (in-tree) | Not yet | Origin; move to submodule |
| nbajam-recomp (OFE Plus) | ReX | Done (Dec 10 2026) | Done (Dec 10 2026) | First game on `dock::App`; unlock toasts stay out while RecompLauncher shows its popup. The game writes `584111EC.list.json` and icons for the launcher's page |
| blur-recomp | ReX | Not yet | none | |
| nflblitz-recomp | ReX | Not yet | none | |
| nhl legacy recomp | ReX (SDK 0.13) | Core only | none | Its F1 settings menu became `dock::SettingsSheet`; the ReX layer needs porting to SDK 0.13 for toasts and achievements |
| mgtt / switch / lbp / automodellista | not ReX | Core only | none | Need their own toast host; the core layer works anywhere ImGui does |
