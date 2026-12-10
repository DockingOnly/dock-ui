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
| Core | `include/dock/dock_ui.h`, `src/core` | ImGui | Theme, fonts, glass card/chip, ring, badges, key caps, easing and spring |
| ReX | `include/dock/dock_toasts.h`, `dock_achievements.h`, `src/rex` | ReXGlue SDK | Stacked toasts, achievement unlock toasts, the F7 achievements panel |
| WPF | `wpf/DockTheme.xaml`, `wpf/DockTheme.cs`, `wpf/DockGlass.cs` | .NET WPF | Launcher glass cards, buttons and type matching the in-game glass, with a live accent switch and real backdrop blur |

The design language is written down in [docs/STYLE.md](docs/STYLE.md). Every layer follows it.

## Adding it to a game

```powershell
git submodule add <dock-ui remote or path> thirdparty/dock-ui
```

In the game's `CMakeLists.txt`, after `rexglue_setup_target(...)`:

```cmake
add_subdirectory(thirdparty/dock-ui)
target_link_libraries(mygame PRIVATE dock_ui_rex)
```

In the game's `ReXApp` subclass:

```cpp
#include "dock/dock_achievements.h"
#include "dock/dock_toasts.h"
#include "dock/dock_ui.h"

// Fonts and theme. Runs again when the UI scale changes (the atlas is rebuilt).
void OnConfigureFonts(ImFontAtlas* atlas) override {
  dock::SetTheme({.product = "My Game", .accent = ImVec4(0.36f, 0.80f, 1.0f, 1.0f)});
  dock::AddFonts(atlas);
}

// Toasts, once the drawers and the runtime exist. The last argument holds toasts back until
// the game has drawn its first frame (pass nullptr to show them at once).
void OnPostSetup() override {
  dock::SetupToasts(
      imgui_drawer(), immediate_drawer(), runtime(),
      [this](std::function<void()> work) { app_context().CallInUIThreadDeferred(std::move(work)); },
      [] { return mygame::FirstFrameDrawn(); });
}

// Unlock toasts. The runtime has loaded the title's achievements by now.
void OnPreLaunchModule() override {
  achievements().RegisterNotificationCallback(
      [](const rex::system::AchievementEvent& e) { dock::ShowAchievement(e.achievement); });
}

// The achievements panel (the SDK toggles it with its bind_achievements key, F7 by default).
std::unique_ptr<rex::ui::ImGuiDialog> CreateAchievementsOverlay() override {
  if (!runtime() || !runtime()->kernel_state() || !imgui_drawer() || !immediate_drawer()) {
    return nullptr;
  }
  return std::make_unique<dock::AchievementsPanel>(
      imgui_drawer(), immediate_drawer(), runtime(), &achievements(),
      [this] { /* close the overlay, e.g. by toggling it */ },
      rex::cvar::GetFlagByName("bind_achievements"));
}

// No SDK toast dialog: dock::ShowAchievement draws unlocks, and the SDK's dialog would keep
// the UI layer drawn all game long.
std::unique_ptr<rex::ui::AchievementNotificationDialog> CreateAchievementNotificationDialog()
    override {
  return nullptr;
}

void OnShutdown() override { dock::ShutdownToasts(); }
```

Anything else the game wants to say goes through `dock::ShowNotice({caption, text, seconds})`,
from any thread. Small cards of its own (an FPS counter, a paused banner) are drawn with the
core helpers (`DrawCard`, `DrawLabel`, `DrawCaption`). 3on3NHL-recomp's `src/nhl3on3_app.h` and
`src/nhl3on3_overlay.cpp` are the reference.

For a launcher, add `wpf/DockTheme.xaml` and `wpf/DockTheme.cs` to the project, merge the XAML
into `App.xaml`, and set the game's colour from code. Call it again whenever the game being
built or launched changes; everything accent-coloured fades to the new colour:

```csharp
DockUi.DockTheme.SetAccent(Color.FromRgb(0xFF, 0x6B, 0x3D));
```

Launcher XAML must refer to the accent brushes (`Dock.Accent`, `Dock.AccentText`,
`Dock.AccentGlass`, `Dock.AccentGlow`, `Dock.OnAccent`) with `DynamicResource`, or it won't
follow the change.

Launcher cards blur what is behind them (real frosted glass, which the in-game overlay can't do
yet). Mark the background layer once on the window's root; every card picks it up:

```xml
<Grid dock:Glass.Backdrop="{Binding ElementName=Art}">   <!-- xmlns:dock="clr-namespace:DockUi" -->
  <Image x:Name="Art" Source="..."/>
  <ContentControl Style="{StaticResource Dock.Card}"> ... </ContentControl>
</Grid>
```

The backdrop must be a sibling layer behind the cards, never an element that contains them.
Cards with no backdrop fall back to the denser in-game glass. To see a style change without
building a launcher, render `tools/wpf-preview/preview.xaml` to a PNG:

```powershell
dotnet run --project tools/wpf-preview -- tools\wpf-preview\preview.xaml preview.png "#FF6B3D"
```

## Known limits

- In game the glass is faked: gradient strips, rim and shadow, with no backdrop blur. Real
  blur needs a render pass in the SDK. Launchers already blur (`wpf/DockGlass.cs`).
- The ReX layer follows the ReXGlue SDK's `AchievementStore`, `ImGuiDialog` and icon cache
  APIs. An SDK update that changes them breaks the ReX layer, not the core.
