// Dock UI primitives. See dock_ui.h.

#include <dock/dock_ui.h>

#include <dock/dock_pad.h>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace dock {
namespace {

Theme g_theme;
ImTextureID g_backdrop{};
bool g_backdrop_available = false;

struct FontSlot {
  ImFont* font = nullptr;
  float size = 0.0f;
};
FontSlot g_fonts[4];
float g_scale = 1.0f;  // SetScale: pixels per Dock UI unit for text

constexpr float kCaptionTracking = 1.3f;
constexpr float kPi = 3.14159265358979f;

FontSlot Slot(Font font) {
  FontSlot slot = g_fonts[int(font)];
  if (!slot.font) {
    // No Segoe UI (or AddFonts never ran): ImGui's default font, scaled.
    ImGuiIO& io = ImGui::GetIO();
    slot.font = io.FontDefault ? io.FontDefault : io.Fonts->Fonts[0];
    if (!slot.size) {
      static constexpr float kSizes[] = {16.0f, 18.0f, 11.5f, 28.0f};
      slot.size = kSizes[int(font)];
    }
  }
  slot.size *= g_scale;
  return slot;
}


// --- Font faces ----------------------------------------------------------------------------
// Segoe UI on Windows; Inter (bundled with Dock UI, in dock-fonts next to the game) elsewhere.
// A game's own fonts folder wins over both. Failing those, the first open family installed. A family needs a regular and a bold
// file; its semibold may be missing (bold stands in).
struct Family {
  const char* name;
  const char* regular;
  const char* semibold;  // may be null
  const char* bold;
};
constexpr Family kFamilies[] = {
    {"Segoe UI", "segoeui.ttf", "seguisb.ttf", "segoeuib.ttf"},
    {"Inter", "inter-regular.ttf", "inter-semibold.ttf", "inter-bold.ttf"},
    {"Noto Sans", "notosans-regular.ttf", "notosans-semibold.ttf", "notosans-bold.ttf"},
    {"Open Sans", "opensans-regular.ttf", "opensans-semibold.ttf", "opensans-bold.ttf"},
    {"Liberation Sans", "liberationsans-regular.ttf", nullptr, "liberationsans-bold.ttf"},
    {"DejaVu Sans", "dejavusans.ttf", nullptr, "dejavusans-bold.ttf"},
};

std::filesystem::path g_font_dir;  // the game's own fonts, searched first
std::string g_face;                // the family in use, for logs

std::string Lower(std::string s) {
  for (char& c : s) {
    c = char(std::tolower(static_cast<unsigned char>(c)));
  }
  return s;
}

// Every .ttf/.otf under `dir` (to `depth` levels), by lower-case file name; first one wins.
void IndexFonts(const std::filesystem::path& dir, int depth,
                std::unordered_map<std::string, std::filesystem::path>& out) {
  std::error_code ec;
  if (dir.empty() || !std::filesystem::is_directory(dir, ec)) {
    return;
  }
  for (std::filesystem::recursive_directory_iterator it(
           dir, std::filesystem::directory_options::skip_permission_denied, ec), end;
       !ec && it != end; it.increment(ec)) {
    if (it.depth() >= depth) {
      it.disable_recursion_pending();
    }
    if (!it->is_regular_file(ec)) {
      continue;
    }
    const std::string ext = Lower(it->path().extension().string());
    if (ext == ".ttf" || ext == ".otf") {
      out.emplace(Lower(it->path().filename().string()), it->path());
    }
  }
}

std::vector<std::filesystem::path> SystemFontDirs() {
  std::vector<std::filesystem::path> dirs;
  auto env = [](const char* name) -> std::filesystem::path {
#ifdef _WIN32
    char* v = nullptr;
    size_t n = 0;
    std::filesystem::path p;
    if (!_dupenv_s(&v, &n, name) && v && *v) {
      p = std::filesystem::path(v);
    }
    std::free(v);
    return p;
#else
    const char* v = std::getenv(name);
    return v && *v ? std::filesystem::path(v) : std::filesystem::path();
#endif
  };
#ifdef _WIN32
  const auto windir = env("WINDIR");
  dirs.push_back((windir.empty() ? std::filesystem::path("C:\\Windows") : windir) / "Fonts");
  if (const auto local = env("LOCALAPPDATA"); !local.empty()) {
    dirs.push_back(local / "Microsoft" / "Windows" / "Fonts");  // installed for one user
  }
#else
  if (const auto data = env("XDG_DATA_HOME"); !data.empty()) {
    dirs.push_back(data / "fonts");
  }
  if (const auto home = env("HOME"); !home.empty()) {
    dirs.push_back(home / ".local" / "share" / "fonts");
    dirs.push_back(home / ".fonts");
  }
  dirs.push_back("/usr/local/share/fonts");
  dirs.push_back("/usr/share/fonts");
#endif
  return dirs;
}

// The folder holding the running executable, or empty.
std::filesystem::path ExeDir() {
  std::error_code ec;
#ifdef _WIN32
  std::wstring buf(MAX_PATH, L'\0');
  for (;;) {
    const DWORD n = GetModuleFileNameW(nullptr, buf.data(), DWORD(buf.size()));
    if (n == 0) return {};
    if (n < buf.size()) {
      buf.resize(n);
      break;
    }
    buf.resize(buf.size() * 2);
  }
  return std::filesystem::path(buf).parent_path();
#else
  const auto exe = std::filesystem::read_symlink("/proc/self/exe", ec);
  return ec ? std::filesystem::path() : exe.parent_path();
#endif
}

// The four files to bake (body, title, caption, display), from the first complete family.
bool FindFaces(std::filesystem::path out[4]) {
  // Searched once per process (AddFonts runs again on every UI scale change), and again only
  // if the game points at another fonts folder.
  static std::filesystem::path indexed_for;
  static std::unordered_map<std::string, std::filesystem::path> game, bundled, system;
  static bool system_done = false;
  if (indexed_for != g_font_dir) {
    game.clear();
    IndexFonts(g_font_dir, 1, game);
    indexed_for = g_font_dir;
  }
  if (!system_done) {
    // Dock UI's own copy of Inter, copied next to the game by dock_ui_copy_fonts (CMake).
    IndexFonts(ExeDir() / "dock-fonts", 1, bundled);
    for (const auto& dir : SystemFontDirs()) {
      IndexFonts(dir, 4, system);
    }
    system_done = true;
  }
  // The game's own fonts first, whichever family they are. Then, on Windows, Segoe UI from the
  // system, with the bundled Inter as a fallback; elsewhere the bundled Inter, so every
  // machine looks the same, with the system's families as a fallback.
#ifdef _WIN32
  const std::unordered_map<std::string, std::filesystem::path>* order[] = {&game, &system, &bundled};
#else
  const std::unordered_map<std::string, std::filesystem::path>* order[] = {&game, &bundled, &system};
#endif
  for (const auto* index : order) {
    auto find = [&](const char* file) -> std::filesystem::path {
      if (!file) return {};
      const auto it = index->find(file);
      return it != index->end() ? it->second : std::filesystem::path();
    };
    for (const Family& f : kFamilies) {
      const auto regular = find(f.regular);
      const auto bold = find(f.bold);
      if (regular.empty() || bold.empty()) {
        continue;
      }
      auto semibold = find(f.semibold);
      if (semibold.empty()) {
        semibold = bold;
      }
      out[int(Font::kBody)] = regular;
      out[int(Font::kTitle)] = semibold;
      out[int(Font::kCaption)] = semibold;
      out[int(Font::kDisplay)] = bold;
      g_face = f.name;
      return true;
    }
  }
  g_face.clear();
  return false;
}

}  // namespace

const Theme& GetTheme() { return g_theme; }

bool LauncherAccent(ImVec4* out) {
  std::ifstream file(ExeDir() / "dock-theme.ini");
  std::string line;
  while (file && std::getline(file, line)) {
    if (line.rfind("accent=#", 0) != 0 || line.size() < 14) continue;
    char* end = nullptr;
    const unsigned long rgb = std::strtoul(line.substr(8, 6).c_str(), &end, 16);
    if (!end || *end) continue;
    if (out) {
      *out = ImVec4(float((rgb >> 16) & 0xFF) / 255.0f, float((rgb >> 8) & 0xFF) / 255.0f,
                    float(rgb & 0xFF) / 255.0f, 1.0f);
    }
    return true;
  }
  return false;
}

void SetTheme(Theme theme) {
  g_theme = std::move(theme);
  ImVec4 accent;
  if (g_theme.follow_launcher && LauncherAccent(&accent)) {
    g_theme.accent = accent;
  }
}

void SetScale(float scale) { g_scale = scale > 0.0f ? scale : 1.0f; }
float GetScale() { return g_scale; }

void SetBackdrop(ImTextureID texture, bool available) {
  g_backdrop = texture;
  g_backdrop_available = texture && available;
}

bool BackdropAvailable() { return g_backdrop_available; }

void AddFonts(ImFontAtlas* atlas) {
  for (auto& slot : g_fonts) {
    slot = {};
  }
  // The drawer bakes its own fonts at the UI scale first; bake ours at the same density.
  const float density = atlas->Sources.Size ? atlas->Sources[0].RasterizerDensity : 1.0f;
  static const ImWchar kRanges[] = {
      0x0020, 0x00FF,  // Latin
      0x2010, 0x203A,  // dashes, quotes, bullet, ellipsis, angle quotes
      0x2190, 0x2193,  // arrows
      0,
  };
  std::filesystem::path files[4];
  if (!FindFaces(files)) {
    return;  // ImGui's default font stands in (Slot)
  }
  static constexpr float kSizes[] = {16.0f, 18.0f, 11.5f, 28.0f};
  for (int i = 0; i < 4; ++i) {
    ImFontConfig config;
    config.RasterizerDensity = density;
    config.OversampleH = 2;
    config.OversampleV = 1;
    config.PixelSnapH = false;
    if (ImFont* font =
            atlas->AddFontFromFileTTF(files[i].string().c_str(), kSizes[i], &config, kRanges)) {
      g_fonts[i] = {font, kSizes[i]};
    }
  }
}

void SetFontDirectory(std::filesystem::path dir) { g_font_dir = std::move(dir); }
const std::string& FontFace() { return g_face; }

ImFont* GetFont(Font font) { return Slot(font).font; }
float FontSize(Font font) { return Slot(font).size; }

// --- Colour and motion ---------------------------------------------------------------------

ImU32 Col(const ImVec4& c, float alpha) {
  return ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, Clamp01(c.w * alpha)));
}

ImVec4 Mix(const ImVec4& a, const ImVec4& b, float t) {
  return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t,
                a.w + (b.w - a.w) * t);
}

float Clamp01(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

namespace {
// Relative luminance (sRGB), 0 black to 1 white.
float Luminance(const ImVec4& c) {
  auto lin = [](float s) {
    return s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f);
  };
  return 0.2126f * lin(c.x) + 0.7152f * lin(c.y) + 0.0722f * lin(c.z);
}
}  // namespace

// The same rules as the launchers' DockTheme.cs (AccentText, TextOn), so both layers agree.
ImVec4 AccentText(const ImVec4& accent) {
  const float l = Luminance(accent);
  if (l >= 0.18f) {
    return accent;
  }
  const float t = std::min(0.55f, (0.18f - l) * 3.5f);
  return Mix(accent, ImVec4(1, 1, 1, accent.w), t);
}

ImVec4 OnAccent(const ImVec4& accent) {
  return Luminance(accent) > 0.30f ? ImVec4(0.043f, 0.055f, 0.075f, 1.0f)   // #0B0E13
                                   : ImVec4(0.949f, 0.961f, 0.980f, 1.0f);  // #F2F5FA
}

float EaseOutCubic(float t) {
  t = 1.0f - Clamp01(t);
  return 1.0f - t * t * t;
}

float EaseInCubic(float t) {
  t = Clamp01(t);
  return t * t * t;
}

float Rise(float time, float start, float length) {
  return EaseOutCubic((time - start) / length);
}

float Spring(float time) {
  if (time <= 0.0f) return 0.0f;
  // Critically light damping: one small overshoot (about 6%), settled by ~0.5 s.
  return 1.0f - std::exp(-9.0f * time) * std::cos(10.5f * time);
}

float Smooth(float edge0, float edge1, float x) {
  const float t = Clamp01((x - edge0) / (edge1 - edge0));
  return t * t * (3.0f - 2.0f * t);
}

// --- Text ----------------------------------------------------------------------------------

ImVec2 MeasureText(Font font, std::string_view text) {
  const FontSlot s = Slot(font);
  return s.font->CalcTextSizeA(s.size, FLT_MAX, 0.0f, text.data(), text.data() + text.size());
}

namespace {
// Dark text shadow at a fraction of the text's own opacity.
ImU32 ShadowFor(ImU32 color, float strength) {
  const float a = float((color >> IM_COL32_A_SHIFT) & 0xFF) / 255.0f;
  return IM_COL32(0, 0, 0, int(255.0f * a * strength));
}
}  // namespace

void DrawLabel(ImDrawList* dl, Font font, ImVec2 pos, ImU32 color, std::string_view text) {
  const FontSlot s = Slot(font);
  const ImVec2 p(std::round(pos.x), std::round(pos.y));
  // A soft shadow keeps text readable over a bright game behind the glass.
  dl->AddText(s.font, s.size, ImVec2(p.x, p.y + g_scale), ShadowFor(color, 0.35f), text.data(),
              text.data() + text.size());
  dl->AddText(s.font, s.size, p, color, text.data(), text.data() + text.size());
}

std::string FitText(Font font, std::string_view text, float width) {
  if (MeasureText(font, text).x <= width) {
    return std::string(text);
  }
  static constexpr std::string_view kEllipsis = "\xE2\x80\xA6";
  std::string out(text);
  while (!out.empty()) {
    out.pop_back();
    // Don't leave half of a UTF-8 sequence behind.
    while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80) {
      out.pop_back();
    }
    if (!out.empty() && (static_cast<unsigned char>(out.back()) & 0x80)) {
      out.pop_back();
    }
    while (!out.empty() && out.back() == ' ') {
      out.pop_back();
    }
    if (MeasureText(font, out + std::string(kEllipsis)).x <= width) {
      break;
    }
  }
  return out + std::string(kEllipsis);
}

namespace {

// The UTF-8 character starting at s[i]: its length in bytes and its code point. A stray or
// broken byte counts as a character of its own (U+FFFD), so it draws as the font's fallback
// glyph instead of swallowing the text after it.
struct Utf8Char {
  size_t len;
  uint32_t cp;
};
Utf8Char NextChar(std::string_view s, size_t i) {
  const unsigned char b = static_cast<unsigned char>(s[i]);
  const size_t len = b < 0x80 ? 1 : (b >> 5) == 0x6 ? 2 : (b >> 4) == 0xE ? 3 : (b >> 3) == 0x1E ? 4 : 0;
  if (len == 0 || i + len > s.size()) {
    return {1, 0xFFFD};
  }
  uint32_t cp = len == 1 ? b : b & (0x7Fu >> len);
  for (size_t k = 1; k < len; ++k) {
    const unsigned char c = static_cast<unsigned char>(s[i + k]);
    if ((c & 0xC0) != 0x80) {
      return {1, 0xFFFD};
    }
    cp = (cp << 6) | (c & 0x3F);
  }
  return {len, cp};
}

// Upper-cases ASCII and Latin-1 letters (the range the fonts carry); sharp s becomes SS.
// Anything else, broken bytes included, is kept as it was.
std::string Upper(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (size_t i = 0; i < text.size();) {
    const Utf8Char ch = NextChar(text, i);
    if (ch.cp >= 'a' && ch.cp <= 'z') {
      out += char(ch.cp - 0x20);
    } else if (ch.cp == 0xDF) {
      out += "SS";
    } else if (ch.cp >= 0xE0 && ch.cp <= 0xFE && ch.cp != 0xF7) {  // a-grave to thorn, not the division sign
      const uint32_t up = ch.cp - 0x20;
      out += char(0xC0 | (up >> 6));
      out += char(0x80 | (up & 0x3F));
    } else {
      out.append(text.substr(i, ch.len));
    }
    i += ch.len;
  }
  return out;
}

// Calls `fn(begin, end)` for each character of `text` (a whole UTF-8 sequence each).
template <typename Fn>
void ForEachChar(const std::string& text, Fn fn) {
  for (size_t i = 0; i < text.size();) {
    const size_t len = NextChar(text, i).len;
    fn(text.data() + i, text.data() + i + len);
    i += len;
  }
}

}  // namespace

float CaptionWidth(std::string_view text) {
  const std::string up = Upper(text);
  const FontSlot s = Slot(Font::kCaption);
  float width = 0.0f;
  int chars = 0;
  ForEachChar(up, [&](const char* b, const char* e) {
    width += s.font->CalcTextSizeA(s.size, FLT_MAX, 0.0f, b, e).x;
    ++chars;
  });
  return width + kCaptionTracking * g_scale * float(chars ? chars - 1 : 0);
}

void DrawCaption(ImDrawList* dl, ImVec2 pos, ImU32 color, std::string_view text) {
  const std::string up = Upper(text);
  const FontSlot s = Slot(Font::kCaption);
  float x = std::round(pos.x);
  const float y = std::round(pos.y);
  const ImU32 shadow = ShadowFor(color, 0.3f);
  // One character at a time, for the tracking.
  ForEachChar(up, [&](const char* b, const char* e) {
    dl->AddText(s.font, s.size, ImVec2(x, y + g_scale), shadow, b, e);
    dl->AddText(s.font, s.size, ImVec2(x, y), color, b, e);
    x += s.font->CalcTextSizeA(s.size, FLT_MAX, 0.0f, b, e).x + kCaptionTracking * g_scale;
  });
}

namespace {

constexpr float kCapGap = 6.0f;
constexpr std::string_view kUpDown = "\xE2\x86\x91\xE2\x86\x93";
constexpr std::string_view kLeftRight = "\xE2\x86\x90\xE2\x86\x92";

// Calls `text(segment)` and `cap(label)` for the pieces of a line with {KEY} caps.
template <typename TextFn, typename CapFn>
void SplitRich(std::string_view line, TextFn text, CapFn cap) {
  size_t at = 0;
  while (at < line.size()) {
    const size_t open = line.find('{', at);
    const size_t close = open == std::string_view::npos ? open : line.find('}', open);
    if (close == std::string_view::npos) {
      text(line.substr(at));
      return;
    }
    if (open > at) {
      text(line.substr(at, open - at));
    }
    cap(line.substr(open + 1, close - open - 1));
    at = close + 1;
  }
}

// pad:A: a controller button, drawn as the connected controller shows it (dock_pad.h).
std::optional<PadButton> PadCap(std::string_view key) {
  if (key.size() < 5 || key.substr(0, 4) != "pad:") return std::nullopt;
  return ParsePadButton(key.substr(4));
}

// An open arrowhead at `c` pointing along `dir` (a unit axis), `size` from tip to wings.
void Chevron(ImDrawList* dl, ImVec2 c, ImVec2 dir, ImU32 color, float size, float thickness) {
  const ImVec2 side(-dir.y, dir.x);
  const ImVec2 pts[] = {
      ImVec2(c.x - dir.x * size * 0.5f + side.x * size, c.y - dir.y * size * 0.5f + side.y * size),
      ImVec2(c.x + dir.x * size * 0.5f, c.y + dir.y * size * 0.5f),
      ImVec2(c.x - dir.x * size * 0.5f - side.x * size, c.y - dir.y * size * 0.5f - side.y * size)};
  dl->AddPolyline(pts, 3, color, ImDrawFlags_None, thickness);
}

}  // namespace

float KeyCapHeight() { return FontSize(Font::kCaption) + 10.0f * g_scale; }

float KeyCapWidth(std::string_view key) {
  if (const auto pad = PadCap(key)) return PadCapWidth(*pad, KeyCapHeight());
  if (key == kUpDown || key == kLeftRight) return 30.0f * g_scale;
  return std::max(CaptionWidth(key) + 12.0f * g_scale, 22.0f * g_scale);
}

float DrawKeyCap(ImDrawList* dl, ImVec2 min, std::string_view key, float alpha) {
  const float h = KeyCapHeight();
  if (const auto pad = PadCap(key)) return DrawPadCap(dl, min, h, *pad, alpha);
  const float w = KeyCapWidth(key);
  DrawChip(dl, min, ImVec2(min.x + w, min.y + h), alpha, 1.4f, 7.0f * g_scale);
  const ImU32 ink = Col(g_theme.text, alpha);
  if (key == kUpDown || key == kLeftRight) {
    const ImVec2 c(min.x + w * 0.5f, min.y + h * 0.5f);
    const float off = 4.5f * g_scale, size = 3.2f * g_scale, line = 1.5f * g_scale;
    const bool vertical = key == kUpDown;
    Chevron(dl, ImVec2(c.x - off, c.y), vertical ? ImVec2(0, -1) : ImVec2(-1, 0), ink, size, line);
    Chevron(dl, ImVec2(c.x + off, c.y), vertical ? ImVec2(0, 1) : ImVec2(1, 0), ink, size, line);
    return w;
  }
  DrawCaption(dl, ImVec2(min.x + (w - CaptionWidth(key)) * 0.5f, min.y + 4.5f * g_scale), ink, key);
  return w;
}

float RichLineWidth(Font font, std::string_view line) {
  float width = 0.0f;
  SplitRich(
      line, [&](std::string_view t) { width += MeasureText(font, t).x; },
      [&](std::string_view k) { width += KeyCapWidth(k) + kCapGap * g_scale; });
  return width;
}

void DrawRichLine(ImDrawList* dl, Font font, ImVec2 pos, float alpha, std::string_view line) {
  DrawRichLine(dl, font, pos, alpha, line, g_theme.text);
}

void DrawRichLine(ImDrawList* dl, Font font, ImVec2 pos, float alpha, std::string_view line,
                  const ImVec4& color) {
  const float line_h = FontSize(font) * 1.3f;
  const float cap_y = std::round(pos.y + (line_h - KeyCapHeight()) * 0.5f - g_scale);
  float x = pos.x;
  SplitRich(
      line,
      [&](std::string_view text) {
        DrawLabel(dl, font, ImVec2(x, pos.y), Col(color, alpha), text);
        x += MeasureText(font, text).x;
      },
      [&](std::string_view key) { x += DrawKeyCap(dl, ImVec2(x, cap_y), key, alpha) + kCapGap * g_scale; });
}

// --- Shapes --------------------------------------------------------------------------------

namespace {

// --- Shapes clipped to a rounded rectangle. ImGui clips to rectangles only, so a glow clipped
// that way spills into the square corners outside a panel's rounding; these clip the shape
// itself. All polygons are convex and clockwise on screen (ImGui's anti-aliasing needs that).

void RoundedRectPoints(ImVec2 min, ImVec2 max, float r, std::vector<ImVec2>& out) {
  out.clear();
  r = std::max(0.0f, std::min(r, std::min(max.x - min.x, max.y - min.y) * 0.5f));
  const struct {
    float x, y, a0;
  } corners[4] = {{min.x + r, min.y + r, kPi},
                  {max.x - r, min.y + r, kPi * 1.5f},
                  {max.x - r, max.y - r, 0.0f},
                  {min.x + r, max.y - r, kPi * 0.5f}};
  const int steps = r > 0.0f ? 8 : 0;
  for (const auto& c : corners) {
    for (int s = 0; s <= steps; ++s) {
      const float a = c.a0 + kPi * 0.5f * float(s) / float(std::max(steps, 1));
      out.emplace_back(c.x + std::cos(a) * r, c.y + std::sin(a) * r);
    }
  }
}

// Cuts `shape` down to the part inside the convex `clip` (Sutherland-Hodgman).
void ClipConvex(std::vector<ImVec2>& shape, const std::vector<ImVec2>& clip) {
  if (clip.size() < 3) {
    shape.clear();
    return;
  }
  // Which side of an edge is inside, from the clip polygon's own centre.
  ImVec2 centre(0, 0);
  for (const ImVec2& p : clip) {
    centre.x += p.x / float(clip.size());
    centre.y += p.y / float(clip.size());
  }
  auto side = [](ImVec2 a, ImVec2 b, ImVec2 p) {
    return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
  };
  std::vector<ImVec2> in;
  for (size_t e = 0; e < clip.size() && !shape.empty(); ++e) {
    const ImVec2 a = clip[e];
    const ImVec2 b = clip[(e + 1) % clip.size()];
    if (a.x == b.x && a.y == b.y) {
      continue;
    }
    const float inside_sign = side(a, b, centre) >= 0.0f ? 1.0f : -1.0f;
    in.swap(shape);
    shape.clear();
    for (size_t i = 0; i < in.size(); ++i) {
      const ImVec2 p = in[i];
      const ImVec2 q = in[(i + 1) % in.size()];
      const float sp = side(a, b, p) * inside_sign;
      const float sq = side(a, b, q) * inside_sign;
      if (sp >= 0.0f) {
        shape.push_back(p);
      }
      if ((sp >= 0.0f) != (sq >= 0.0f)) {
        const float t = sp / (sp - sq);
        shape.emplace_back(p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t);
      }
    }
  }
}

// Signed distance from `p` to a rounded rectangle's edge: negative inside.
float RoundedSdf(ImVec2 p, ImVec2 min, ImVec2 max, float r) {
  const float hx = (max.x - min.x) * 0.5f, hy = (max.y - min.y) * 0.5f;
  const float qx = std::abs(p.x - (min.x + hx)) - (hx - r);
  const float qy = std::abs(p.y - (min.y + hy)) - (hy - r);
  const float ox = std::max(qx, 0.0f), oy = std::max(qy, 0.0f);
  return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0f) - r;
}

// A quad cut to the rounded rectangle, its colour varying left to right from `left` at x0 to
// `right` at x1.
void FillBandInRounded(ImDrawList* dl, float x0, float x1, ImU32 left, ImU32 right, ImVec2 min,
                       ImVec2 max, float rounding) {
  static thread_local std::vector<ImVec2> shape, clip;
  shape.assign({ImVec2(x0, min.y), ImVec2(x1, min.y), ImVec2(x1, max.y), ImVec2(x0, max.y)});
  RoundedRectPoints(min, max, rounding, clip);
  ClipConvex(shape, clip);
  if (shape.size() < 3 || x1 <= x0) {
    return;
  }
  const ImVec4 l = ImGui::ColorConvertU32ToFloat4(left);
  const ImVec4 r = ImGui::ColorConvertU32ToFloat4(right);
  const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
  const int n = int(shape.size());
  dl->PrimReserve((n - 2) * 3, n);
  const unsigned int base = dl->_VtxCurrentIdx;
  for (const ImVec2& p : shape) {
    dl->PrimWriteVtx(p, uv, ImGui::ColorConvertFloat4ToU32(Mix(l, r, Clamp01((p.x - x0) / (x1 - x0)))));
  }
  for (int i = 1; i + 1 < n; ++i) {
    dl->PrimWriteIdx(ImDrawIdx(base));
    dl->PrimWriteIdx(ImDrawIdx(base + i));
    dl->PrimWriteIdx(ImDrawIdx(base + i + 1));
  }
}

// The rounding a glass shape gets: `rounding`, or the theme's if negative, capped at a capsule.
float ShapeRounding(ImVec2 min, ImVec2 max, float rounding) {
  if (rounding < 0.0f) {
    rounding = g_theme.rounding;
  }
  return std::min(rounding, (max.y - min.y) * 0.5f);
}

// --- Smooth fills. Every soft gradient here is drawn with a colour per vertex, which the GPU
// blends smoothly. (Stacked flat layers, strips or rings show as bands: STYLE.md, Surfaces.)

// A rounded rectangle's outline, clockwise on screen, with each point's outward normal. Straight
// edges get a point at least every `step` pixels, so a colour that varies along them follows.
struct Outline {
  std::vector<ImVec2> p, n;
};

void BuildOutline(ImVec2 min, ImVec2 max, float r, float step, Outline& o) {
  o.p.clear();
  o.n.clear();
  r = std::clamp(r, 0.0f, std::min(max.x - min.x, max.y - min.y) * 0.5f);
  const int arc = r > 0.0f ? std::clamp(int(r * 0.5f), 4, 24) : 0;
  const struct {
    float x, y, a0;
  } corners[4] = {{min.x + r, min.y + r, kPi},
                  {max.x - r, min.y + r, kPi * 1.5f},
                  {max.x - r, max.y - r, 0.0f},
                  {min.x + r, max.y - r, kPi * 0.5f}};
  for (int k = 0; k < 4; ++k) {
    const auto& c = corners[k];
    for (int s = 0; s <= arc; ++s) {
      const float a = c.a0 + kPi * 0.5f * (arc ? float(s) / float(arc) : 0.5f);
      o.p.emplace_back(c.x + std::cos(a) * r, c.y + std::sin(a) * r);
      o.n.emplace_back(std::cos(a), std::sin(a));
    }
    // The straight edge on to the next corner.
    const auto& d = corners[(k + 1) % 4];
    const ImVec2 from = o.p.back();
    const ImVec2 to(d.x + std::cos(d.a0) * r, d.y + std::sin(d.a0) * r);
    const ImVec2 normal(std::cos(c.a0 + kPi * 0.5f), std::sin(c.a0 + kPi * 0.5f));
    const float len = std::hypot(to.x - from.x, to.y - from.y);
    const int pieces = std::max(1, int(len / std::max(step, 1.0f)));
    for (int i = 1; i < pieces; ++i) {
      const float t = float(i) / float(pieces);
      o.p.emplace_back(from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t);
      o.n.push_back(normal);
    }
  }
}

// Writes a closed strip of quads between two rings of `n` vertices starting at `inner` and
// `outer` (vertex indexes from `base`).
void WriteRingStrip(ImDrawList* dl, unsigned int inner, unsigned int outer, int n) {
  for (int i = 0; i < n; ++i) {
    const unsigned int j = unsigned((i + 1) % n);
    dl->PrimWriteIdx(ImDrawIdx(inner + i));
    dl->PrimWriteIdx(ImDrawIdx(outer + i));
    dl->PrimWriteIdx(ImDrawIdx(outer + j));
    dl->PrimWriteIdx(ImDrawIdx(inner + i));
    dl->PrimWriteIdx(ImDrawIdx(outer + j));
    dl->PrimWriteIdx(ImDrawIdx(inner + j));
  }
}

ImU32 Transparent(ImU32 c) { return c & ~IM_COL32_A_MASK; }

// A rounded rect filled with a vertical gradient, `color_at(y)` with y 0 at the top and 1 at the
// bottom; anti-aliased like ImGui's own fills (a 1 px fringe fading out across the edge).
void FillRoundedGradient(ImDrawList* dl, ImVec2 min, ImVec2 max, float rounding, float alpha,
                         const std::function<ImVec4(float)>& color_at) {
  const float h = max.y - min.y;
  if (h <= 1.0f || max.x - min.x <= 1.0f) {
    return;
  }
  static thread_local Outline o;
  static thread_local std::vector<ImVec2> shape, band;
  BuildOutline(ImVec2(min.x + 0.5f, min.y + 0.5f), ImVec2(max.x - 0.5f, max.y - 0.5f),
               std::max(0.0f, rounding - 0.5f), 8.0f, o);
  auto col = [&](float y) { return Col(color_at(Clamp01((y - min.y) / h)), alpha); };
  const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
  // The body in horizontal bands: the colour is exact at each band's top and bottom and blends
  // between, so the gradient follows its curve with no steps.
  const int bands = std::clamp(int(h / 6.0f), 4, 48);
  for (int b = 0; b < bands; ++b) {
    const float y0 = min.y + h * float(b) / float(bands);
    const float y1 = min.y + h * float(b + 1) / float(bands);
    shape = o.p;
    band.assign({ImVec2(min.x - 1, y0), ImVec2(max.x + 1, y0), ImVec2(max.x + 1, y1), ImVec2(min.x - 1, y1)});
    ClipConvex(shape, band);
    const int n = int(shape.size());
    if (n < 3) continue;
    dl->PrimReserve((n - 2) * 3, n);
    const unsigned int base = dl->_VtxCurrentIdx;
    for (const ImVec2& p : shape) dl->PrimWriteVtx(p, uv, col(p.y));
    for (int i = 1; i + 1 < n; ++i) {
      dl->PrimWriteIdx(ImDrawIdx(base));
      dl->PrimWriteIdx(ImDrawIdx(base + i));
      dl->PrimWriteIdx(ImDrawIdx(base + i + 1));
    }
  }
  // The anti-aliased edge.
  const int n = int(o.p.size());
  dl->PrimReserve(n * 6, n * 2);
  const unsigned int base = dl->_VtxCurrentIdx;
  for (int i = 0; i < n; ++i) dl->PrimWriteVtx(o.p[i], uv, col(o.p[i].y));
  for (int i = 0; i < n; ++i) {
    dl->PrimWriteVtx(ImVec2(o.p[i].x + o.n[i].x, o.p[i].y + o.n[i].y), uv, Transparent(col(o.p[i].y)));
  }
  WriteRingStrip(dl, base, base + n, n);
}

// A rounded outline whose colour varies over the shape (`color_at(x, y)`, both 0-1 from the top
// left), blended smoothly along it; anti-aliased like ImGui's lines.
void StrokeRoundedGradient(ImDrawList* dl, ImVec2 min, ImVec2 max, float rounding, float thickness,
                           float alpha, const std::function<ImVec4(float, float)>& color_at) {
  const float w = max.x - min.x, h = max.y - min.y;
  if (w <= 1.0f || h <= 1.0f) {
    return;
  }
  static thread_local Outline o;
  BuildOutline(min, max, rounding, 12.0f, o);
  const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
  const float half = std::max(0.0f, (thickness - 1.0f) * 0.5f);
  const int n = int(o.p.size());
  // Four rings: faded outside, the line's two edges, faded inside.
  dl->PrimReserve(n * 18, n * 4);
  const unsigned int base = dl->_VtxCurrentIdx;
  const float offsets[4] = {half + 1.0f, half, -half, -half - 1.0f};
  for (int ring = 0; ring < 4; ++ring) {
    for (int i = 0; i < n; ++i) {
      const ImU32 c = Col(color_at((o.p[i].x - min.x) / w, (o.p[i].y - min.y) / h), alpha);
      dl->PrimWriteVtx(ImVec2(o.p[i].x + o.n[i].x * offsets[ring], o.p[i].y + o.n[i].y * offsets[ring]),
                       uv, ring == 0 || ring == 3 ? Transparent(c) : c);
    }
  }
  for (int ring = 0; ring < 3; ++ring) {
    WriteRingStrip(dl, base + unsigned(ring * n), base + unsigned((ring + 1) * n), n);
  }
}

// A soft round light at `center`: `color` (its alpha the peak) fading smoothly to nothing at
// `radius`, kept inside the rounded rectangle.
void FillRadialInRounded(ImDrawList* dl, ImVec2 center, float radius, ImVec4 color, ImVec2 min,
                         ImVec2 max, float rounding, float alpha) {
  if (radius <= 1.0f || color.w * alpha <= 0.0f) {
    return;
  }
  rounding = std::clamp(rounding, 0.0f, std::min(max.x - min.x, max.y - min.y) * 0.5f);
  center.x = std::clamp(center.x, min.x + 1.0f, max.x - 1.0f);
  center.y = std::clamp(center.y, min.y + 1.0f, max.y - 1.0f);
  constexpr int kAngles = 48;
  constexpr int kRings = 8;
  const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
  // 1 - smoothstep: flat in the middle, no crease at the edge.
  auto falloff = [](float t) { return (1.0f - t) * (1.0f - t) * (1.0f + 2.0f * t); };
  dl->PrimReserve(kAngles * 3 + (kRings - 1) * kAngles * 6, 1 + kRings * kAngles);
  const unsigned int base = dl->_VtxCurrentIdx;
  dl->PrimWriteVtx(center, uv, Col(color, alpha));
  for (int k = 1; k <= kRings; ++k) {
    const float t = float(k) / float(kRings);
    const ImU32 c = Col(ImVec4(color.x, color.y, color.z, color.w * falloff(t)), alpha);
    for (int a = 0; a < kAngles; ++a) {
      const float ang = kPi * 2.0f * float(a) / float(kAngles);
      const ImVec2 dir(std::cos(ang), std::sin(ang));
      float reach = radius * t;
      // A point past the shape's edge sits on the edge instead (found by halving).
      if (RoundedSdf(ImVec2(center.x + dir.x * reach, center.y + dir.y * reach), min, max, rounding) > 0.0f) {
        float lo = 0.0f, hi = reach;
        for (int it = 0; it < 12; ++it) {
          const float mid = (lo + hi) * 0.5f;
          (RoundedSdf(ImVec2(center.x + dir.x * mid, center.y + dir.y * mid), min, max, rounding) > 0.0f
               ? hi
               : lo) = mid;
        }
        reach = lo;
      }
      dl->PrimWriteVtx(ImVec2(center.x + dir.x * reach, center.y + dir.y * reach), uv, c);
    }
  }
  for (int a = 0; a < kAngles; ++a) {
    dl->PrimWriteIdx(ImDrawIdx(base));
    dl->PrimWriteIdx(ImDrawIdx(base + 1 + a));
    dl->PrimWriteIdx(ImDrawIdx(base + 1 + (a + 1) % kAngles));
  }
  for (int k = 1; k < kRings; ++k) {
    WriteRingStrip(dl, base + 1 + unsigned((k - 1) * kAngles), base + 1 + unsigned(k * kAngles), kAngles);
  }
}

// A soft shadow cast by a rounded rectangle, drawn only outside it: under see-through glass a
// shadow would show through the body as a darker, offset copy of the shape. The shadow is the
// shape moved `offset_y` down and narrowed by `inset_x` a side, at `peak` opacity, fading
// smoothly to nothing `spread` pixels past its edge.
//
// Each outline point casts a ray outward; along it the distance to the moved shape's edge is
// about d - n.o + |n.x| inset_x, so the fade is sampled at enough steps along every ray that the
// straight pieces between them can't show as creases (a few steps over a wide fade read as
// contour lines on dark glass, like stacked layers do).
void OutsideShadow(ImDrawList* dl, ImVec2 min, ImVec2 max, float rounding, float offset_y,
                   float inset_x, float spread, float peak, float alpha) {
  if (spread <= 0.0f || peak * alpha <= 0.0f || max.x - min.x <= 1.0f || max.y - min.y <= 1.0f) {
    return;
  }
  static thread_local Outline o;
  BuildOutline(min, max, rounding, 1e9f, o);
  const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
  const int n = int(o.p.size());
  const int steps = std::clamp(int(spread / 1.5f), 6, 32);
  // 1 - smoothstep: the fade a blurred edge has, with no crease where it ends.
  auto falloff = [](float t) {
    t = Clamp01(t);
    return (1.0f - t) * (1.0f - t) * (1.0f + 2.0f * t);
  };
  const int rings = steps + 2;
  dl->PrimReserve((rings - 1) * n * 6, rings * n);
  const unsigned int base = dl->_VtxCurrentIdx;
  for (int k = 0; k < rings; ++k) {
    for (int i = 0; i < n; ++i) {
      const ImVec2 nrm = o.n[i];
      // Where along this ray the moved shape's edge is (negative: still inside it).
      const float edge = nrm.y * offset_y - std::abs(nrm.x) * inset_x;
      const float begin = std::max(0.0f, edge);  // the fade starts here (or at the glass)
      const float end = std::max(begin, edge + spread);
      // Ring 0 tucks half a pixel under the glass, under its anti-aliased edge, so no light
      // seam shows between them; ring 1 is at the glass edge, the rest spread over the fade.
      float d;
      if (k == 0) {
        d = -0.5f;
      } else if (k == 1) {
        d = 0.0f;
      } else {
        const float f = float(k - 1) / float(steps);
        // Steps closer together where the fade starts, where it changes fastest.
        d = begin + (end - begin) * f * (0.5f + 0.5f * f);
        if (k == 2 && begin > 0.0f) d = begin;
      }
      const float v = falloff((std::max(d, 0.0f) - edge) / spread);
      dl->PrimWriteVtx(ImVec2(o.p[i].x + nrm.x * d, o.p[i].y + nrm.y * d), uv,
                       Col(ImVec4(0, 0, 0, peak * v), alpha));
    }
  }
  for (int k = 0; k + 1 < rings; ++k) {
    WriteRingStrip(dl, base + unsigned(k * n), base + unsigned((k + 1) * n), n);
  }
}

// How much light the rim catches at (x, y): the light comes from the top left, and a little
// bounces back in at the bottom right where the glass curves away.
float RimLight(float x, float y) {
  const float d = (x * 0.55f + y) / 1.55f;
  return 0.07f + 0.43f * (1.0f - Smooth(0.0f, 0.6f, d)) + 0.17f * Smooth(0.72f, 1.0f, d);
}

}  // namespace

namespace {

// DrawGlass, with `smoke`: a dark layer between the frost and the body (DrawSheet's density).
void Glass(ImDrawList* dl, ImVec2 min, ImVec2 max, float alpha, ImVec4 tint, float rounding,
           float depth, float smoke) {
  const Theme& t = g_theme;
  if (rounding < 0) {
    rounding = t.rounding;
  }
  rounding = std::min(rounding, (max.y - min.y) * 0.5f);
  const float w = max.x - min.x;
  const float h = max.y - min.y;
  const float px = g_scale;               // pixels per unit, for the fine details
  const float hair = std::max(1.0f, px);  // a hairline: never thinner than a pixel
  const float tw = tint.w > 0.0f ? 0.22f : 0.0f;
  // Only the outermost glass frosts the screen: glass inside glass shows the glass under it.
  const bool frosted = depth > 0.0f && g_backdrop;
  ImVec4 body = Mix(t.surface, ImVec4(tint.x, tint.y, tint.z, t.surface.w), tw);
  if (frosted && g_backdrop_available) {
    // The blur already softens what's behind, so the smoke can be thinner and let its colour in.
    body.w *= 0.75f;
  }

  if (depth > 0.0f) {
    // A wide soft shadow 7 down, fading over 19, then a tight contact shadow under the bottom
    // edge. Both only outside the glass, so they never show through it.
    OutsideShadow(dl, min, max, rounding, 7.0f * px, 0.0f, 19.0f * px, 0.10f * depth, alpha);
    OutsideShadow(dl, min, max, rounding, 2.0f * px, 3.0f * px, 3.0f * px, 0.12f * depth, alpha);
  }
  // Frost: the blurred screen behind the panel, dimmed so text stays readable over bright scenes.
  if (frosted) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    if (display.x > 0.0f && display.y > 0.0f) {
      dl->AddImageRounded(g_backdrop, min, max, ImVec2(min.x / display.x, min.y / display.y),
                          ImVec2(max.x / display.x, max.y / display.y),
                          Col(ImVec4(0.68f, 0.68f, 0.68f, 1), alpha),
                          rounding);
    }
  }
  // Extra smoke, on the same outline as the body so their edges agree.
  if (smoke > 0.0f) {
    FillRoundedGradient(dl, min, max, rounding, alpha,
                        [&](float) { return ImVec4(0.02f, 0.025f, 0.035f, smoke); });
  }
  // Body: smoked glass, lighter at the top where it catches the light.
  FillRoundedGradient(dl, min, max, rounding, alpha, [&](float y) {
    const float gloss = 0.11f * (1.0f - Smooth(0.0f, 0.55f, y));
    const float bounce = 0.04f * Smooth(0.7f, 1.0f, y);
    const ImVec4 c = Mix(body, ImVec4(1, 1, 1, body.w), gloss + bounce);
    return ImVec4(c.x, c.y, c.z, body.w + gloss * 0.5f);
  });
  // A tint glow pooled in the top-left corner, under the rim.
  if (tw > 0.0f) {
    const float r = std::min(w, h) * 0.9f;
    FillRadialInRounded(dl, ImVec2(min.x + r * 0.35f, min.y + r * 0.25f), r,
                        ImVec4(tint.x, tint.y, tint.z, 0.13f), min, max, rounding, alpha);
  }

  // Specular rim, lit from the top left; then a faint inner rim that gives the edge thickness.
  const ImVec4 rim = Mix(ImVec4(1, 1, 1, 1), ImVec4(tint.x, tint.y, tint.z, 1), tw * 1.4f);
  StrokeRoundedGradient(dl, min, max, rounding, hair, alpha, [&](float x, float y) {
    return ImVec4(rim.x, rim.y, rim.z, RimLight(x, y));
  });
  const float in = 1.5f * px;
  StrokeRoundedGradient(dl, ImVec2(min.x + in, min.y + in), ImVec2(max.x - in, max.y - in),
                        std::max(0.0f, rounding - in), hair, alpha, [&](float x, float y) {
                          return ImVec4(1, 1, 1, RimLight(x, y) * 0.22f);
                        });

  // The lens line just inside the top edge, brightest left of centre.
  const float inset = rounding * 0.8f;
  if (w > inset * 2.0f + 8.0f * px) {
    const float peak = min.x + w * 0.38f;
    const float y0 = min.y + 2.0f * px;
    const ImU32 lit = Col(ImVec4(1, 1, 1, 0.30f), alpha);
    const ImU32 off = Col(ImVec4(1, 1, 1, 0.0f), alpha);
    dl->AddRectFilledMultiColor(ImVec2(min.x + inset, y0), ImVec2(peak, y0 + hair), off, lit, lit, off);
    dl->AddRectFilledMultiColor(ImVec2(peak, y0), ImVec2(max.x - inset, y0 + hair), lit, off, off, lit);
  }
}

}  // namespace

void DrawGlass(ImDrawList* dl, ImVec2 min, ImVec2 max, float alpha, ImVec4 tint, float rounding,
               float depth) {
  Glass(dl, min, max, alpha, tint, rounding, depth, 0.0f);
}

void DrawCard(ImDrawList* dl, ImVec2 min, ImVec2 max, float alpha, ImVec4 tint, float rounding) {
  Glass(dl, min, max, alpha, tint, rounding, 1.0f, 0.0f);
}

void DrawSheet(ImDrawList* dl, ImVec2 min, ImVec2 max, float alpha, float rounding) {
  const Theme& t = g_theme;
  // The accent at the usual 22% reads maroon over a whole sheet when it's red, so a sheet takes
  // it halfway to the glass's own colour.
  const ImVec4 tint = Mix(t.accent, ImVec4(t.surface.x, t.surface.y, t.surface.z, 1), 0.5f);
  // Text over the game's own text must read, so a sheet is denser than a card: dense smoke under
  // clear glass, and a little over the frost (which thins the body to let the blur's colour in,
  // leaving dim text faint over a bright scene). The smoke goes under the body, so the sheet's
  // rim and lens line are as bright as any card's.
  Glass(dl, min, max, alpha, ImVec4(tint.x, tint.y, tint.z, 1.0f), rounding, 1.0f,
        g_backdrop_available ? 0.30f : 0.86f);
}

void DrawChip(ImDrawList* dl, ImVec2 min, ImVec2 max, float alpha, float strength, float rounding,
              ImVec4 tint) {
  if (rounding < 0) {
    rounding = (max.y - min.y) * 0.5f;
  }
  rounding = std::min(rounding, (max.y - min.y) * 0.5f);
  if (tint.w > 0.0f) {
    FillRoundedGradient(dl, min, max, rounding, alpha, [&](float) { return tint; });
  }
  FillRoundedGradient(dl, min, max, rounding, alpha, [&](float y) {
    return ImVec4(1, 1, 1, (0.045f + 0.05f * (1.0f - y)) * strength);
  });
  StrokeRoundedGradient(dl, min, max, rounding, std::max(1.0f, g_scale), alpha, [&](float x, float y) {
    return ImVec4(1, 1, 1, RimLight(x, y) * 0.62f * std::min(strength, 1.8f));
  });
}

void DrawGlint(ImDrawList* dl, ImVec2 min, ImVec2 max, ImVec2 at, float radius, float strength,
               float rounding) {
  rounding = ShapeRounding(min, max, rounding);
  FillRadialInRounded(dl, at, radius, ImVec4(1, 1, 1, 0.12f * strength), min, max, rounding, 1.0f);
}

void DrawRing(ImDrawList* dl, ImVec2 center, float radius, float thickness, float fraction,
              ImVec4 color, float alpha) {
  const Theme& t = g_theme;
  dl->AddCircle(center, radius, Col(t.hairline, alpha * 1.4f), 64, thickness);
  fraction = Clamp01(fraction);
  if (fraction <= 0.0f) {
    return;
  }
  const float a0 = -kPi * 0.5f;
  const float a1 = a0 + kPi * 2.0f * fraction;
  const int segments = std::max(8, int(64 * fraction));
  // A soft glow under the arc, brightest on it and fading to nothing either side (one blended
  // strip: a wide flat stroke would show its hard edges).
  {
    const float reach = thickness * 1.6f;
    const ImU32 lit = Col(ImVec4(color.x, color.y, color.z, 0.22f), alpha);
    const ImU32 clear = Transparent(lit);
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    const int n = segments + 1;
    dl->PrimReserve(segments * 12, n * 3);
    const unsigned int base = dl->_VtxCurrentIdx;
    const float radii[3] = {radius - reach, radius, radius + reach};
    for (int ring = 0; ring < 3; ++ring) {
      for (int i = 0; i < n; ++i) {
        const float a = a0 + (a1 - a0) * float(i) / float(segments);
        dl->PrimWriteVtx(ImVec2(center.x + std::cos(a) * radii[ring], center.y + std::sin(a) * radii[ring]),
                         uv, ring == 1 ? lit : clear);
      }
    }
    for (int ring = 0; ring < 2; ++ring) {
      for (int i = 0; i < segments; ++i) {
        const unsigned int p = base + unsigned(ring * n + i), q = p + unsigned(n);
        dl->PrimWriteIdx(ImDrawIdx(p));
        dl->PrimWriteIdx(ImDrawIdx(q));
        dl->PrimWriteIdx(ImDrawIdx(q + 1));
        dl->PrimWriteIdx(ImDrawIdx(p));
        dl->PrimWriteIdx(ImDrawIdx(q + 1));
        dl->PrimWriteIdx(ImDrawIdx(p + 1));
      }
    }
  }
  dl->PathArcTo(center, radius, a0, a1, segments);
  dl->PathStroke(Col(color, alpha), 0, thickness);
  // Round caps.
  if (fraction < 1.0f) {
    for (const float a : {a0, a1}) {
      dl->AddCircleFilled(ImVec2(center.x + std::cos(a) * radius, center.y + std::sin(a) * radius),
                          thickness * 0.5f, Col(color, alpha), 12);
    }
  }
}

void DrawCheck(ImDrawList* dl, ImVec2 c, float size, ImU32 color, float thickness) {
  const ImVec2 points[] = {
      ImVec2(c.x - size * 0.42f, c.y + size * 0.02f),
      ImVec2(c.x - size * 0.12f, c.y + size * 0.32f),
      ImVec2(c.x + size * 0.44f, c.y - size * 0.30f),
  };
  dl->AddPolyline(points, 3, color, 0, thickness);
}

void DrawLock(ImDrawList* dl, ImVec2 c, float size, ImU32 color) {
  const float w = size * 0.72f;
  const float h = size * 0.52f;
  const ImVec2 a(c.x - w * 0.5f, c.y - h * 0.5f + size * 0.16f);
  dl->AddRectFilled(a, ImVec2(a.x + w, a.y + h), color, size * 0.1f);
  const float r = w * 0.32f;
  dl->PathArcTo(ImVec2(c.x, a.y), r, kPi, kPi * 2.0f, 12);
  dl->PathStroke(color, 0, std::max(1.2f, size * 0.13f));
}

void DrawCross(ImDrawList* dl, ImVec2 c, float size, ImU32 color, float thickness) {
  const float h = size * 0.5f;
  dl->AddLine(ImVec2(c.x - h, c.y - h), ImVec2(c.x + h, c.y + h), color, thickness);
  dl->AddLine(ImVec2(c.x - h, c.y + h), ImVec2(c.x + h, c.y - h), color, thickness);
}

void DrawBadge(ImDrawList* dl, ImVec2 c, float r, bool done, float alpha) {
  const Theme& t = g_theme;
  dl->AddCircleFilled(c, r + 2.0f, Col(ImVec4(0.05f, 0.06f, 0.08f, 0.9f), alpha), 24);
  if (done) {
    dl->AddCircleFilled(c, r, Col(t.accent, alpha), 24);
    DrawCheck(dl, c, r * 1.05f, Col(OnAccent(t.accent), alpha), std::max(1.5f, r * 0.24f));
  } else {
    dl->AddCircleFilled(c, r, Col(t.raised, alpha), 24);
    DrawLock(dl, c, r * 1.1f, Col(t.text_faint, alpha));
  }
}

void DrawIcon(ImDrawList* dl, IconTexture texture, ImVec2 min, float size, float alpha,
              float grey) {
  const Theme& t = g_theme;
  const ImVec2 max(min.x + size, min.y + size);
  const float rounding = size * 0.25f;
  if (!HasTexture(texture)) {
    dl->AddRectFilled(min, max, Col(t.raised, alpha), rounding);
    return;
  }
  const float tint = 1.0f - 0.62f * Clamp01(grey);
  dl->AddImageRounded(texture, min, max, ImVec2(0, 0), ImVec2(1, 1),
                      Col(ImVec4(tint, tint, tint * 1.03f, 1.0f), alpha), rounding);
  // The icon sits under the same light as the glass around it.
  StrokeRoundedGradient(dl, min, max, rounding, 1.0f, alpha, [&](float x, float y) {
    return ImVec4(1, 1, 1, RimLight(x, y) * 0.7f);
  });
}

void DrawSheen(ImDrawList* dl, ImVec2 min, ImVec2 max, float t, float strength, float rounding) {
  if (t <= 0.0f || t >= 1.0f) {
    return;
  }
  const float band = (max.x - min.x) * 0.28f;
  const float cx = min.x - band + (max.x - min.x + band * 2.0f) * EaseOutCubic(t);
  const float a = strength * std::sin(t * kPi);
  const ImU32 clear = Col(ImVec4(1, 1, 1, 0));
  const ImU32 lit = Col(ImVec4(1, 1, 1, a));
  rounding = ShapeRounding(min, max, rounding);
  FillBandInRounded(dl, cx - band, cx, clear, lit, min, max, rounding);
  FillBandInRounded(dl, cx, cx + band, lit, clear, min, max, rounding);
}

}  // namespace dock
