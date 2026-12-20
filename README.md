# Dock UI

Our own look for recomp overlays and launchers: **liquid glass**. Smoked, see-through panels
with deep rounding, a specular rim, soft floating shadows, Segoe UI type with small tracked
capitals for labels, and motion that eases out. Each game picks its name and accent colour;
everything else is shared.

It started as `src/dock` in 3on3NHL-recomp (Dec 9 2026). New recomps build on it, and older
ones get it back-ported (see [ROADMAP.md](ROADMAP.md)).

## What's in it

| Layer | Path | Needs | Gives you |
|---|---|---|---|
| Core | `include/dock/dock_ui.h`, `dock_settings.h`, `dock_pad.h`, `dock_perf.h`, `dock_debug_window.h`, `dock_toast_stack.h`, `src/core` | ImGui | Theme, fonts, glass card/chip, ring, badges, key caps, controller button prompts that match the pad, easing and spring; the in-game PC settings sheet; the toast cards; the performance overlay (frame counter and window) and the frame timing behind it |
| ReX | `include/dock/dock_app.h`, `dock_toasts.h`, `dock_achievements.h`, `dock_performance.h`, `dock_settings_menu.h`, `dock_input.h`, `src/rex` | ReXGlue SDK | One-step setup (`dock::App`), stacked toasts, achievement unlock toasts, the achievements panel with controller support, the performance overlay on F9, the settings menu on F1 (the SDK's common settings, saved to the game's .toml), prompts that follow the pad pressed last |
| ReX 0.13 | `include/dock/rex13/dock_app.h`, `dock_achievements.h`, `dock_keys.h`, `dock_performance.h`, `dock_settings_menu.h`, `dock_toasts.h`, `dock_pads.h`, `src/rex13` | ReXGlue SDK 0.13 | One-step setup (`dock::rex13::App`), toasts, the achievements panel (F7) and unlock toasts (with NHL Legacy's SDK patch 0027), key rows for the settings sheet, the performance overlay on F9, the settings menu on F1 (NHL Legacy's, on the SDK's settings registry); prompts that follow the pad pressed last |
| WPF | `wpf/Dock.Wpf` (library) | .NET 8 WPF | Launcher glass cards, buttons and type matching the in-game glass, live accent switch, real backdrop blur, the achievements page and toasts |
| Launcher core | `wpf/Dock.Launcher` (library) | .NET 8 (Windows) | Everything a launcher does besides its window: reading the player's copy (STFS packages, disc images, unpacked folders), installing the Build Tools, building the game from the buildkit, updates from GitHub, problem reports, RecompLauncher's `--prepare` and `--play` |

The design language is written down in [docs/STYLE.md](docs/STYLE.md). Every layer follows it.

## Adding it to a game

```powershell
git submodule add https://github.com/DockingOnly/dock-ui.git thirdparty/dock-ui
```

In the game's `CMakeLists.txt`, after `rexglue_setup_target(...)`:

```cmake
add_subdirectory(thirdparty/dock-ui)
target_link_libraries(mygame PRIVATE dock_ui_rex)
dock_ui_copy_fonts(mygame)   # Inter, for builds outside Windows
```

Then derive the game's app from `dock::App` instead of `rex::ReXApp` and pass the theme. That
is the whole setup: fonts, toasts, achievement unlock toasts, the achievements panel (mouse,
keyboard and controller), the performance overlay (F9) and shutdown. The performance overlay
also needs one line in the game's swap hook (see [Performance overlay](#performance-overlay)).

```cpp
#include "dock/dock_app.h"

class MyGameApp : public dock::App {
 public:
  static std::unique_ptr<rex::ui::WindowedApp> Create(rex::ui::WindowedAppContext& ctx) {
    return std::unique_ptr<MyGameApp>(new MyGameApp(ctx));
  }

 private:
  explicit MyGameApp(rex::ui::WindowedAppContext& ctx)
      : dock::App(ctx, "mygame", PPCImageConfig,
                  {.product = "My Game", .accent = ImVec4(1.0f, 0.42f, 0.24f, 1.0f)},
                  {.ready = [] { return mygame::FirstFrameDrawn(); }}) {}
};
```

`dock::App` uses these hooks: `OnPostSetup`, `OnPreLaunchModule`, `OnConfigureFonts`,
`OnShutdown`, `OnFinalizePaths`, `CreateAchievementsOverlay`,
`CreateAchievementNotificationDialog`. If the game
overrides one of them too, it calls `dock::App`'s version first:

```cpp
void OnPostSetup() override {
  dock::App::OnPostSetup();
  // the game's own setup
}
```

`AppOptions` (the last constructor argument) turns the panel or unlock toasts off, holds toasts
until the first frame (`ready`), names a fonts folder the game ships (`font_dir`), and turns on
the settings menu (`settings_menu`, see [Settings menu](#settings-menu)). The game also gets
`ToggleAchievements()`, `ToggleSettings()`, `CyclePerformance()` and `SetPerformance()` (for
menu items), `RunOnUiThread()` and `SetDockTheme()`.

A game that can't change its base class can call the pieces itself (`dock::SetupToasts`,
`dock::ShowAchievement`, `dock::AchievementsPanel`, ...): `src/rex/dock_app.cpp` is the recipe.
Such a game calls `dock::ShutdownAchievementsPanel()` from its `OnShutdown`, so a panel closing
as the game exits doesn't outlive the SDK's drawers.

### Controller

The achievements panel reads every connected pad: LB / RB or the D-pad switch tabs, the sticks
or the D-pad scroll, B or Back closes it, and the footer shows pad buttons once one is used.
While it is open the game gets `XN_SYS_UI` (a system screen is up), as on a console, so most
games ignore the pad meanwhile. A game that still reacts can hide the pad from itself while
`dock::AchievementsPanelOpen()` is true (nbajam-recomp's `nbajam_achievements.cpp` does this).
`dock::App` also keeps controllers readable while the mouse rests on the panel; a game wiring
the pieces itself should do the same (see `App::OnPostSetup`).

**Button prompts** match the controller: Xbox letters, the PlayStation shapes (✕ ○ □ △, L1, R2,
Options), or Nintendo's letters (by place, so the bottom button reads B), drawn as glass caps.
Every Dock UI hint uses them: the settings sheet, the achievements panel, toasts. In text, write
`{pad:A}`, `{pad:LB}`, `{pad:Start}`... (named by place on an Xbox pad, as XInput reads them):

```cpp
dock::ShowNotice({.caption = "Settings", .text = "{F1}  or {pad:Back} + {pad:Start}"});
"Press " + dock::PadButtonName(dock::PadButton::kY) + " again"   // "Press Triangle again"
```

By default (`PadStyle::kAuto`) the style follows **the controller pressed last**, so with an Xbox
and a PlayStation pad both connected the prompts change with the one in use. `dock::App` watches
for it by itself (`<dock/dock_input.h>`: it wraps the SDK's device assignment to learn each pad's
name and USB ids, and looks at each player's state during the game's own controller reads). On
SDK 0.13, `dock::rex13::WatchPads(ui)` and `dock::PollPads()` once a frame do the same: each look
runs on the UI thread and reads the pads through the SDL the SDK loaded, never through the SDK's
`GetState`, which can deadlock there (`<dock/rex13/dock_pads.h>`; Windows for now).

Before any pad is pressed, or once the one pressed last is unplugged, it goes by the connected
controllers, checked at most every 2 s: Sony's give PlayStation, Nintendo's give Nintendo,
anything else Xbox. `RECOMPLAUNCHER_PAD` counts when neither is seen (Steam Input can hide one).
A game with its own prompt setting passes it on with `dock::SetPadStyle`
(`dock::ParsePadStyle("playstation")`), which overrides all of it. A game that sets its own
device assignment after `dock::App`'s setup wraps it, `dock::WatchPadAssignment(...)`, and a game
that replaces `dock::App`'s active callback calls `dock::OnInputRead()` from its own.

### Fonts

Segoe UI on Windows; Inter everywhere else. Dock UI ships Inter (`fonts/`, SIL Open Font
License): add `dock_ui_copy_fonts(mygame)` to the game's CMake and it lands in a `dock-fonts`
folder next to the executable. **Ship that folder with the game's release.** Without it, a
non-Windows build falls back to an installed Noto Sans, Open Sans, Liberation Sans or DejaVu
Sans, then to ImGui's default font. A game can ship its own family instead
(`AppOptions::font_dir` or `dock::SetFontDirectory`); one found there wins over everything,
Segoe UI included. `dock::FontFace()` says which family loaded.

### Frosted glass

With `patches/rexglue/0031-overlay-backdrop-blur.patch` applied to the SDK, the achievements
panel and toasts blur the game behind them, like the launcher's glass; nothing to change in the
game. Without the patch they draw as before. A game's own cards get it from `dock::DrawCard`
too, once `dock::SetBackdrop` has been called that frame (the toasts and panel call it; a game
drawing cards with neither up calls it from its own dialog: see `src/rex/dock_backdrop.h`).

Anything else the game wants to say goes through `dock::ShowNotice({caption, text, seconds})`,
from any thread. Small cards of its own (an FPS counter, a paused banner) are drawn with the
core helpers (`DrawCard`, `DrawLabel`, `DrawCaption`). 3on3NHL-recomp's `src/nhl3on3_app.h` and
`src/nhl3on3_overlay.cpp` are the reference (it predates `dock::App`, so it wires the pieces by
hand).

### Settings sheet

Every game gets the same PC settings menu: one glass sheet, a tab per section (Display,
Graphics, Audio, Controls, ...), a row per setting with its value between arrows, the focused
row's help under the list, and a footer with key hints and Restore defaults. Mouse, keyboard and
controller drive it alike. It is in the core layer, so it works on any SDK: the game only says
what its settings are, in the player's words.

```cpp
#include <dock/dock_settings.h>

std::vector<dock::SettingRow> rows;
rows.push_back({
    .section = "Display",
    .label = "Picture shape",
    .help = "Keep 16:9 adds black bars on wider displays, so nothing is stretched.",
    .choices = {"Keep 16:9", "Fill the screen"},
    .current = [] { return GetLetterbox() ? 0 : 1; },
    .choose = [](int i) { return SetLetterboxAndSave(i == 0); },  // "" or what went wrong
});
rows.push_back({.section = "Diagnostics", .label = "Open the logs folder",
                .help = "The game's logs, for a bug report.",
                .button = "Open", .press = [] { OpenLogs(); }});

dock::SettingsSheet sheet({.restore_defaults = [] { return ResetAndSave(); },
                           .on_close = [] { /* the player closed it; it fades now */ },
                           .key_hints = {{"F4", "Every setting"}}});
sheet.SetRows(std::move(rows));
sheet.Open();

// In the overlay's draw, every frame while it shows:
sheet.SetPad(pad);         // only if the host doesn't give ImGui the controllers
if (!sheet.Draw(io)) {     // false once it has faded out: hide the overlay
}
```

A row can also be:

- `confirm`: for window mode, display, window size and anything else that can leave the screen
  black. After a change the sheet asks "Keep this setting?" and puts the old value back after
  15 s, on B / Esc, or if the sheet closes or goes away first, as Windows does with its display
  settings. While it asks, nothing else can change.
- `next_start`: applies at the next launch. Marked "Next start"; once the value differs from
  the one the game started with it says "Restart to apply", and the subtitle counts the changes
  waiting for a restart. Changing it back clears it. With `SettingsSheetOptions::restart`
  set, such a change also asks "Restart now to apply this change?" in the footer: A / Enter
  restarts, B / Esc (or moving to another row) is Later, and the subtitle stays a "Restart now"
  link while changes wait.
- `locked`: a callback, true while the command line holds the value (shown dimmed as "Set at
  launch").
- `keys` (with no choices): a key row. It shows the keys bound as key caps, and A, Enter or a
  click listens for a new one through `listen` (`begin`, then `poll` every frame until it says
  bound or canceled, then `end`): the host reads the key, so any SDK works. While it listens,
  ImGui holds the keyboard (the host's hotkeys don't fire), B on the controller gives up and the
  footer says what to press. Delete or Backspace calls `listen.clear`. `dock::rex13::KeyRows`
  builds them for SDK 0.13.
`current` returns -1 when the value is none of the choices ("Custom"). Left and right stop at
the ends; A, Enter and a click on the value go round. Sections taller than `visible_rows` (8)
scroll, and the sheet's height follows the section shown.

The sheet scales itself to the window (its height over 1080, at least 0.9), so it suits hosts
that hand ImGui the window's real pixels (ReXGlue SDK 0.13) as well as the ReX layer's. Its
text uses `dock::SetScale`, which a game can also use for its own cards (`dock::ScaleScope`).
For tests, `sheet.Send(dock::SheetInput::kDown)` presses a key as a controller would.

NHL Legacy's F1 menu (`src/nhllegacy_menu.cpp` in nhl-legacy-recomp) is where it started; its
rows map SDK 0.13 settings (`rex::SettingsRegistry`) to choices, a choice setting one or more
settings at once.

### Settings menu

A ReX game on `dock::App` gets NHL Legacy's settings menu with one option:

```cpp
dock::App(ctx, "mygame", PPCImageConfig, theme, {.settings_menu = true})
```

F1 (`bind_settings_menu`), or Back and Start held together for a second on a controller, opens
the settings sheet with the SDK's common settings. They are NHL Legacy's rows (`nhllegacy_menu.cpp`)
wherever this SDK has the setting, in the same words and sections:

| Section | Rows |
|---|---|
| Display | Window mode (asks to be kept), Display (with more than one), VSync, Picture shape, Upscaling, Performance overlay |
| Graphics | Render resolution (720p, 1440p, 2160p), Anti-aliasing (FXAA), Multisampling, Texture filtering |
| Performance | Graphics readback, Prepare shaders in the background |
| Audio | Mute |
| Controls | Keyboard as a controller, Mouse as the right stick, Mouse sensitivity |
| Diagnostics | Open the logs folder, Share logs (when `Share Logs.cmd` is beside the game) |
| Exit | Exit game (pressed twice) |

Each change is saved to the game's settings file (`<game>.toml` beside the executable) at once.
Only the setting's own line is written; the rest of the file stays as it was. A setting the SDK
reads only at launch (Display, Upscaling, Render resolution, Multisampling, FXAA) is marked
"Next start": the choice is saved and the running value stays until the game restarts.
The sheet offers to restart now (`App::RestartGame` on Windows: the same command line, the new run
waiting for this one to end).

"Next start" changes get a safe start (`<dock/dock_config_file.h>`). Before one is saved, the
menu notes the line it replaces in `<game>.toml.safe-start`. The next launch marks the note
tried before the SDK reads the settings file. Once that launch reaches `AppOptions::ready`
(without `ready`, once the game module is about to launch), the note is dropped. A launch that
finds the note already marked tried follows one that never got going: it crashed, hung or was
closed first. That launch writes the noted lines back before the SDK reads them, and a toast
says so. A game that moves its settings file in `OnConfigurePaths` sets `paths.config_path`
before it calls `dock::App`'s version.

A setting given on the command line or by the environment shows as
"Set at launch". Restore defaults takes each row's lines out of the file. A row whose setting
this SDK doesn't have is left out. The footer points to the SDK's own window (F4) for every other
setting.

Where it differs from NHL Legacy, the SDK is why: there are no Volume, dead zone, vibration or
background rows because SDK 0.10 has no such settings. There is no Window size row because this
SDK also gives `window_width` and `window_height` to the game as its video mode. The game's own
rows (NHL Legacy's frame rate, refresh rate and so on) stay in the game.

A game adds its own rows the same way NHL Legacy writes them: a choice sets one or more
settings, and can run a step after. Rows of any other kind come from `rows`:

```cpp
{.settings_menu = true,
 .settings = {
     .settings = {{.section = "Game", .label = "Intro",
                   .help = "Skip goes straight to the title screen.",
                   .choices = {{"Play", {{"skip_intro", "false"}}},
                               {"Skip", {{"skip_intro", "true"}}}}}},
 }}
```

`next_start`, `confirm` and `restart_if` work as in NHL Legacy's rows. To put the game's sections
first, set `sdk_settings = false` and list `dock::SdkSettings()` in `settings` where they belong.
While the menu shows, the game is told a system screen is up (`XN_SYS_UI`), as with the
achievements panel. A game that wires Dock UI by hand calls `dock::SetupSettingsMenu` and
`dock::ShutdownSettingsMenu` (`<dock/dock_settings_menu.h>`). The menu is off by default, so a game
with its own menu on F1 keeps it.

The rows are `dock::SdkSetting`s (`<dock/dock_settings.h>`), each choice a `dock::SdkChoice`:
the same types on both SDKs, so a game's rows move between them unchanged where the setting
names match.

**SDK 0.13 games** (`rex::app::TitleApp`, like NHL Legacy) link `dock_ui_rex13` and install the
same menu on the SDK's settings registry:

```cpp
#include <dock/rex13/dock_settings_menu.h>

dock::rex13::InstallSettingsMenu(ui, &input, {
    .settings = MyGameRows(),                  // dock::SdkSetting, as above
    .key_rows = dock::rex13::KeyRowsOptions{.overlay_keys = {...}},  // a Keys tab after Controls
    .unbind_sdk_settings = true,               // F4's list of every setting off for players
    .rows = [] { return MyButtonRows(); },     // any dock::SettingRow, its own tabs
    .on_pad = [](dock::PadStyle s) { ... },    // default: dock::SetPadStyle
    .before_leaving = [] { RestoreRefreshRate(); },
});
// at shutdown, before the UI system goes: dock::rex13::UninstallSettingsMenu();
```

A game's row with the section and label of one of the SDK rows replaces it (its own words, or a
choice with a `then`); its other rows join their section at the end, or right after the row
their `after` names. Diagnostics is always the last settings tab; Achievements (with
`dock::rex13::InstallAchievements`) and Exit follow it.

It is NHL Legacy's menu with NHL's own rows left to NHL: the overlay `game_settings` on F1
(`ui.bind.game_settings`), Back and Start held for a second, the controller read through SDL (or
XInput) and never through the SDK, the cursor hidden while the controller is in use, changes saved
to `app.config_file` at once, "Next start" for settings the SDK holds until a restart, Restart now
through `rex::app::RequestRestart`, and the Exit tab. Its rows are NHL Legacy's SDK rows: Window
mode, Display (named, the main one first), Window size (16:9, 16:10 and ultrawide sizes that fit),
Picture shape, Performance overlay (with `dock::rex13::InstallPerformanceOverlay`), Render
resolution, Anti-aliasing, Sharpening and upscaling, Texture filtering, Graphics readback, Prepare
shaders, Volume, Output device, Mute, Mute in the background, Vibration, both stick dead zones,
Controller in the background, Keyboard as a controller, Mouse as the right stick. Sharpening and
Output device need NHL Legacy's SDK patches 0025 and 0024; without them the rows are left out.
A toast says when a controller is plugged in or goes (`pad_toasts`), when the menu closes with
changes waiting for a restart, and when a save fails. `script` runs NHL's `menu_script` test steps.
`dock::rex13::SaveSettings()`, `ExitGame()`, `RestartGame()` and `PadInUse()` are there for the
game's own rows.

### Toasts on SDK 0.13

`dock::rex13::InstallToasts(ui)` once the UI system exists, then
`dock::rex13::ShowNotice({caption, text, seconds})` from any thread: the same cards as on SDK
0.10 (both draw `dock::ToastStack`, `<dock/dock_toast_stack.h>`). `ToastOptions::ready` holds
them until the game's first frame, `enabled` keeps them out of test runs.

### dock::rex13::App, achievements and key rows on SDK 0.13

An SDK 0.13 game derives its app from `dock::rex13::App` (`<dock/rex13/dock_app.h>`) instead of
`rex::app::TitleApp`, with its theme and `AppOptions` (ready, toasts_enabled, achievements,
performance). It calls `App`'s hooks where it would call `TitleApp`'s. That gives it the theme and
fonts, toasts, and the achievements panel on F7 with unlock toasts in place of the SDK's
(`dock::rex13::InstallAchievements` and friends, `<dock/rex13/dock_achievements.h>`): the list
and unlocks from the title's achievement manager, icons from its XDBF, the controller read
through SDL or XInput (never the SDK), XN_SYS_UI while the panel is open, and
`<user_root>/achievements/<title id>.list.json` with `icons/` for the launcher's achievements
page. Replacing the SDK's list and toast needs NHL Legacy's SDK patch 0027
(`patches/rexglue-sdk-0.13/0027-title-achievements-ui.patch` in nhl-legacy-recomp); without it the
SDK keeps its own and the log says so. `ShowAchievements(true)` opens the panel from a menu row.

Key rows ("press a key") go in any settings sheet: `dock::rex13::KeyRows(input, {...})`
(`<dock/rex13/dock_keys.h>`) gives a row per menu key (`ui.bind.<overlay>`) and per controller
button of the keyboard-as-controller mode (`hid.keybind_*`). Enter or A listens, Escape or B
gives up, Delete unbinds; a key another row had moves to the new row. `KeyRowSettings` lists their
settings for Restore defaults.

### Performance overlay

One key (`bind_performance`, F9) cycles it: a frame counter, then the performance window, then
the window with its details open, then off. They sit in the top-left corner by default, at a
scale that grows with the square root of the screen height (0.85 at 1080p, 1.2 at 2160p), so
they stay a small corner of a large display.

**Frame counter**: a small glass capsule to play with: the frame rate, the frame time and, with
frame generation on, the rate on screen ("FG 120"). It turns gold when the game runs more than
10% under its target, and says Paused when no frames come.

**Performance window**: a compact glass card for checking how a game runs. It shows:

- the frame rate and frame time on one line;
- a short graph of the last 240 frame times, with a guide at the target. Bars turn gold as
  frames run late, and frames that miss are fully gold;
- the frame timing: the frame time range, the 1% low and pacing against the target (on time
  within 2 ms, and the share missed, 1.5 frames or more, or late);
- with frame generation on, its name, multiplier and the rate on screen;
- a Details row, like a drop-down's head. The key's next press drops the details open below:
  jitter (the standard deviation of frame times), the early and late shares, input latency
  (measured from the first input read after a frame starts to that frame's swap, or to its
  present where the host reports presents), the rate on screen, and the game's own lines
  (`extra_rows`, such as GPU time).

The figures change four times a second so they can be read; the graph moves every frame. When
no frame has come for half a second it says Paused and dims the rate. The window never takes
the mouse or the keyboard.

`dock::App` gives it to every ReX game, and counts the game's input reads for it. The
`performance_overlay` setting picks what shows at launch (0 off, 1 the counter, 2 the window,
3 the window with its details);
F9 changes it too, so the game's config keeps the last choice whenever the config is saved. The game adds one line where it hands each frame to the GPU (its D3D swap hook,
the function that calls VdSwap), and can say its target:

```cpp
dock::perf::FrameSwapped();
dock::perf::SetTargetFps(1000.0 / FramePeriodMs());  // when it changes; optional
```

A game that wires the pieces by hand calls `dock::SetupPerformanceOverlay` from `OnPostSetup` and
`dock::ShutdownPerformanceOverlay` from `OnShutdown` (`<dock/dock_performance.h>`), and
`dock::perf::InputRead()` from its input system's active callback if it sets one.

`AppOptions::performance` picks the corner, the history and lines of the game's own (resolution,
say: `extra_rows`); `performance_window = false` turns it off. The SDK's F3 overlay shows the same
frame rate unless the game gives it its own (`SetGuestFrameStats`).

**SDK 0.13 games** (`rex::app::TitleApp`, like NHL Legacy) link `dock_ui_rex13` and install it
on their UI system, which then owns the key as the overlay setting `ui.bind.performance`:

```cpp
#include <dock/rex13/dock_performance.h>

dock::rex13::InstallPerformanceOverlay(ui, {
    .window = {.extra_rows = [](auto& rows) { /* the game's own lines */ }},
    .initial = static_cast<dock::DebugMode>(settings.performance_overlay.Get()),
    .on_change = [](dock::DebugMode mode) { /* keep it in the game's setting */ },
});
// a menu row: ui.PostTask([mode] { dock::rex13::SetPerformanceOverlay(mode); });
// at shutdown, before the UI system goes: dock::rex13::UninstallPerformanceOverlay();
```

The game keeps the setting itself (SDK 0.13 settings belong to the game), and adds
`dock::perf::FrameSwapped()` to its swap hook as above. SDK 0.13 has no call when the game reads
its pads, so latency shows only if the game calls `dock::perf::InputRead()` from a pad-read hook
of its own. With the overlay blur patch (`REX_UI_HAS_BACKDROP_BLUR`) the glass is frosted.

**Frame generation.** No ReXGlue SDK has it yet (up to 0.14), so the row stays hidden until a
host reports it: `dock::perf::SetFrameGen({.active = true, .name = "FSR 3", .multiplier = 2})`.
A host with its own present hook can also call `dock::perf::FramePresented()` for every frame it
shows, generated ones included; the window then shows the measured rate on screen, and latency
runs to the present. Frame generation outside the game (a driver's, or Lossless Scaling) can't
be seen from inside it.

**Other hosts.** `dock_perf.h` and `dock_debug_window.h` are core: any ImGui host feeds
`dock::perf` the same way and draws a `dock::DebugWindow` from its overlay (`Cycle()` on its key,
`SetMode()` to pick one; `if (!overlay.Draw(io)) { /* hidden and faded out */ }`), calling `dock::perf::InputRead()` where it reads
input.

## Adding it to a launcher

`wpf/Dock.Wpf` is a WPF library (.NET 8) both launchers reference. Add it to the launcher's
`.csproj`:

```xml
<ProjectReference Include="..\thirdparty\dock-ui\wpf\Dock.Wpf\Dock.Wpf.csproj" />
```

Merge the styles in `App.xaml`, then set the game's colour from code. Call `SetAccent` again
whenever the game being built or launched changes; everything accent-coloured fades to it:

```xml
<Application xmlns:dock="clr-namespace:DockUi;assembly=Dock.Wpf" ...>
  <Application.Resources>
    <ResourceDictionary>
      <ResourceDictionary.MergedDictionaries>
        <dock:DockResources/>
      </ResourceDictionary.MergedDictionaries>
    </ResourceDictionary>
  </Application.Resources>
</Application>
```

```csharp
DockUi.DockTheme.SetAccent(Color.FromRgb(0xFF, 0x6B, 0x3D));
```

`SetAccent` also leaves the colour in `dock-theme.ini` in the launcher's folder (set
`DockTheme.GameFolder` if the game lives elsewhere, or null to keep it to the launcher). The
game's `dock::SetTheme` reads it, so the in-game panels, settings sheet included, take the
launcher's accent; `Theme::follow_launcher = false` keeps the game's own.

Launcher XAML must refer to the accent brushes (`Dock.Accent`, `Dock.AccentText`,
`Dock.AccentGlass`, `Dock.AccentGlow`, `Dock.OnAccent`) with `DynamicResource`, or it won't
follow the change.

What the library gives a launcher:

| Piece | Use |
|---|---|
| `Dock.Card`, `Dock.TintedCard` | Glass cards (`ContentControl` styles) |
| `Dock.Button`, `Dock.AccentButton`, `Dock.LinkButton` | Glass capsule, accent glass (Play), text button |
| `Dock.Chip`, `Dock.ProgressBar`, `Dock.ScrollViewer` | Glass chip, slim progress bar, slim scroll bars |
| `Dock.Body`, `Dock.Title`, `Dock.Display`, `Dock.Caption`, `Dock.AccentCaption` | Type |
| `Glass.Backdrop` | Real frosted glass: cards blur the art behind them |
| `AchievementsView` + `AchievementStore` | The achievements page, read from the runtime's files |
| `DockToastHost` + `DockToasts.Show` | Toasts, from any thread |
| `ProgressRing`, `Capsule.Radius`, `UpperCase` | Building blocks |

**Frosted glass.** Mark the background layer once on the window's root; every card picks it up:

```xml
<Grid dock:Glass.Backdrop="{Binding ElementName=Art}">
  <Image x:Name="Art" Source="..."/>
  <ContentControl Style="{StaticResource Dock.Card}"> ... </ContentControl>
</Grid>
```

The backdrop must be a sibling layer behind the cards, never an element that contains them.
Cards with no backdrop fall back to the denser in-game glass.

**Achievements.** The ReX runtime keeps a game's list and unlocks in
`<user data>\achievements` (`<title id>.list.json`, `icons\`, `<title id>.toml`):

```xml
<dock:AchievementsView x:Name="Achievements" Product="My Game Arcade" CloseRequested="Back"/>
```

```csharp
Achievements.Summary = AchievementStore.Load(achievementsDir, "58410975");  // null until played once
```

It works with the mouse and keys (Esc back, arrows switch tabs); call `Replay()` when showing it
again to replay the opening.

**Toasts.** Put `<dock:DockToastHost/>` last in the window's root grid, then
`DockToasts.Show("BUILD COMPLETE", "Recompiled 41,208 functions")` from anywhere
(`reward: true` and an `icon` for unlocks).

**Previews.** To see a change without building a launcher, render a scene to a PNG. The
achievements scene can use a real achievements folder:

```powershell
dotnet run --project tools/wpf-preview -- tools\wpf-preview\preview.xaml preview.png "#FF6B3D"
```

```powershell
dotnet run --project tools/wpf-preview -- tools\wpf-preview\preview-achievements.xaml ach.png "#4DB8FF" "$env:USERPROFILE\Documents\nhl3on3\achievements" 58410975
```

## The launcher core

`wpf/Dock.Launcher` is what the 3on3NHL and nbajam launchers had in two copies: about 2,300
lines that were the same but for names. It has no window of its own; a launcher draws its window
(with `Dock.Wpf`) and calls the core for the work. Add it next to `Dock.Wpf`:

```xml
<ProjectReference Include="..\thirdparty\dock-ui\wpf\Dock.Launcher\Dock.Launcher.csproj" />
```

The game describes itself once, first thing in `App.OnStartup`, before anything else in the
core runs (`global using DockUi.Launcher;` saves the `using` in every file):

```csharp
GameProfile.Use(new GameProfile
{
    Id = "nbajam",                       // nbajam.exe, nbajam.toml, nbajam_codegen, Documents\nbajam ...
    Title = "NBA JAM: On Fire Edition",  // in the player's messages
    TitleId = 0x584111EC,
    KnownXexSha256 = "2f7de149...",
});
if (LauncherCli.Handles(e.Args)) { Shutdown(LauncherCli.Run(e.Args)); return; }
```

Everything else follows from `Id`: the exe, settings and build-info files next to the launcher,
the `<Id>_manifest.toml` and `<Id>_codegen` target in the buildkit's source, the build tree in
`%LOCALAPPDATA%\<Id>\build` (or RecompLauncher's `{data}\cache\build`), the game's process, its
`<Id>_*.log` files, and `<ID>_BUILDKIT` for a developer's buildkit. The launcher's name and
version come from its own assembly, and the GitHub repository from its `Repo` assembly metadata
(or `Repo` in the profile).

| Piece | Use |
|---|---|
| `GameSource`, `StfsPackage`, `XdvdfsImage` | The player's copy: a package (found a few folders down), a disc image (`.iso`: a full dump of any Xbox or Xbox 360 disc layout, or a trimmed one), an unpacked folder, or the copy unpacked earlier; checks the title ID and hashes `default.xex`. Unpacking a disc leaves out the console's `$SystemUpdate`, as extract-xiso does |
| `ToolchainLocator`, `Toolchain` | Finds a Visual Studio with MSVC, Clang 20+, CMake, Ninja and a Windows SDK; installs or completes Build Tools 2026 (signed bootstrapper, passive); the x64 developer environment |
| `BuildPipeline`, `IBuildReporter`, `BuildPipeline.StageTitles` | Unpack, tools, prepare, recompile, compile, install; resumes a stopped build; fewer jobs after running out of memory |
| `Project`, `Updater` | The newest GitHub release (twice a day at most, never under RecompLauncher); downloading, checking and swapping it in, undone if a file is in use |
| `ProblemReport` | One zip with the logs, the newest crash dump, the settings and a system summary |
| `LauncherCli`, `GameJob` | `--prepare` and `--play` for RecompLauncher; `--play` ties the game to the launcher |
| `AppPaths`, `GameConfig`, `KitInfo`, `BuildInfo`, `LauncherSettings`, `ProcessRunner` | Paths, single-key edits of the game's .toml, the JSON files, running tools |

What a game does differently goes in the profile:

| Profile setting | For |
|---|---|
| `PlayerOwned` | Top-level files and folders an update never replaces, on top of the usual ones (nbajam's `mods`, NHL's `video.pending`) |
| `UpdateEntry` | Handling one of a release's top-level entries itself. NHL moves the player's `roster\headshots-user` into the new `roster` with `swap.Move` (undone with the rest if the update fails); nbajam refreshes `mods\README.txt` with `swap.AfterSwap` and returns true to leave `mods` alone. `UndoIncompleteHint` tells the player where such files are if an undo stops halfway |
| `AfterInstall` | The game's own files at the end of a build (nbajam's patch notes and `mods` folder) |
| `OnDisc` | The game came on a disc: messages ask for the disc image first, and a folder is searched for one before packages (NHL) |
| `DiscImageSetting` | The game reads its files straight from a disc image: the key in its .toml that names them, dotted when it is a table's (NHL's `title.game_root`). A disc image isn't unpacked then: the build takes `default.xex` out of it, the install points the game at the image where it is, and `--play` says so if it has moved. `GameSource.Installed()` is the copy in use either way |
| `InstallExtra` | What the build makes besides the exe and its DLLs that goes next to the launcher too, files or folders (NHL's `dock-fonts` and save import tool) |
| `ReportFiles`, `CrashDumpPattern` | More files in a problem report; the game's crash dump names |
| `ReleaseZipSuffix`, `UserAgent`, `EnvPrefix`, `LauncherName`, `Repo` | When the defaults don't fit |
| `LauncherCli.AddCommand` | Commands of the game's own (nbajam's `--add-mod`) |

Paths of the game's own (its user data folder, mods, roster) stay in the launcher, in a class of
its own name: the core's `AppPaths` would hide one called `AppPaths`.

## Keeping every game current

Every recomp builds with Dock UI's current `main`. `tools/sync-games.ps1` moves each game's
`thirdparty/dock-ui` checkout to it (a game is any folder next to this repo with that
checkout, so a new recomp joins by adding the submodule); `-Commit` also commits the pointer
in each game, on its current branch, and nothing else. Turn on the hook once per clone and it
runs after every commit on `main`, so the games build with the change straight away:

```powershell
git config core.hooksPath tools/hooks
```

The hook only moves checkouts; commit the pointer in a game (or run `-Commit`) once it builds.

## Tests

`tests/dock_tests.cpp` checks the core's logic without a game or a window: the settings sheet
(stepping and its ends, "Keep this setting?" going back after 15 s, Restart now and `restart_if`,
Restore defaults, the controller), the toast stack (waiting for the first frame, three at a time)
and the settings-file writer (`dock::WriteTomlLine`). Built on its own, Dock UI builds them;
inside a game they stay off (`DOCK_UI_TESTS`).

```powershell
cmake -S . -B out/tests -DDOCK_UI_IMGUI_DIR=E:/Dev/rexglue-sdk/thirdparty/imgui
cmake --build out/tests
ctest --test-dir out/tests --output-on-failure
```

Without `DOCK_UI_IMGUI_DIR`, ImGui 1.92.5 is fetched from GitHub. Time in the tests moves by the
frames they draw, so the 15 s waits take no real time; the whole run takes about two seconds.

GitHub runs them on every push and pull request (`.github/workflows/build.yml`): on Linux with
GCC and clang and on Windows with MSVC, Dock UI's own files built with warnings as errors, and it
builds the launcher libraries and runs the launcher core's tests too. The ReX layers aren't in it: they need a ReXGlue SDK built with
the games' patches, so building a game is still their check.

`wpf/Dock.Launcher.Tests` checks the launcher core: the .toml edits, release tags and
downloads, the compiler job count, the title ID check, an update's swap (the player's files
kept, a game's hook moving files along, and everything put back when a file is in use), and disc
images (small ones the tests write: every partition place, a large folder, unpacking, and eight
kinds of damage):

```powershell
dotnet test wpf/Dock.Launcher.Tests
```

## Known limits

- In game, real blur needs the SDK patch in `patches/rexglue` (D3D12 only for now). Without it,
  and on Vulkan, the glass is smoked but doesn't blur what is behind it.
- The ReX layer follows the ReXGlue SDK's `AchievementStore`, `ImGuiDialog` and icon cache
  APIs. An SDK update that changes them breaks the ReX layer, not the core.

## Third-party

- `fonts/Inter-*.ttf`: [Inter](https://github.com/rsms/inter) 4.1 by The Inter Project Authors,
  under the SIL Open Font License 1.1 (`fonts/OFL.txt`, which ships alongside the fonts).

## License

[PolyForm Strict 1.0.0](https://polyformproject.org/licenses/strict/1.0.0) (full terms in [LICENSE](LICENSE)): you may read and use it for
noncommercial purposes, but not change it, build on it or redistribute it.
Using it in your own game or launcher needs permission first. Third-party material keeps its own
license.

Versions up to commit `8592f66` were released under the MIT License and stay available under it.
