# Dock UI roadmap

## Now

- [x] Extract `src/dock` from 3on3NHL-recomp into this repo (core and ReX layers, CMake
      INTERFACE libraries, style guide).
- [ ] Switch 3on3NHL-recomp to the submodule (`thirdparty/dock-ui`, link `dock_ui_rex`,
      delete `src/dock`). Wait until its current feature branch is committed.
- [ ] Give this repo a GitHub remote so the games' submodules can point at it.

## Components

- [x] Toasts (notice, reward, achievement unlock)
- [x] Achievements panel (F7)
- [x] Status and paused cards (drawn by the game with core helpers)
- [x] One-step setup for ReX games (`dock::App`)
- [x] Controller support in the achievements panel
- [x] Fonts beyond Windows (open families found on the system or shipped by the game)
- [x] Bundle an open font (Inter 4.1, OFL) so Linux builds look the same without installed fonts
- [ ] Launcher theme: grow `wpf/DockTheme.xaml` into a full style set (buttons, lists, the
      achievements list, toasts), then into a shared `Dock.Wpf` library both launchers reference
- [ ] Achievements list in the launcher, styled like the in-game panel
- [ ] A shared settings/menu sheet (video, controls) so games stop drawing their own
- [x] Real backdrop blur in launchers (`wpf/DockGlass.cs`)
- [ ] Real backdrop blur in game, via an SDK render pass

## Back-ports

| Game | Engine | In-game | Launcher | Notes |
|---|---|---|---|---|
| 3on3NHL-recomp | ReX | Done (in-tree) | Not yet | Origin; move to submodule |
| nbajam-recomp (OFE Plus) | ReX | Not yet | Not yet | Has its own achievements overlay (`nbajam_recomp_achievements`) to replace |
| blur-recomp | ReX | Not yet | none | |
| nflblitz-recomp | ReX | Not yet | none | |
| nhl legacy recomp | ReX | Not yet | none | |
| mgtt / switch / lbp / automodellista | not ReX | Core only | none | Need their own toast host; the core layer works anywhere ImGui does |
