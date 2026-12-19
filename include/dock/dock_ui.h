// Dock UI: the look shared by our recomp overlays (toasts, the achievements panel, small
// status cards). Nothing in Dock UI knows about any one game: a game picks its accent colour
// and name with SetTheme() and calls the pieces from its ReXApp hooks.
//
// The style in one line: liquid glass. Smoked, see-through panels with deep rounding, a
// specular rim that is bright along the top and fades down the sides, a thin lens line just
// inside the top edge, a soft floating shadow, Segoe UI type with small tracked capitals for
// labels, and motion that eases out (things arrive quickly and settle; nothing bounces).
// A tint colour (the game's accent, or the reward gold) washes lightly into the glass.
//
// Everything is in ImGui units; the drawer scales them with the window (1 unit = 1 pixel at
// 1080p). Drawing helpers take an `alpha` that multiplies every colour, for fades.

#pragma once

#include <filesystem>
#include <string>
#include <string_view>

#include <imgui.h>

namespace dock {

struct Theme {
  // The game's name, shown above panel titles (e.g. "My Game Arcade").
  std::string product;
  // The game's colour: the pip, progress, selection. Everything else is shared.
  ImVec4 accent{0.36f, 0.80f, 1.00f, 1.0f};
  // Achievements and gamerscore.
  ImVec4 reward{1.00f, 0.79f, 0.36f, 1.0f};
  // The glass itself: dark, and see-through enough for the game to show.
  ImVec4 surface{0.075f, 0.088f, 0.110f, 0.72f};
  ImVec4 raised{0.090f, 0.106f, 0.133f, 1.0f};
  ImVec4 hairline{1.0f, 1.0f, 1.0f, 0.08f};
  ImVec4 text{0.95f, 0.96f, 0.98f, 1.0f};
  ImVec4 text_dim{0.64f, 0.68f, 0.75f, 1.0f};
  ImVec4 text_faint{0.52f, 0.56f, 0.63f, 1.0f};
  float rounding = 22.0f;
  // Take the accent the player's launcher uses, when there is one (LauncherAccent), so the
  // game's own panels match the launcher's theme. Turn off to keep `accent` always.
  bool follow_launcher = true;
};

const Theme& GetTheme();
// Sets the theme. With follow_launcher, `accent` gives way to LauncherAccent's colour.
void SetTheme(Theme theme);
// The accent the player's launcher saved for the game: Dock UI's WPF launcher writes it to
// dock-theme.ini next to the game ("accent=#RRGGBB") whenever it changes. False if there is none.
bool LauncherAccent(ImVec4* out);

// Pixels per Dock UI unit for the text helpers below (sizes, tracking, key caps, shadows) and
// FontSize. Leave it at 1 where the host's drawer already scales ImGui to the window (the ReX
// layer's SDK). A host that hands ImGui the window's real pixels (ReXGlue SDK 0.13 overlays)
// sets it around its drawing, usually to the window's height over 1080; ScaleScope does that
// and puts the old value back. Shapes take pixel coordinates already, so only their default
// rounding is unscaled: pass rounding in pixels there.
void SetScale(float scale);
float GetScale();
class ScaleScope {
 public:
  explicit ScaleScope(float scale) : old_(GetScale()) { SetScale(scale); }
  ~ScaleScope() { SetScale(old_); }
  ScaleScope(const ScaleScope&) = delete;
  ScaleScope& operator=(const ScaleScope&) = delete;

 private:
  float old_;
};

enum class Font {
  kBody,     // 16, regular
  kTitle,    // 18, semibold
  kCaption,  // 11.5, semibold, drawn in tracked capitals
  kDisplay,  // 28, bold
};

// Adds the fonts to the atlas. Call from ReXApp::OnConfigureFonts (it runs again when the UI
// scale changes, which rebuilds the atlas). A family in the game's fonts folder
// (SetFontDirectory) wins; otherwise Segoe UI on Windows and Inter elsewhere (Dock UI ships
// Inter: dock_ui_copy_fonts in CMake puts it in dock-fonts next to the game). Failing those,
// the first of Noto Sans, Open Sans, Liberation Sans or DejaVu Sans installed, and last
// ImGui's default font.
void AddFonts(ImFontAtlas* atlas);
// A folder of font files the game ships (e.g. Inter-Regular/SemiBold/Bold.ttf), searched before
// the system's. Call before AddFonts.
void SetFontDirectory(std::filesystem::path dir);
// The family AddFonts found ("Segoe UI", "Inter", ...), or empty for ImGui's default.
const std::string& FontFace();
ImFont* GetFont(Font font);
float FontSize(Font font);

// A texture holding a blurred copy of the whole screen, sampled at (x / display width,
// y / display height). With one set, DrawGlass lays it under the glass so panels frost what is
// behind them. `available` says whether it had content last frame: the backdrop draw is made
// either way (on ReX that draw is what asks the presenter for the blur), but without content
// the glass keeps its more opaque body. Texture 0 for none. The ReX pieces set this themselves
// when the SDK has the backdrop blur patch.
void SetBackdrop(ImTextureID texture, bool available);
// Whether the glass frosts this frame (a backdrop with content was set).
bool BackdropAvailable();

// --- Colour and motion ---------------------------------------------------------------------

ImU32 Col(const ImVec4& color, float alpha = 1.0f);
ImVec4 Mix(const ImVec4& a, const ImVec4& b, float t);
float Clamp01(float v);
float EaseOutCubic(float t);
float EaseInCubic(float t);
// 0 before `start`, rising to 1 over `length` seconds, eased out.
float Rise(float time, float start, float length);
// A soft spring from 0 to 1 over about half a second (one small overshoot): how glass arrives.
float Spring(float time);
float Smooth(float edge0, float edge1, float x);

// Colours derived from the accent (docs/STYLE.md), so a dark or pale accent still reads.
// The accent as text on the glass: a dark accent is lifted toward white until it reads.
ImVec4 AccentText(const ImVec4& accent);
// Text or a mark on a solid accent fill: dark on a light accent, light on a dark one.
ImVec4 OnAccent(const ImVec4& accent);

// --- Text ----------------------------------------------------------------------------------

ImVec2 MeasureText(Font font, std::string_view text);
void DrawLabel(ImDrawList* dl, Font font, ImVec2 pos, ImU32 color, std::string_view text);
// Cuts `text` to fit `width`, ending it with an ellipsis.
std::string FitText(Font font, std::string_view text, float width);

// Small tracked capitals ("ACHIEVEMENT UNLOCKED"). The text is upper-cased here.
float CaptionWidth(std::string_view text);
void DrawCaption(ImDrawList* dl, ImVec2 pos, ImU32 color, std::string_view text);

// A key cap: a key's name in tracked capitals on a small glass chip ("F7", "Esc", "Tab"); the
// arrow pairs up-down and left-right (U+2191 U+2193, U+2190 U+2192), drawn as chevrons since
// the font's arrows are too small at caption size; or "pad:B", a controller button
// (dock_pad.h). Every key prompt in Dock UI is one of these, so the toasts, the panels and the
// settings sheet show keys the same way.
float KeyCapHeight();
float KeyCapWidth(std::string_view key);
// Draws the cap with its top left at `min`; returns its width.
float DrawKeyCap(ImDrawList* dl, ImVec2 min, std::string_view key, float alpha);

// A line that may hold key caps written as {F7}: "{F12} Screenshot". The text is `color`
// (the theme's text by default).
float RichLineWidth(Font font, std::string_view line);
void DrawRichLine(ImDrawList* dl, Font font, ImVec2 pos, float alpha, std::string_view line);
void DrawRichLine(ImDrawList* dl, Font font, ImVec2 pos, float alpha, std::string_view line,
                  const ImVec4& color);

// --- Shapes --------------------------------------------------------------------------------

// A glass panel. `tint` (alpha 0 for none) washes into the body and rim; `depth` scales the
// floating shadow (0 for none, e.g. glass inside glass). Rounding is capped at a capsule. The
// shadow, rims and lens line follow SetScale, like the text.
void DrawGlass(ImDrawList* dl, ImVec2 min, ImVec2 max, float alpha, ImVec4 tint = ImVec4(0, 0, 0, 0),
               float rounding = -1.0f, float depth = 1.0f);
// DrawGlass with its shadow: a floating card.
void DrawCard(ImDrawList* dl, ImVec2 min, ImVec2 max, float alpha, ImVec4 tint = ImVec4(0, 0, 0, 0),
              float rounding = -1.0f);
// A full sheet of text over the game (settings, achievements): a card with a denser body, so
// text reads over a busy scene, tinted lightly by the accent.
void DrawSheet(ImDrawList* dl, ImVec2 min, ImVec2 max, float alpha, float rounding);
// A light glass chip for things sitting on glass (key caps, rows, tab thumbs). Capsule by
// default; `strength` scales its brightness (hover, selection). `tint` (its alpha the
// strength, 0 for none) washes a colour into it: the accent on a selected tab's thumb.
void DrawChip(ImDrawList* dl, ImVec2 min, ImVec2 max, float alpha, float strength = 1.0f,
              float rounding = -1.0f, ImVec4 tint = ImVec4(0, 0, 0, 0));
// A soft round highlight at `at` (the pointer), clipped to the rectangle: glass answering a
// finger or a cursor.
// `rounding` is the shape's (negative: the theme's), so the light stays inside its corners.
void DrawGlint(ImDrawList* dl, ImVec2 min, ImVec2 max, ImVec2 at, float radius, float strength = 1.0f,
               float rounding = -1.0f);
// Progress ring, `fraction` 0-1, starting at 12 o'clock.
void DrawRing(ImDrawList* dl, ImVec2 center, float radius, float thickness, float fraction,
              ImVec4 color, float alpha);
void DrawCheck(ImDrawList* dl, ImVec2 center, float size, ImU32 color, float thickness);
void DrawLock(ImDrawList* dl, ImVec2 center, float size, ImU32 color);
void DrawCross(ImDrawList* dl, ImVec2 center, float size, ImU32 color, float thickness);
// A round badge (check for done, lock for locked) sitting on an icon's corner.
void DrawBadge(ImDrawList* dl, ImVec2 center, float radius, bool done, float alpha);
// An icon's texture: with ImGui 1.92's textures, an ImTextureData the host made (SDK 0.13's
// achievement icons) or a backend's id; before them, the id.
#ifdef IMGUI_HAS_TEXTURES
// From an ImTextureData, use its GetTexRef(): ImTextureRef(void*) is the legacy backend id.
using IconTexture = ImTextureRef;
inline bool HasTexture(const IconTexture& t) {
  return t._TexData != nullptr || t._TexID != ImTextureID_Invalid;
}
#else
using IconTexture = ImTextureID;
inline bool HasTexture(const IconTexture& t) { return t != IconTexture{}; }
#endif

// An image with rounded corners; `grey` > 0 darkens it towards the surface (locked). No
// texture: a plain well.
void DrawIcon(ImDrawList* dl, IconTexture texture, ImVec2 min, float size, float alpha,
              float grey = 0.0f);
// A light band that sweeps across a rectangle once as `t` goes 0 to 1.
void DrawSheen(ImDrawList* dl, ImVec2 min, ImVec2 max, float t, float strength,
               float rounding = -1.0f);

}  // namespace dock
