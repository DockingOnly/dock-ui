// Dock UI primitives. See dock_ui.h.

#include <dock/dock_ui.h>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <functional>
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
void SetTheme(Theme theme) { g_theme = std::move(theme); }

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

constexpr float kCapPadX = 6.0f;
constexpr float kCapGap = 6.0f;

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

float CapWidth(std::string_view label) {
  return MeasureText(Font::kCaption, label).x + kCapPadX * 2 * g_scale;
}

}  // namespace

float RichLineWidth(Font font, std::string_view line) {
  float width = 0.0f;
  SplitRich(
      line, [&](std::string_view t) { width += MeasureText(font, t).x; },

      [&](std::string_view k) { width += CapWidth(k) + kCapGap * g_scale; });
  return width;
}

void DrawRichLine(ImDrawList* dl, Font font, ImVec2 pos, float alpha, std::string_view line) {
  const Theme& t = g_theme;
  const float line_h = FontSize(font) * 1.3f;
  float x = pos.x;
  SplitRich(
      line,
      [&](std::string_view text) {
        DrawLabel(dl, font, ImVec2(x, pos.y), Col(t.text, alpha), text);
        x += MeasureText(font, text).x;
      },
      [&](std::string_view key) {
        const float w = CapWidth(key);
        const float h = FontSize(Font::kCaption) + 9.0f * g_scale;
        const ImVec2 a(x, pos.y + (line_h - h) * 0.5f - g_scale);
        const ImVec2 b(x + w, a.y + h);
        // A key cap: a small glass chip.
        DrawChip(dl, a, b, alpha, 1.4f, 7.0f * g_scale);
        const ImVec2 size = MeasureText(Font::kCaption, key);
        DrawLabel(dl, Font::kCaption, ImVec2(a.x + (w - size.x) * 0.5f, a.y + (h - size.y) * 0.5f),
                 Col(t.text, alpha), key);
        x += w + kCapGap * g_scale;
      });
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

void CirclePoints(ImVec2 center, float radius, std::vector<ImVec2>& out) {
  out.clear();
  constexpr int kSteps = 48;
  for (int s = 0; s < kSteps; ++s) {
    const float a = kPi * 2.0f * float(s) / float(kSteps);
    out.emplace_back(center.x + std::cos(a) * radius, center.y + std::sin(a) * radius);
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

// A circle filled with `color`, cut to the rounded rectangle.
void FillCircleInRounded(ImDrawList* dl, ImVec2 center, float radius, ImVec2 min, ImVec2 max,
                         float rounding, ImU32 color) {
  static thread_local std::vector<ImVec2> shape, clip;
  CirclePoints(center, radius, shape);
  RoundedRectPoints(min, max, rounding, clip);
  ClipConvex(shape, clip);
  if (shape.size() >= 3) {
    dl->AddConvexPolyFilled(shape.data(), int(shape.size()), color);
  }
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

// A rounded rect filled with a vertical gradient: the shape is drawn in horizontal strips, each
// clipped to its band, so the corners stay round (ImGui's gradient fill has square corners).
void FillRoundedGradient(ImDrawList* dl, ImVec2 min, ImVec2 max, float rounding, int strips,
                         const std::function<ImU32(float)>& color_at) {
  const float h = max.y - min.y;
  for (int i = 0; i < strips; ++i) {
    const float y0 = min.y + h * float(i) / float(strips);
    const float y1 = min.y + h * float(i + 1) / float(strips);
    dl->PushClipRect(ImVec2(min.x - 1, y0), ImVec2(max.x + 1, y1), true);
    dl->AddRectFilled(min, max, color_at((float(i) + 0.5f) / float(strips)), rounding);
    dl->PopClipRect();
  }
}

// An outline whose colour varies over the shape (`color_at(x, y)`, both 0-1 from the top left):
// drawn once per cell of a small grid, each clipped to its cell.
void StrokeRoundedField(ImDrawList* dl, ImVec2 min, ImVec2 max, float rounding, float thickness,
                        int cols, int rows, const std::function<ImU32(float, float)>& color_at) {
  const float w = max.x - min.x;
  const float h = max.y - min.y;
  for (int r = 0; r < rows; ++r) {
    // Only the edge cells hold any outline; skip the middle of the shape.
    for (int c = 0; c < cols; ++c) {
      const bool edge = r == 0 || r == rows - 1 || c == 0 || c == cols - 1;
      if (!edge) continue;
      const float x0 = min.x + w * float(c) / float(cols);
      const float x1 = min.x + w * float(c + 1) / float(cols);
      const float y0 = min.y + h * float(r) / float(rows);
      const float y1 = min.y + h * float(r + 1) / float(rows);
      dl->PushClipRect(ImVec2(c == 0 ? x0 - 2 : x0, r == 0 ? y0 - 2 : y0),
                       ImVec2(c == cols - 1 ? x1 + 2 : x1, r == rows - 1 ? y1 + 2 : y1), true);
      dl->AddRect(min, max, color_at((float(c) + 0.5f) / float(cols), (float(r) + 0.5f) / float(rows)),
                  rounding, 0, thickness);
      dl->PopClipRect();
    }
  }
}

// How much light the rim catches at (x, y): the light comes from the top left, and a little
// bounces back in at the bottom right where the glass curves away.
float RimLight(float x, float y) {
  const float d = (x * 0.55f + y) / 1.55f;
  return 0.07f + 0.43f * (1.0f - Smooth(0.0f, 0.6f, d)) + 0.17f * Smooth(0.72f, 1.0f, d);
}

}  // namespace

void DrawGlass(ImDrawList* dl, ImVec2 min, ImVec2 max, float alpha, ImVec4 tint, float rounding,
               float depth) {
  const Theme& t = g_theme;
  if (rounding < 0) {
    rounding = t.rounding;
  }
  rounding = std::min(rounding, (max.y - min.y) * 0.5f);
  const float w = max.x - min.x;
  const float h = max.y - min.y;
  const int strips = std::clamp(int(h / 6.0f), 6, 24);
  const float tw = tint.w > 0.0f ? 0.22f : 0.0f;
  // Only the outermost glass frosts the screen: glass inside glass shows the glass under it.
  const bool frosted = depth > 0.0f && g_backdrop;
  ImVec4 body = Mix(t.surface, ImVec4(tint.x, tint.y, tint.z, t.surface.w), tw);
  if (frosted && g_backdrop_available) {
    // The blur already softens what's behind, so the smoke can be thinner and let its colour in.
    body.w *= 0.75f;
  }

  if (depth > 0.0f) {
    // Many faint layers rather than a few strong ones, so no contour lines show; a tight
    // contact shadow under the edge, then a wide soft one.
    for (int i = 0; i < 12; ++i) {
      const float e = float(i) * 1.7f;
      dl->AddRectFilled(ImVec2(min.x - e, min.y - e + 7), ImVec2(max.x + e, max.y + e + 7),
                        Col(ImVec4(0, 0, 0, 0.009f * depth), alpha), rounding + e);
    }
    dl->AddRectFilled(ImVec2(min.x + 1, min.y + 2), ImVec2(max.x - 1, max.y + 2),
                      Col(ImVec4(0, 0, 0, 0.12f * depth), alpha), rounding);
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
  // Body: smoked glass, lighter at the top where it catches the light.
  FillRoundedGradient(dl, min, max, rounding, strips, [&](float y) {
    const float gloss = 0.11f * (1.0f - Smooth(0.0f, 0.55f, y));
    const float bounce = 0.04f * Smooth(0.7f, 1.0f, y);
    const ImVec4 c = Mix(body, ImVec4(1, 1, 1, body.w), gloss + bounce);
    return Col(ImVec4(c.x, c.y, c.z, body.w + gloss * 0.5f), alpha);
  });
  // A tint glow pooled in the top-left corner, under the rim.
  if (tw > 0.0f) {
    const float r = std::min(w, h) * 0.9f;
    const ImVec2 c(min.x + r * 0.35f, min.y + r * 0.25f);
    for (int i = 0; i < 8; ++i) {
      FillCircleInRounded(dl, c, r * (1.0f - float(i) / 8.0f), min, max, rounding,
                          Col(ImVec4(tint.x, tint.y, tint.z, 0.018f), alpha));
    }
  }

  // Specular rim, lit from the top left; then a faint inner rim that gives the edge thickness.
  const ImVec4 rim = Mix(ImVec4(1, 1, 1, 1), ImVec4(tint.x, tint.y, tint.z, 1), tw * 1.4f);
  const int cols = std::clamp(int(w / 40.0f), 4, 10);
  const int rows = std::clamp(int(h / 14.0f), 4, 10);
  StrokeRoundedField(dl, min, max, rounding, 1.0f, cols, rows, [&](float x, float y) {
    return Col(ImVec4(rim.x, rim.y, rim.z, RimLight(x, y)), alpha);
  });
  StrokeRoundedField(dl, ImVec2(min.x + 1.5f, min.y + 1.5f), ImVec2(max.x - 1.5f, max.y - 1.5f),
                     std::max(0.0f, rounding - 1.5f), 1.0f, cols, rows, [&](float x, float y) {
                       return Col(ImVec4(1, 1, 1, RimLight(x, y) * 0.22f), alpha);
                     });

  // The lens line just inside the top edge, brightest left of centre.
  const float inset = rounding * 0.8f;
  if (w > inset * 2.0f + 8.0f) {
    const float peak = min.x + w * 0.38f;
    const ImU32 lit = Col(ImVec4(1, 1, 1, 0.30f), alpha);
    const ImU32 off = Col(ImVec4(1, 1, 1, 0.0f), alpha);
    dl->AddRectFilledMultiColor(ImVec2(min.x + inset, min.y + 2.0f), ImVec2(peak, min.y + 3.0f), off,
                                lit, lit, off);
    dl->AddRectFilledMultiColor(ImVec2(peak, min.y + 2.0f), ImVec2(max.x - inset, min.y + 3.0f), lit,
                                off, off, lit);
  }
}

void DrawCard(ImDrawList* dl, ImVec2 min, ImVec2 max, float alpha, ImVec4 tint, float rounding) {
  DrawGlass(dl, min, max, alpha, tint, rounding, 1.0f);
}

void DrawChip(ImDrawList* dl, ImVec2 min, ImVec2 max, float alpha, float strength, float rounding) {
  if (rounding < 0) {
    rounding = (max.y - min.y) * 0.5f;
  }
  rounding = std::min(rounding, (max.y - min.y) * 0.5f);
  const int strips = std::clamp(int((max.y - min.y) / 6.0f), 4, 14);
  FillRoundedGradient(dl, min, max, rounding, strips, [&](float y) {
    return Col(ImVec4(1, 1, 1, (0.045f + 0.05f * (1.0f - y)) * strength), alpha);
  });
  const int cols = std::clamp(int((max.x - min.x) / 50.0f), 3, 8);
  StrokeRoundedField(dl, min, max, rounding, 1.0f, cols, 3, [&](float x, float y) {
    return Col(ImVec4(1, 1, 1, RimLight(x, y) * 0.62f * std::min(strength, 1.8f)), alpha);
  });
}

void DrawGlint(ImDrawList* dl, ImVec2 min, ImVec2 max, ImVec2 at, float radius, float strength,
               float rounding) {
  rounding = ShapeRounding(min, max, rounding);
  for (int i = 0; i < 10; ++i) {
    FillCircleInRounded(dl, at, radius * (1.0f - float(i) / 10.0f), min, max, rounding,
                        Col(ImVec4(1, 1, 1, 0.012f * strength)));
  }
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
  // Glow under the arc.
  dl->PathArcTo(center, radius, a0, a1, segments);
  dl->PathStroke(Col(ImVec4(color.x, color.y, color.z, 0.16f), alpha), 0, thickness * 2.6f);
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

void DrawIcon(ImDrawList* dl, ImTextureID texture, ImVec2 min, float size, float alpha,
              float grey) {
  const Theme& t = g_theme;
  const ImVec2 max(min.x + size, min.y + size);
  const float rounding = size * 0.25f;
  if (!texture) {
    dl->AddRectFilled(min, max, Col(t.raised, alpha), rounding);
    return;
  }
  const float tint = 1.0f - 0.62f * Clamp01(grey);
  dl->AddImageRounded(texture, min, max, ImVec2(0, 0), ImVec2(1, 1),
                      Col(ImVec4(tint, tint, tint * 1.03f, 1.0f), alpha), rounding);
  // The icon sits under the same light as the glass around it.
  StrokeRoundedField(dl, min, max, rounding, 1.0f, 3, 3, [&](float x, float y) {
    return Col(ImVec4(1, 1, 1, RimLight(x, y) * 0.7f), alpha);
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
