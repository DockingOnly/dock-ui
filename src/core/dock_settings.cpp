// Dock UI settings sheet. See dock_settings.h.
//
// Drawn the way NHL Legacy's F1 menu first drew it (the look was tuned there, over the game's
// title screen and live play), and lifted here so every game gets it by describing its rows.

#include <dock/dock_settings.h>

#include <dock/dock_pad.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <deque>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>

#include <dock/dock_ui.h>

namespace dock {
namespace {

// Units are pixels at 1080p; the sheet multiplies them by its scale.
constexpr float kPad = 32.0f;
constexpr float kHeader = 116.0f;
constexpr float kTabsH = 36.0f;
constexpr float kTabsGap = 20.0f;
constexpr float kRowH = 54.0f;
constexpr float kRowGap = 8.0f;
constexpr float kHelpGap = 18.0f;
constexpr float kHelpLines = 4.0f;  // the most help lines; longer help is cut
constexpr float kFooter = 58.0f;
constexpr float kValueW = 330.0f;
constexpr float kRounding = 32.0f;
constexpr float kRowRounding = 18.0f;
constexpr float kThumbWash = 0.14f;  // the accent in a selected tab's thumb

// Motion (STYLE.md): arrive with a spring, leave with ease-in, faster.
constexpr float kExit = 0.2f;
constexpr float kGlide = 14.0f;     // tabs and scrolling ease toward their target at this rate
constexpr float kConfirm = 3.0f;    // Restore defaults waits this long for its second press
constexpr float kKeepSeconds = 15.0f;  // a risky display change goes back unless kept in time

// Controller feel: stick tilt that counts as a press, and the hold repeat.
constexpr int kStickPress = 16000;
constexpr float kRepeatDelay = 0.35f;
constexpr float kRepeatEvery = 0.08f;

constexpr const char* kUpDown = "\xE2\x86\x91\xE2\x86\x93";
constexpr const char* kLeftRight = "\xE2\x86\x90\xE2\x86\x92";

// A key went down this frame, or is repeating. Read from the raw key state: ImGui's navigation
// owns the arrows and the D-pad, so IsKeyPressed doesn't report them to a window without nav.
// Public API only (io.KeysData): a host's ImGui may not export its internals.
bool Pressed(ImGuiKey key) {
  if (key < ImGuiKey_NamedKey_BEGIN || key >= ImGuiKey_NamedKey_END) {
    return false;
  }
  const ImGuiIO& io = ImGui::GetIO();
  const ImGuiKeyData& data = io.KeysData[key - ImGuiKey_NamedKey_BEGIN];
  if (!data.Down) {
    return false;
  }
  const float t = data.DownDuration, prev = t - io.DeltaTime;
  if (t == 0.0f) return true;  // went down this frame
  if (t <= io.KeyRepeatDelay || io.KeyRepeatRate <= 0.0f) return false;
  // One repeat each time the held time crosses delay + n * rate.
  const int now = int((t - io.KeyRepeatDelay) / io.KeyRepeatRate);
  const int before = int((prev - io.KeyRepeatDelay) / io.KeyRepeatRate);
  return prev < io.KeyRepeatDelay || now > before;
}

// Keys that mean one thing; ImGuiKey_None ends the list early.
struct Bind {
  ImGuiKey keys[3];
  SheetInput input;
};

bool AnyPressed(const ImGuiKey (&keys)[3]) {
  bool hit = false;
  for (ImGuiKey k : keys) {
    hit = (k != ImGuiKey_None && Pressed(k)) || hit;
  }
  return hit;
}

// The value each restart-only row had when this process first showed it: a row whose value
// differs has a change waiting for the next start. Process-wide, since the host may make a new
// sheet each time its menu opens; a restart clears it, which is the point.
std::vector<std::pair<std::string, int>>& LaunchValues() {
  static std::vector<std::pair<std::string, int>> values;
  return values;
}
std::string RowKey(const SettingRow& r) { return r.section + "\x1F" + r.label; }

}  // namespace

struct SettingsSheet::State {
  struct Section {
    std::string name;
    std::vector<int> rows;  // indexes into rows
  };

  SettingsSheetOptions o;
  std::vector<SettingRow> rows;
  std::vector<Section> sections;
  int sec = 0;  // the section shown
  int row = 0;  // the focused row, within the section
  int last_row = -1;  // the row scrolled into view last
  float s = 1.0f;     // pixels per unit this frame
  float in = 1.0f;    // the content's fade (in, and out while closing)
  float opened = -1.0f;
  float last_frame = -1.0f;
  float tab_x = -1.0f, tab_w = 0.0f;   // the selected tab's chip, gliding (units from the left)
  float height = -1.0f;  // the sheet's height in units, gliding to fit the section shown
  float scroll = 0.0f, scroll_to = 0.0f;  // the list's scroll, units
  float confirm_until = 0.0f;
  // A risky display change waiting to be kept: its row, the value to go back to, and when.
  int keep_row = -1;
  int keep_prev = -1;
  float keep_until = 0.0f;
  // A change that waits for the next start was just made: the footer offers to restart now.
  bool restart_ask = false;
  bool restarting = false;
  bool closing = false;
  float closed_at = -1.0f;
  bool just_opened = false;
  bool pad_hints = false;
  std::string status;
  std::deque<SheetInput> sent;
  // The host's pad: what it held last frame (all at first, so a held button doesn't act), and
  // when a held direction repeats.
  PadState pad;
  uint16_t pad_last = 0xFFFF;
  float pad_repeat_at = 0.0f;
  bool chord_down = true;
  // A key row listening for its new key (an index into rows), or -1.
  int listening = -1;
  float listen_since = 0.0f;

  // --- Model -------------------------------------------------------------------------------------

  static bool IsKeyRow(const SettingRow& r) { return r.choices.empty() && bool(r.keys); }
  bool Listening() const { return listening >= 0 && listening < int(rows.size()); }

  void Listen(int index) {
    SettingRow& r = rows[index];
    if (Locked(r) || !r.listen.begin || !r.listen.poll) return;
    listening = index;
    listen_since = float(ImGui::GetTime());
    status.clear();
    r.listen.begin();
  }
  // Stops listening without a key (closing, B on the controller).
  void StopListening(const char* why) {
    if (!Listening()) return;
    const int index = listening;
    listening = -1;
    if (rows[index].listen.end) rows[index].listen.end();
    status = why;
  }
  // Every frame while listening: the host reads the key. The sheet's own keys wait meanwhile.
  void PollListen() {
    const uint16_t held = pad.connected ? pad.buttons : 0;
    const uint16_t down = held & ~pad_last;
    pad_last = held;
    if (down & PadState::kB) {
      pad_hints = true;
      StopListening("Not changed");
      return;
    }
    std::string message;
    const ListenResult result = rows[listening].listen.poll(pad, &message);
    if (result == ListenResult::kWaiting) return;
    const int index = listening;
    listening = -1;
    if (rows[index].listen.end) rows[index].listen.end();
    status = !message.empty() ? message : result == ListenResult::kCanceled ? "Not changed" : "";
    pad_last = 0xFFFF;  // a button that was bound acts only once let go
  }

  const SettingRow* Focused() const {
    if (sections.empty()) return nullptr;
    const Section& sc = sections[sec];
    return row >= 0 && row < int(sc.rows.size()) ? &rows[sc.rows[row]] : nullptr;
  }

  static bool Locked(const SettingRow& r) { return r.locked && r.locked(); }
  bool Keeping() const { return keep_row >= 0; }

  // Changes that wait for the next start: rows whose value moved since launch.
  bool Pending(const SettingRow& r) const {
    if (!r.next_start || r.choices.empty()) return false;
    const std::string key = RowKey(r);
    for (const auto& [k, v] : LaunchValues()) {
      if (k != key) continue;
      const int now = Current(r);
      return now != v && (!r.restart_if || r.restart_if(v, now));
    }
    return false;
  }
  int PendingCount() const {
    int n = 0;
    for (const SettingRow& r : rows) n += Pending(r) ? 1 : 0;
    return n;
  }
  void NoteLaunchValues() {
    auto& values = LaunchValues();
    for (const SettingRow& r : rows) {
      if (!r.next_start || r.choices.empty()) continue;
      const std::string key = RowKey(r);
      if (std::none_of(values.begin(), values.end(), [&](const auto& kv) { return kv.first == key; })) {
        values.emplace_back(key, Current(r));
      }
    }
  }

  // The risky change is fine: keep it.
  void Keep() {
    keep_row = -1;
    status.clear();
  }
  // Puts the risky change back (no answer in time, B, Esc, or the sheet closing).
  void Revert(const char* why) {
    if (!Keeping()) return;
    const int index = keep_row;
    const int prev = keep_prev;
    keep_row = -1;
    if (index < int(rows.size()) && rows[index].choose && prev >= 0 &&
        prev < int(rows[index].choices.size())) {
      const std::string error = rows[index].choose(prev);
      status = error.empty() ? std::string(why) : error;
    }
  }
  static int Current(const SettingRow& r) {
    const int n = int(r.choices.size());
    const int c = r.current ? r.current() : -1;
    return c >= 0 && c < n ? c : -1;
  }

  // Left and right stop at the ends (a volume shouldn't jump from 0 to 200%); A, Enter and a
  // click on the value go round.
  void Step(int index, int delta, bool wrap) {
    // While a display change waits to be kept, only that row can change (to try another value).
    if (Keeping() && index != keep_row) return;
    SettingRow& r = rows[index];
    confirm_until = 0.0f;
    if (IsKeyRow(r)) {
      // A key row listens for its new key on a press, not on left or right.
      if (wrap) Listen(index);
      return;
    }
    if (r.choices.empty()) {
      if (r.press) r.press();
      return;
    }
    if (Locked(r) || !r.choose) return;
    const int n = int(r.choices.size());
    const int cur = Current(r);
    int next;
    if (cur < 0) {
      next = delta > 0 ? 0 : n - 1;
    } else if (wrap) {
      next = ((cur + delta) % n + n) % n;
    } else {
      next = std::clamp(cur + delta, 0, n - 1);
    }
    if (next == cur) return;
    status = r.choose(next);
    // A display change that could leave the screen black or unreadable goes back by itself
    // unless the player keeps it. Trying more values keeps the first one to go back to.
    if (r.confirm && status.empty() && cur >= 0) {
      if (!Keeping()) keep_prev = cur;
      keep_row = index;
      keep_until = float(ImGui::GetTime()) + kKeepSeconds;
      if (next == keep_prev) keep_row = -1;  // back where it started: nothing to keep
    }
    // A change for the next start: offer to restart now. Changing it back takes the offer away.
    if (o.restart && r.next_start && status.empty()) restart_ask = PendingCount() > 0;
  }

  bool Asking() const { return restart_ask && !restarting && o.restart && PendingCount() > 0; }
  // The footer's Restart now button: shown while changes wait, unless a question has the footer.
  bool CanRestart() const { return o.restart && !restarting && !Keeping() && PendingCount() > 0; }
  void Restart() {
    if (restarting || !o.restart) return;
    restarting = true;
    restart_ask = false;
    status = "Restarting...";
    o.restart();
  }

  void RestoreDefaults() {
    if (!o.restore_defaults || Keeping()) return;
    const float now = float(ImGui::GetTime());
    if (now >= confirm_until) {
      confirm_until = now + kConfirm;
      status.clear();
      return;
    }
    confirm_until = 0.0f;
    status = o.restore_defaults();
  }

  void SelectSection(int index) {
    if (sections.empty() || Keeping()) return;
    index = ((index % int(sections.size())) + int(sections.size())) % int(sections.size());
    if (index == sec) return;
    sec = index;
    row = 0;
    last_row = -1;
    scroll = scroll_to = 0.0f;
    confirm_until = 0.0f;
  }

  void Rebuild(std::vector<SettingRow> next) {
    std::string keep_section, keep_label;
    if (!sections.empty()) {
      keep_section = sections[sec].name;
      if (const SettingRow* f = Focused()) keep_label = f->label;
    }
    // A change waiting to be kept stays waiting, on the same row in the new list.
    const std::string waiting = Keeping() ? RowKey(rows[keep_row]) : std::string();
    rows = std::move(next);
    sections.clear();
    for (int i = 0; i < int(rows.size()); ++i) {
      auto it = std::find_if(sections.begin(), sections.end(),
                             [&](const Section& sc) { return sc.name == rows[i].section; });
      if (it == sections.end()) {
        sections.push_back({rows[i].section, {}});
        it = sections.end() - 1;
      }
      it->rows.push_back(i);
    }
    NoteLaunchValues();
    keep_row = -1;
    for (int i = 0; i < int(rows.size()) && !waiting.empty(); ++i) {
      if (RowKey(rows[i]) == waiting) keep_row = i;
    }
    sec = 0;
    row = 0;
    for (int i = 0; i < int(sections.size()); ++i) {
      if (sections[i].name != keep_section) continue;
      sec = i;
      for (int k = 0; k < int(sections[i].rows.size()); ++k) {
        if (rows[sections[i].rows[k]].label == keep_label) row = k;
      }
    }
  }

  // --- Input -------------------------------------------------------------------------------------

  void Handle(SheetInput in, bool from_pad) {
    if (from_pad) pad_hints = true;
    // Waiting for a display change to be kept: A / Enter keep it, B / Esc put it back, and left
    // or right try another value. Nothing else, so a stray press can't wander off.
    if (Keeping()) {
      if (in == SheetInput::kAccept) Keep();
      if (in == SheetInput::kClose) Revert("Put back as it was");
      if (in == SheetInput::kLeft || in == SheetInput::kRight) {
        for (int k = 0; k < int(sections[sec].rows.size()); ++k) {
          if (sections[sec].rows[k] == keep_row) row = k;
        }
        Step(keep_row, in == SheetInput::kLeft ? -1 : +1, false);
      }
      return;
    }
    // Offering to restart: A / Enter restarts, B / Esc is "later". Moving on (another row or
    // section) is "later" too; left and right on the row try another value and keep the offer.
    if (Asking()) {
      if (in == SheetInput::kAccept) {
        Restart();
        return;
      }
      if (in == SheetInput::kClose) {
        restart_ask = false;
        return;
      }
      if (in != SheetInput::kLeft && in != SheetInput::kRight) restart_ask = false;
    }
    if (restarting) return;
    if (sections.empty()) {
      if (in == SheetInput::kClose) Close();
      return;
    }
    const Section& sc = sections[sec];
    const int n = int(sc.rows.size());
    switch (in) {
      case SheetInput::kUp:
        if (n) row = (row - 1 + n) % n;
        break;
      case SheetInput::kDown:
        if (n) row = (row + 1) % n;
        break;
      case SheetInput::kLeft:
      case SheetInput::kRight:
        if (const SettingRow* f = Focused(); f && !f->choices.empty()) {
          Step(sc.rows[row], in == SheetInput::kLeft ? -1 : +1, false);
        }
        break;
      case SheetInput::kAccept:
        if (Focused()) Step(sc.rows[row], +1, true);
        break;
      case SheetInput::kPrevSection:
        SelectSection(sec - 1);
        break;
      case SheetInput::kNextSection:
        SelectSection(sec + 1);
        break;
      case SheetInput::kDefaults:
        RestoreDefaults();
        break;
      case SheetInput::kRestart:
        if (CanRestart()) Restart();
        break;
      case SheetInput::kClose:
        Close();
        break;
    }
  }

  void HandleKeys(ImGuiIO& io) {
    using I = SheetInput;
    constexpr ImGuiKey N = ImGuiKey_None;
    // A key row listening: every key is the host's to read. A script's close still cancels.
    // ImGui holds the keyboard meanwhile, so a host's hotkeys (an overlay's key) can be bound
    // instead of firing.
    if (Listening()) {
      ImGui::SetNextFrameWantCaptureKeyboard(true);
      while (!sent.empty() && Listening()) {
        const SheetInput in = sent.front();
        sent.pop_front();
        if (in == I::kClose) StopListening("Not changed");
      }
      if (Listening()) PollListen();
      return;
    }
    // Delete or Backspace unbinds the focused key row.
    if (Pressed(ImGuiKey_Delete) || Pressed(ImGuiKey_Backspace)) {
      if (SettingRow* f = const_cast<SettingRow*>(Focused());
          f && IsKeyRow(*f) && f->listen.clear && !Locked(*f) && !Keeping()) {
        pad_hints = false;
        status = f->listen.clear();
      }
    }
    // The keyboard.
    const bool shift = io.KeyShift;
    const Bind keys[] = {
        {{ImGuiKey_UpArrow, N, N}, I::kUp},
        {{ImGuiKey_DownArrow, N, N}, I::kDown},
        {{ImGuiKey_LeftArrow, N, N}, I::kLeft},
        {{ImGuiKey_RightArrow, N, N}, I::kRight},
        {{ImGuiKey_Enter, ImGuiKey_KeypadEnter, ImGuiKey_Space}, I::kAccept},
        {{ImGuiKey_PageUp, N, N}, I::kPrevSection},
        {{ImGuiKey_PageDown, N, N}, I::kNextSection},
        {{ImGuiKey_Escape, N, N}, I::kClose},
        {{ImGuiKey_R, N, N}, I::kRestart},
    };
    for (const Bind& b : keys) {
      if (AnyPressed(b.keys)) {
        pad_hints = false;
        Handle(b.input, false);
        if (closing) return;
      }
    }
    if (Pressed(ImGuiKey_Tab)) {
      pad_hints = false;
      Handle(shift ? I::kPrevSection : I::kNextSection, false);
    }

    // A controller ImGui has (its backend feeds the gamepad keys).
    if (io.BackendFlags & ImGuiBackendFlags_HasGamepad) {
      const Bind pad[] = {
          {{ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadLStickUp, N}, I::kUp},
          {{ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadLStickDown, N}, I::kDown},
          {{ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadLStickLeft, N}, I::kLeft},
          {{ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadLStickRight, N}, I::kRight},
          {{ImGuiKey_GamepadFaceDown, N, N}, I::kAccept},
          {{ImGuiKey_GamepadFaceRight, N, N}, I::kClose},
          {{ImGuiKey_GamepadFaceUp, N, N}, I::kDefaults},
          {{ImGuiKey_GamepadFaceLeft, N, N}, I::kRestart},
          {{ImGuiKey_GamepadL1, N, N}, I::kPrevSection},
          {{ImGuiKey_GamepadR1, N, N}, I::kNextSection},
      };
      for (const Bind& b : pad) {
        if (AnyPressed(b.keys)) {
          Handle(b.input, true);
          if (closing) return;
        }
      }
    }

    // A controller the host reads itself (SetPad).
    HandlePad();
    if (closing) return;

    // A script's presses.
    while (!sent.empty() && !closing) {
      const SheetInput in = sent.front();
      sent.pop_front();
      Handle(in, true);
    }
  }

  void HandlePad() {
    const float now = float(ImGui::GetTime());
    uint16_t held = pad.connected ? pad.buttons : 0;
    if (pad.connected) {
      // The left stick acts as the D-pad.
      if (pad.left_y > kStickPress) held |= PadState::kUp;
      if (pad.left_y < -kStickPress) held |= PadState::kDown;
      if (pad.left_x < -kStickPress) held |= PadState::kLeft;
      if (pad.left_x > kStickPress) held |= PadState::kRight;
    }
    // Buttons held when the sheet opened act only once let go.
    pad_last &= held;
    const uint16_t down = held & ~pad_last;
    if (down) pad_hints = true;  // any press, mapped or not, shows the controller's hints
    constexpr uint16_t kDirs = PadState::kUp | PadState::kDown | PadState::kLeft | PadState::kRight;
    uint16_t fire = down;
    if (held & kDirs) {
      if (down & kDirs) {
        pad_repeat_at = now + kRepeatDelay;
      } else if (now >= pad_repeat_at) {
        fire |= held & kDirs;
        pad_repeat_at = now + kRepeatEvery;
      }
    }
    pad_last = held;

    // Back and Start together close the sheet; the chord that opened it must be let go first.
    const bool chord = (held & PadState::kBack) && (held & PadState::kStart);
    if (o.pad_chord_closes && chord && !chord_down) {
      chord_down = true;
      Handle(SheetInput::kClose, true);
      return;
    }
    chord_down = chord;
    if (chord) return;

    using I = SheetInput;
    const std::pair<uint16_t, I> map[] = {
        {PadState::kUp, I::kUp},         {PadState::kDown, I::kDown},
        {PadState::kLeft, I::kLeft},     {PadState::kRight, I::kRight},
        {PadState::kA, I::kAccept},      {PadState::kB, I::kClose},
        {PadState::kY, I::kDefaults},    {PadState::kLB, I::kPrevSection},
        {PadState::kRB, I::kNextSection}, {PadState::kX, I::kRestart},
    };
    for (const auto& [bit, input] : map) {
      if (fire & bit) {
        Handle(input, true);
        if (closing) return;
      }
    }
  }

  void Close() {
    if (closing) return;
    StopListening("");
    Revert("Put back as it was");  // closed without keeping it: the safe choice
    closing = true;
    closed_at = -1.0f;  // taken at the next draw
    if (o.on_close) o.on_close();
  }

  // --- Drawing helpers ----------------------------------------------------------------------------

  float U(float units) const { return units * s; }

  void Text(ImDrawList* dl, Font f, ImVec2 p, const ImVec4& color, std::string_view t) const {
    DrawLabel(dl, f, p, Col(color, in), t);
  }

  // Body text wrapped at `wrap` pixels, cut to `max_h` with an ellipsis on the last line.
  void Wrapped(ImDrawList* dl, ImVec2 p, const ImVec4& color, std::string_view t, float wrap,
               float max_h) const {
    ImFont* font = GetFont(Font::kBody);
    const float size = FontSize(Font::kBody);
    const char* begin = t.data();
    const char* end = t.data() + t.size();
    float y = p.y;
    const float line_h = font->CalcTextSizeA(size, FLT_MAX, 0.0f, "Ag").y;
    while (begin < end && y + line_h <= p.y + max_h + 0.5f) {
      const char* cut = font->CalcWordWrapPosition(size, begin, end, wrap);
      if (cut == begin) cut = begin + 1;
      std::string_view line(begin, size_t(cut - begin));
      while (!line.empty() && line.back() == '\n') line.remove_suffix(1);
      const bool last = y + 2 * line_h > p.y + max_h + 0.5f && cut < end;
      const std::string shown = last ? FitText(Font::kBody, std::string(line) + "\xE2\x80\xA6 ", wrap)
                                     : std::string(line);
      Text(dl, Font::kBody, ImVec2(p.x, y), color, shown);
      y += line_h;
      begin = cut;
      while (begin < end && (*begin == ' ' || *begin == '\n')) ++begin;
    }
  }

  float WrappedHeight(std::string_view t, float wrap) const {
    return GetFont(Font::kBody)
        ->CalcTextSizeA(FontSize(Font::kBody), FLT_MAX, wrap, t.data(), t.data() + t.size())
        .y;
  }

  // A key cap ("Esc", the arrow pairs, "pad:B"); returns its width. The same caps as every
  // other Dock UI hint (dock::DrawKeyCap).
  float Cap(ImDrawList* dl, ImVec2 p, std::string_view key) const { return DrawKeyCap(dl, p, key, in); }
  float CapWidth(std::string_view key) const { return KeyCapWidth(key); }

  // An open arrowhead at `c` pointing along `dir` (a unit axis), `size` from tip to wings.
  void Chevron(ImDrawList* dl, ImVec2 c, ImVec2 dir, const ImVec4& color, float size,
               float thickness) const {
    const ImVec2 side(-dir.y, dir.x);
    const ImVec2 pts[] = {
        ImVec2(c.x - dir.x * size * 0.5f + side.x * size, c.y - dir.y * size * 0.5f + side.y * size),
        ImVec2(c.x + dir.x * size * 0.5f, c.y + dir.y * size * 0.5f),
        ImVec2(c.x - dir.x * size * 0.5f - side.x * size, c.y - dir.y * size * 0.5f - side.y * size)};
    dl->AddPolyline(pts, 3, Col(color, in), ImDrawFlags_None, thickness);
  }
  void Chevron(ImDrawList* dl, ImVec2 c, bool right, const ImVec4& color) const {
    Chevron(dl, c, ImVec2(right ? 1.0f : -1.0f, 0.0f), color, U(4.5f), U(1.8f));
  }

  // --- Layout -------------------------------------------------------------------------------------

  int MostRows() const {
    size_t most = 1;
    for (const Section& sc : sections) most = std::max(most, sc.rows.size());
    return int(most);
  }
  int ShownRows() const { return std::max(1, std::min(MostRows(), std::max(1, o.visible_rows))); }
  static float RowsUnits(int n) { return n * (kRowH + kRowGap) - kRowGap; }
  // The list's height for the section shown, and for the longest section.
  int SectionRows() const {
    return sections.empty() ? 1 : std::max(1, std::min(int(sections[sec].rows.size()), ShownRows()));
  }
  float ListUnits() const { return RowsUnits(SectionRows()); }
  float MaxListUnits() const { return RowsUnits(ShownRows()); }
  bool HasTabs() const { return sections.size() > 1; }

  // The tallest help any row has, in units, so the sheet never changes height as focus moves.
  float HelpUnits() const {
    ScaleScope unit(1.0f);
    const float wrap = o.width - 2 * kPad;
    const float line_h = GetFont(Font::kBody)->CalcTextSizeA(FontSize(Font::kBody), FLT_MAX, 0.0f, "Ag").y;
    float most = line_h;
    for (const SettingRow& r : rows) most = std::max(most, WrappedHeight(r.help, wrap));
    return std::min(most, line_h * kHelpLines);
  }

  float SheetUnits(float list, float help) const {
    return kHeader + (HasTabs() ? kTabsH + kTabsGap : 0.0f) + list + kHelpGap + help + 12.0f + kFooter;
  }

  // --- The sheet ----------------------------------------------------------------------------------

  void DrawSheet(ImDrawList* dl, ImGuiIO& io, ImVec2 min, ImVec2 max, float glass_in, float spring) {
    // The sheet springs open from a little smaller, and shrinks a little as it leaves.
    const float sc = closing ? 1.0f - 0.03f * (1.0f - in) : 0.94f + 0.06f * spring;
    const ImVec2 c((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
    const ImVec2 hs((max.x - min.x) * 0.5f * sc, (max.y - min.y) * 0.5f * sc);
    const ImVec2 a(c.x - hs.x, c.y - hs.y), b(c.x + hs.x, c.y + hs.y);
    dl->PushClipRectFullScreen();  // the shadow reaches past the window
    dock::DrawSheet(dl, a, b, glass_in, U(kRounding));
    dl->PopClipRect();
    if (!closing && ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows)) {
      DrawGlint(dl, a, b, io.MousePos, U(260.0f), 0.8f * in, U(kRounding));
    }
  }

  void DrawHeader(ImDrawList* dl, ImVec2 min, ImVec2 max) {
    const Theme& t = GetTheme();
    float y = min.y + U(26.0f);
    if (!t.product.empty()) {
      DrawCaption(dl, ImVec2(min.x + U(kPad), y), Col(AccentText(t.accent), in), t.product);
    }
    y += FontSize(Font::kCaption) * 1.3f + U(1.0f);
    Text(dl, Font::kDisplay, ImVec2(min.x + U(kPad - 1.0f), y), t.text, o.title);
    y += FontSize(Font::kDisplay) * 1.3f + U(4.0f);
    // Changes waiting for a restart are said once, here, where the player looks first.
    if (const int pending = PendingCount()) {
      std::string line = pending == 1
                             ? std::string("Restart the game to apply 1 change.")
                             : "Restart the game to apply " + std::to_string(pending) + " changes.";
      bool hovered = false;
      if (o.restart && !restarting) {
        // The line is a button too: a click (or the footer's offer) restarts now.
        line += "  Restart now";
        const ImVec2 size = MeasureText(Font::kBody, line);
        ImGui::SetCursorScreenPos(ImVec2(min.x + U(kPad), y));
        if (ImGui::InvisibleButton("##restart", size) && !closing && !Keeping()) Restart();
        hovered = ImGui::IsItemHovered();
      }
      Text(dl, Font::kBody, ImVec2(min.x + U(kPad), y), hovered ? AccentText(t.accent) : t.reward,
           line);
    } else {
      Text(dl, Font::kBody, ImVec2(min.x + U(kPad), y), t.text_dim, o.subtitle);
    }

    // Close button.
    const ImVec2 c(max.x - U(30.0f), min.y + U(30.0f));
    const float r = U(14.0f);
    ImGui::SetCursorScreenPos(ImVec2(c.x - r, c.y - r));
    const bool clicked = ImGui::InvisibleButton("##close", ImVec2(2 * r, 2 * r));
    const bool hovered = ImGui::IsItemHovered();
    DrawChip(dl, ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), in, hovered ? 2.2f : 1.0f);
    DrawCross(dl, c, U(8.0f), Col(hovered ? t.text : t.text_dim, in), U(1.6f));
    if (clicked) Close();
  }

  // A glass segmented control; the selection is a brighter chip that glides.
  void DrawTabs(ImDrawList* dl, ImVec2 min, ImVec2 max, float y, float dt) {
    const Theme& t = GetTheme();
    const float room = max.x - min.x - U(2 * kPad + 8.0f);
    float text_w = 0.0f;
    for (const Section& sc : sections) text_w += MeasureText(Font::kBody, sc.name).x;
    // 30 units round each name, less when many sections would overflow.
    const float pad = std::clamp((room - text_w) / float(sections.size()), U(12.0f), U(30.0f));
    std::vector<float> widths;
    float total = 0.0f;
    for (const Section& sc : sections) {
      widths.push_back(MeasureText(Font::kBody, sc.name).x + pad);
      total += widths.back();
    }
    // The track's edge lines up with the rows below; the tabs sit 4 inside it.
    const float x0 = min.x + U(kPad + 4.0f);
    const float h = U(kTabsH);
    DrawChip(dl, ImVec2(x0 - U(4.0f), y - U(4.0f)), ImVec2(x0 + total + U(4.0f), y + h + U(4.0f)), in,
             0.8f);
    float target = 0.0f;
    for (int i = 0; i < sec; ++i) target += widths[i];
    if (tab_x < 0.0f) {
      tab_x = target / s;
      tab_w = widths[sec] / s;
    }
    const float k = std::min(1.0f, dt * kGlide);
    tab_x += (target / s - tab_x) * k;
    tab_w += (widths[sec] / s - tab_w) * k;
    // The thumb: a bright chip washed with the accent (the selection colour), as in every
    // Dock UI segmented control.
    DrawChip(dl, ImVec2(x0 + U(tab_x), y), ImVec2(x0 + U(tab_x + tab_w), y + h), in, 2.2f, -1.0f,
             ImVec4(t.accent.x, t.accent.y, t.accent.z, kThumbWash));
    float x = x0;
    for (int i = 0; i < int(sections.size()); ++i) {
      ImGui::SetCursorScreenPos(ImVec2(x, y));
      ImGui::PushID(i);
      if (ImGui::InvisibleButton("##tab", ImVec2(widths[i], h)) && !closing) {
        pad_hints = false;
        SelectSection(i);
      }
      const bool hovered = ImGui::IsItemHovered();
      ImGui::PopID();
      const std::string name = FitText(Font::kBody, sections[i].name, widths[i] - U(8.0f));
      const ImVec2 ts = MeasureText(Font::kBody, name);
      Text(dl, Font::kBody, ImVec2(x + (widths[i] - ts.x) * 0.5f, y + (h - ts.y) * 0.5f),
           i == sec || hovered ? t.text : t.text_dim, name);
      x += widths[i];
    }
  }

  void DrawRows(ImDrawList* dl, ImGuiIO& io, ImVec2 min, ImVec2 max, float y0, float dt) {
    const Theme& t = GetTheme();
    const Section& sc = sections[sec];
    const int n = int(sc.rows.size());
    const float x0 = min.x + U(kPad);
    const float x1 = max.x - U(kPad);
    const float list_h = U(ListUnits());
    const float step = kRowH + kRowGap;
    const float content = n * step - kRowGap;
    const float most = std::max(0.0f, content - ListUnits());

    // Scrolling: the wheel over the list, and the focused row kept in view.
    const bool over_list = io.MousePos.x >= x0 && io.MousePos.x < x1 && io.MousePos.y >= y0 &&
                           io.MousePos.y < y0 + list_h;
    if (over_list && io.MouseWheel != 0.0f && most > 0.0f && !closing) {
      scroll_to -= io.MouseWheel * step;
    }
    if (row >= 0 && row < n && row != last_row) {
      const float top = row * step;
      if (top < scroll_to) scroll_to = top;
      if (top + kRowH > scroll_to + ListUnits()) scroll_to = top + kRowH - ListUnits();
    }
    last_row = row;
    scroll_to = std::clamp(scroll_to, 0.0f, most);
    scroll += (scroll_to - scroll) * std::min(1.0f, dt * kGlide);
    if (std::abs(scroll_to - scroll) < 0.05f) scroll = scroll_to;

    const bool mouse_moved = io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f;
    // Room past the list's edges for the rows' glow, clipped there so rows scroll under it.
    const float list_bottom = std::min(y0 + list_h, max.y - U(kFooter + 8.0f));
    dl->PushClipRect(ImVec2(x0 - U(4.0f), y0 - U(2.0f)), ImVec2(x1 + U(4.0f), list_bottom + U(2.0f)), true);
    ImGui::PushClipRect(ImVec2(x0, y0), ImVec2(x1, list_bottom), true);
    for (int k = 0; k < n; ++k) {
      const float top = y0 + U(k * step - scroll);
      if (top > y0 + list_h || top + U(kRowH) < y0) continue;
      SettingRow& r = rows[sc.rows[k]];
      const ImVec2 p(x0, top);
      const ImVec2 q(x1, top + U(kRowH));
      ImGui::SetCursorScreenPos(p);
      ImGui::PushID(k);
      const bool clicked = ImGui::InvisibleButton(
          "##row", ImVec2(q.x - p.x, q.y - p.y),
          ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
      const bool hovered = ImGui::IsItemHovered() && !closing;
      ImGui::PopID();
      if (hovered && mouse_moved) {
        row = k;
        pad_hints = false;
      }
      const bool focused = k == row;
      const bool locked = Locked(r);
      const float vx0 = q.x - U(kValueW + 14.0f);
      const float vx1 = q.x - U(14.0f);
      if (clicked && !closing && !Listening()) {
        row = k;
        pad_hints = false;
        const float mx = io.MousePos.x;
        if (ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
          Step(sc.rows[k], -1, true);
        } else if (mx >= vx0 && mx < vx0 + U(48.0f)) {
          Step(sc.rows[k], -1, false);  // the left arrow
        } else if (mx >= vx1 - U(48.0f) && mx < vx1) {
          Step(sc.rows[k], +1, false);  // the right arrow
        } else {
          Step(sc.rows[k], +1, true);
        }
      }

      DrawChip(dl, p, q, in, (focused ? 1.9f : 0.75f) * (hovered ? 1.3f : 1.0f), U(kRowRounding));
      if (hovered) DrawGlint(dl, p, q, io.MousePos, U(90.0f), in, U(kRowRounding));
      const float cy = (p.y + q.y) * 0.5f;
      if (focused) {  // the accent pip
        dl->AddRectFilled(ImVec2(p.x + U(8.0f), cy - U(11.0f)), ImVec2(p.x + U(11.0f), cy + U(11.0f)),
                          Col(t.accent, in), U(2.0f));
      }
      const float lh = MeasureText(Font::kBody, "Ag").y;
      const float cap_y = cy - FontSize(Font::kCaption) * 0.5f - U(1.0f);

      // The label, with a note after it; both give way to the value.
      const float label_x = p.x + U(22.0f);
      std::string note;
      ImVec4 note_color = t.text_faint;
      if (locked) {
        note = "Set at launch";
      } else if (keep_row == sc.rows[k]) {
        note = "Keep? " + std::to_string(int(std::ceil(std::max(0.0f, keep_until - float(ImGui::GetTime())))));
        note_color = AccentText(t.accent);
      } else if (Pending(r)) {
        note = "Restart to apply";
        note_color = t.reward;
      } else if (r.next_start && !r.restart_if) {
        note = "Next start";
      }
      const float note_w = note.empty() ? 0.0f : CaptionWidth(note) + U(12.0f);
      const float value_left = r.choices.empty() && !IsKeyRow(r) ? vx1 - U(160.0f) : vx0;
      const std::string label =
          FitText(Font::kBody, r.label, value_left - label_x - note_w - U(16.0f));
      Text(dl, Font::kBody, ImVec2(label_x, cy - lh * 0.5f), locked ? t.text_dim : t.text, label);
      if (!note.empty()) {
        DrawCaption(dl, ImVec2(label_x + MeasureText(Font::kBody, label).x + U(12.0f), cap_y),
                    Col(note_color, in), note);
      }

      if (IsKeyRow(r)) {  // the keys bound now, as caps on the right, or the prompt for a new one
        DrawKeys(dl, r, sc.rows[k] == listening, focused, locked, vx0, vx1, cy, lh);
        continue;
      }
      if (r.choices.empty()) {  // a button
        if (!r.press) continue;  // nothing to do: just the label
        const std::string text = r.button.empty() ? "Open" : r.button;
        const float bw = MeasureText(Font::kBody, text).x + U(40.0f);
        const ImVec2 a(vx1 - bw, cy - U(16.0f)), b(vx1, cy + U(16.0f));
        if (focused) {
          DrawGlass(dl, a, b, in, t.accent, -1.0f, 0.0f);
        } else {
          DrawChip(dl, a, b, in, 1.4f);
        }
        Text(dl, Font::kBody, ImVec2(a.x + U(20.0f), cy - lh * 0.5f),
             focused ? AccentText(t.accent) : t.text_dim, text);
        continue;
      }

      const int cur = Current(r);
      const int count = int(r.choices.size());
      const std::string value =
          FitText(Font::kBody, cur < 0 ? "Custom" : r.choices[cur], U(kValueW - 80.0f));
      const float vw = MeasureText(Font::kBody, value).x;
      const float vc = (vx0 + vx1) * 0.5f;
      // Where the value sits among its choices: a dot each, when there are few enough to count.
      const bool dots = count >= 2 && count <= 12;
      const float ty = cy - lh * 0.5f - (dots ? U(3.0f) : 0.0f);
      if (locked) {
        Text(dl, Font::kBody, ImVec2(vc - vw * 0.5f, cy - lh * 0.5f), t.text_faint, value);
        continue;
      }
      // The value sits in a glass well, with arrows either side; an arrow fades at its end.
      DrawChip(dl, ImVec2(vx0, cy - U(19.0f)), ImVec2(vx1, cy + U(19.0f)), in, focused ? 1.2f : 0.6f);
      const ImVec4 arrow = focused ? AccentText(t.accent) : t.text_faint;
      const ImVec4 spent = ImVec4(t.text_faint.x, t.text_faint.y, t.text_faint.z, t.text_faint.w * 0.35f);
      Chevron(dl, ImVec2(vx0 + U(20.0f), cy), false, cur == 0 ? spent : arrow);
      Chevron(dl, ImVec2(vx1 - U(20.0f), cy), true, cur == count - 1 ? spent : arrow);
      Text(dl, Font::kBody, ImVec2(vc - vw * 0.5f, ty), focused ? t.text : t.text_dim, value);
      if (dots) {
        const float gap = U(7.0f);
        const float dx0 = vc - gap * float(count - 1) * 0.5f;
        const float dy = cy + U(11.5f);
        for (int i = 0; i < count; ++i) {
          const bool on = i == cur;
          const ImVec4 col = on ? (focused ? AccentText(t.accent) : t.text_dim)
                                : ImVec4(t.text_faint.x, t.text_faint.y, t.text_faint.z, 0.45f);
          dl->AddCircleFilled(ImVec2(dx0 + gap * float(i), dy), U(on ? 1.9f : 1.4f), Col(col, in), 12);
        }
      }
    }
    // Both pushes went on this window's draw list. ImGui::PopClipRect sets the window's clip (what
    // hovering and clicks test against) from what is left on that list, so it goes last: popped
    // first, it left the list's rect as the window's clip, and nothing drawn after the list (the
    // footer's Restart now, Later and Restore defaults) could be clicked.
    dl->PopClipRect();
    ImGui::PopClipRect();

    // A thin scroll thumb right of the list when it scrolls.
    if (most > 0.0f) {
      const float track_x = x1 + U(12.0f);
      const float thumb_h = std::max(U(24.0f), list_h * ListUnits() / content);
      const float thumb_y = y0 + (list_h - thumb_h) * (scroll / most);
      dl->AddRectFilled(ImVec2(track_x, thumb_y), ImVec2(track_x + U(3.0f), thumb_y + thumb_h),
                        Col(ImVec4(1, 1, 1, 0.22f), in), U(1.5f));
    }
  }

  // A key row's value: its keys as caps, right-aligned in the value's place, or, while it listens,
  // a glass well in the accent asking for the key, breathing so the wait reads as live.
  void DrawKeys(ImDrawList* dl, const SettingRow& r, bool listening_here, bool focused, bool locked,
                float vx0, float vx1, float cy, float lh) const {
    const Theme& t = GetTheme();
    if (listening_here) {
      const float pulse = 0.5f + 0.5f * std::sin((float(ImGui::GetTime()) - listen_since) * 5.0f);
      const ImVec2 a(vx0, cy - U(19.0f)), b(vx1, cy + U(19.0f));
      DrawGlass(dl, a, b, in, ImVec4(t.accent.x, t.accent.y, t.accent.z, 0.6f + 0.4f * pulse), -1.0f, 0.0f);
      const char* ask = pad_hints ? "Press a key on the keyboard" : "Press a key";
      const float w = MeasureText(Font::kBody, ask).x;
      Text(dl, Font::kBody, ImVec2((vx0 + vx1 - w) * 0.5f, cy - lh * 0.5f), AccentText(t.accent), ask);
      return;
    }
    const std::vector<std::string> keys = r.keys();
    if (keys.empty()) {
      const char* none = "None";
      Text(dl, Font::kBody, ImVec2(vx1 - U(14.0f) - MeasureText(Font::kBody, none).x, cy - lh * 0.5f),
           t.text_faint, none);
      return;
    }
    // From the right, so the first (the one a new key replaces) sits nearest the label; caps that
    // don't fit are left off the end.
    const float cap_h = KeyCapHeight();
    std::vector<float> widths;
    float total = 0.0f;
    for (const std::string& key : keys) {
      const float w = CapWidth(key);
      if (total + w > vx1 - vx0) break;
      widths.push_back(w);
      total += w + U(6.0f);
    }
    float x = vx1 - U(14.0f) - (total - U(6.0f));
    for (size_t i = 0; i < widths.size(); ++i) {
      const float alpha = locked ? 0.5f : (i == 0 && focused ? 1.0f : 0.85f);
      x += DrawKeyCap(dl, ImVec2(x, cy - cap_h * 0.5f), keys[i], in * alpha) + U(6.0f);
    }
  }

  void DrawHelp(ImDrawList* dl, ImVec2 min, ImVec2 max, float y, float help_h) const {
    const SettingRow* r = Focused();
    if (!r || r->help.empty()) return;
    Wrapped(dl, ImVec2(min.x + U(kPad), y), GetTheme().text_dim, r->help,
            max.x - min.x - U(2 * kPad), U(help_h));
  }

  // "Keep this setting?" with Keep and Put back, each a key cap and a word, both clickable.
  void DrawKeepPrompt(ImDrawList* dl, ImVec2 min, ImVec2 max, float cy, float lh, float now) {
    const int left = int(std::ceil(std::max(0.0f, keep_until - now)));
    const std::string ask = "Keep this setting? Going back in " + std::to_string(left) + " s";
    DrawAsk(dl, min, max, cy, lh, ask, "Put back", "Keep", [this] { Revert("Put back as it was"); },
            [this] { Keep(); });
  }

  void DrawRestartPrompt(ImDrawList* dl, ImVec2 min, ImVec2 max, float cy, float lh) {
    DrawAsk(dl, min, max, cy, lh, "Restart now to apply this change?", "Later", "Restart now",
            [this] { restart_ask = false; }, [this] { Restart(); });
  }

  // A question in the footer, with the answers as buttons on the right: B / Esc for `no`,
  // A / Enter (accent glass) for `yes`.
  template <typename No, typename Yes>
  void DrawAsk(ImDrawList* dl, ImVec2 min, ImVec2 max, float cy, float lh, const std::string& ask,
               const char* no_text, const char* yes_text, No no, Yes yes) {
    const Theme& t = GetTheme();
    const float cap_h = FontSize(Font::kCaption) + U(10.0f);
    struct Choice {
      const char* cap;
      const char* text;
      bool keep;
    };
    const Choice choices[] = {{pad_hints ? "pad:B" : "Esc", no_text, false},
                              {pad_hints ? "pad:A" : "Enter", yes_text, true}};
    float right = max.x - U(kPad);
    for (const Choice& c : choices) {
      const float w = CapWidth(c.cap) + U(6.0f) + MeasureText(Font::kBody, c.text).x + U(28.0f);
      right -= w;
    }
    Text(dl, Font::kBody, ImVec2(min.x + U(kPad), cy - lh * 0.5f), t.reward,
         FitText(Font::kBody, ask, right - min.x - U(kPad + 12.0f)));
    float x = right;
    for (const Choice& c : choices) {
      const float w = CapWidth(c.cap) + U(6.0f) + MeasureText(Font::kBody, c.text).x + U(28.0f);
      const ImVec2 a(x + U(6.0f), cy - U(16.0f)), b(x + w, cy + U(16.0f));
      ImGui::SetCursorScreenPos(a);
      ImGui::PushID(c.text);
      const bool clicked = ImGui::InvisibleButton("##keep", ImVec2(b.x - a.x, b.y - a.y));
      const bool hovered = ImGui::IsItemHovered();
      ImGui::PopID();
      if (c.keep) {
        DrawGlass(dl, a, b, in, t.accent, -1.0f, 0.0f);
      } else {
        DrawChip(dl, a, b, in, hovered ? 2.0f : 1.1f);
      }
      const float cx = a.x + U(10.0f);
      Cap(dl, ImVec2(cx, cy - cap_h * 0.5f), c.cap);
      Text(dl, Font::kBody, ImVec2(cx + CapWidth(c.cap) + U(6.0f), cy - lh * 0.5f),
           c.keep ? AccentText(t.accent) : (hovered ? t.text : t.text_dim), c.text);
      if (clicked && !closing) {
        pad_hints = false;
        if (c.keep) {
          yes();
        } else {
          no();
        }
      }
      x += w;
    }
  }

  void DrawFooter(ImDrawList* dl, ImVec2 min, ImVec2 max) {
    const Theme& t = GetTheme();
    const float y = max.y - U(kFooter);
    dl->AddLine(ImVec2(min.x + U(kPad), y), ImVec2(max.x - U(kPad), y), Col(t.hairline, in), s);
    const float cy = y + U(kFooter) * 0.5f;
    const float lh = MeasureText(Font::kBody, "Ag").y;
    const float now = float(ImGui::GetTime());
    const bool confirming = now < confirm_until;

    if (Keeping()) {
      DrawKeepPrompt(dl, min, max, cy, lh, now);
      return;
    }
    if (Listening()) {  // what ends the wait
      const float cap_h = FontSize(Font::kCaption) + U(10.0f);
      float x = min.x + U(kPad);
      Text(dl, Font::kBody, ImVec2(x, cy - lh * 0.5f), t.text, "Press the key to use");
      x += MeasureText(Font::kBody, "Press the key to use").x + U(20.0f);
      for (const char* cap : {"Esc", "pad:B"}) {
        x += Cap(dl, ImVec2(x, cy - cap_h * 0.5f), cap) + U(4.0f);
      }
      Text(dl, Font::kBody, ImVec2(x + U(2.0f), cy - lh * 0.5f), t.text_dim, "Cancel");
      return;
    }
    if (Asking()) {
      DrawRestartPrompt(dl, min, max, cy, lh);
      return;
    }

    // Restore defaults, on the right; armed, it asks for a second press.
    float right = max.x - U(kPad);
    if (o.restore_defaults) {
      const char* text = confirming ? "Restore all?" : "Restore defaults";
      const float bw = MeasureText(Font::kBody, text).x + U(36.0f);
      const ImVec2 a(right - bw, cy - U(16.0f)), b(right, cy + U(16.0f));
      ImGui::SetCursorScreenPos(a);
      const bool clicked = ImGui::InvisibleButton("##defaults", ImVec2(b.x - a.x, b.y - a.y));
      const bool hovered = ImGui::IsItemHovered();
      if (confirming) {
        DrawGlass(dl, a, b, in, t.reward, -1.0f, 0.0f);
      } else {
        DrawChip(dl, a, b, in, hovered ? 2.0f : 1.1f);
      }
      Text(dl, Font::kBody, ImVec2(a.x + U(18.0f), cy - lh * 0.5f),
           confirming ? t.reward : (hovered ? t.text : t.text_dim), text);
      if (clicked && !closing) {
        pad_hints = false;
        RestoreDefaults();
      }
      right = a.x - U(16.0f);
    }

    // Restart now, left of it, while changes wait (after "Later", or once the player moved on):
    // X / R or a click, so a controller can still reach it.
    if (CanRestart()) {
      const char* cap = pad_hints ? "pad:X" : "R";
      const char* text = "Restart now";
      const float cap_h = FontSize(Font::kCaption) + U(10.0f);
      const float bw = CapWidth(cap) + U(6.0f) + MeasureText(Font::kBody, text).x + U(28.0f);
      const ImVec2 a(right - bw, cy - U(16.0f)), b(right, cy + U(16.0f));
      ImGui::SetCursorScreenPos(a);
      const bool clicked = ImGui::InvisibleButton("##restart_now", ImVec2(b.x - a.x, b.y - a.y));
      DrawGlass(dl, a, b, in, t.accent, -1.0f, 0.0f);
      const float bx = a.x + U(10.0f);
      Cap(dl, ImVec2(bx, cy - cap_h * 0.5f), cap);
      Text(dl, Font::kBody, ImVec2(bx + CapWidth(cap) + U(6.0f), cy - lh * 0.5f),
           AccentText(t.accent), text);
      if (clicked && !closing) {
        pad_hints = false;
        Restart();
      }
      right = a.x - U(16.0f);
    }

    float x = min.x + U(kPad);
    const float room = right - x;
    if (!status.empty()) {
      Text(dl, Font::kBody, ImVec2(x, cy - lh * 0.5f), t.reward, FitText(Font::kBody, status, room));
      return;
    }
    if (confirming) {
      const std::string ask =
          pad_hints ? "Press " + PadButtonName(PadButton::kY) + " again to put every setting back to its default"
                    : std::string("Press again to put every setting back to its default");
      Text(dl, Font::kBody, ImVec2(x, cy - lh * 0.5f), t.reward, FitText(Font::kBody, ask, room));
      return;
    }
    // Hints for whatever was used last; the ones that don't fit are left off the end.
    using Hint = std::pair<std::vector<std::string>, std::string>;
    std::vector<Hint> hints;
    const SettingRow* focused_row = Focused();
    if (focused_row && IsKeyRow(*focused_row)) {  // a key row is changed by pressing, not left/right
      if (pad_hints) {
        hints = {{{kUpDown}, "Choose"}, {{"pad:A"}, "Change key"}};
        if (HasTabs()) hints.push_back({{"pad:LB", "pad:RB"}, "Section"});
        hints.push_back({{"pad:B"}, "Close"});
      } else {
        hints = {{{kUpDown}, "Choose"}, {{"Enter"}, "Change key"}};
        if (focused_row->listen.clear) hints.push_back({{"Del"}, "Unbind"});
        if (HasTabs()) hints.push_back({{"Tab"}, "Section"});
        hints.push_back({{"Esc"}, "Close"});
      }
    } else if (pad_hints) {
      hints = {{{kUpDown}, "Choose"}, {{kLeftRight}, "Change"}};
      if (HasTabs()) hints.push_back({{"pad:LB", "pad:RB"}, "Section"});
      hints.push_back({{"pad:B"}, "Close"});
      if (o.restore_defaults) hints.push_back({{"pad:Y"}, "Defaults"});
    } else {
      hints = {{{kUpDown}, "Choose"}, {{kLeftRight}, "Change"}};
      if (HasTabs()) hints.push_back({{"Tab"}, "Section"});
      hints.push_back({{"Esc"}, "Close"});
      for (const auto& [key, text] : o.key_hints) hints.push_back({{key}, text});
    }
    const float cap_h = FontSize(Font::kCaption) + U(10.0f);
    for (const auto& [caps, text] : hints) {
      float w = 0.0f;
      for (const std::string& cap : caps) w += CapWidth(cap) + U(4.0f);
      w += U(3.0f) + MeasureText(Font::kBody, text).x;
      if (x + w > min.x + U(kPad) + room) break;
      for (const std::string& cap : caps) x += Cap(dl, ImVec2(x, cy - cap_h * 0.5f), cap) + U(4.0f);
      x += U(3.0f);
      Text(dl, Font::kBody, ImVec2(x, cy - lh * 0.5f), t.text_dim, text);
      x += MeasureText(Font::kBody, text).x + U(16.0f);
    }
  }
};

SettingsSheet::SettingsSheet(SettingsSheetOptions options) : s_(std::make_unique<State>()) {
  s_->o = std::move(options);
}

// Going away with a display change not kept: put it back, as closing would have.
SettingsSheet::~SettingsSheet() { s_->Revert("Put back as it was"); }

void SettingsSheet::SetRows(std::vector<SettingRow> rows) { s_->Rebuild(std::move(rows)); }
const std::vector<SettingRow>& SettingsSheet::rows() const { return s_->rows; }

void SettingsSheet::Open(std::string_view section) {
  State& st = *s_;
  st.Revert("Put back as it was");  // hidden without closing while a change waited
  st.opened = -1.0f;
  st.last_frame = -1.0f;
  st.closing = false;
  st.closed_at = -1.0f;
  st.just_opened = true;
  st.sec = 0;
  st.row = 0;
  st.last_row = -1;
  st.scroll = st.scroll_to = 0.0f;
  st.tab_x = -1.0f;
  st.height = -1.0f;
  st.confirm_until = 0.0f;
  st.restart_ask = false;
  st.status.clear();
  st.sent.clear();
  st.pad_last = 0xFFFF;
  st.chord_down = true;
  for (int i = 0; i < int(st.sections.size()); ++i) {
    if (st.sections[i].name == section) st.sec = i;
  }
}

void SettingsSheet::Close() { s_->Close(); }
bool SettingsSheet::closing() const { return s_->closing; }
void SettingsSheet::SetPad(const PadState& pad) { s_->pad = pad; }
void SettingsSheet::SetPadHints(bool pad) { s_->pad_hints = pad; }
void SettingsSheet::Send(SheetInput input) { s_->sent.push_back(input); }
void SettingsSheet::SetStatus(std::string text) { s_->status = std::move(text); }

bool SettingsSheet::Draw(ImGuiIO& io) {
  State& st = *s_;
  const float now = float(ImGui::GetTime());
  if (st.opened < 0.0f) st.opened = now;
  const float age = now - st.opened;
  const float dt = st.last_frame < 0.0f ? 0.0f : std::min(now - st.last_frame, 0.1f);
  st.last_frame = now;

  float out = 0.0f;
  if (st.closing) {
    if (st.closed_at < 0.0f) st.closed_at = now;
    out = EaseInCubic(Clamp01((now - st.closed_at) / kExit));
    if (out >= 1.0f) return false;
  }
  st.in = Rise(age, 0.05f, 0.3f) * (1.0f - out);
  const float glass_in = Rise(age, 0.0f, 0.2f) * (1.0f - out);
  const float spring = Spring(age);

  // Size: the scale fits the longest section (never below 0.9 while it fits, since the
  // captions are small already). The sheet's top stays where that size puts it, and its height
  // glides to fit the section shown, so short sections leave no empty glass and the tabs don't
  // move as sections change.
  const float help = st.HelpUnits();
  const float most_units = st.SheetUnits(st.MaxListUnits(), help);
  float s = st.o.scale > 0.0f ? st.o.scale : std::clamp(io.DisplaySize.y / 1080.0f, 0.9f, 2.5f);
  s = std::min({s, (io.DisplaySize.y - 24.0f) / most_units, (io.DisplaySize.x - 24.0f) / st.o.width});
  s = std::max(s, 0.3f);
  st.s = s;
  ScaleScope scale(s);

  if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f) st.pad_hints = false;
  if (!st.closing) st.HandleKeys(io);
  if (st.Keeping() && now >= st.keep_until) st.Revert("Put back: it wasn't kept in 15 s");

  const float fit = st.SheetUnits(st.ListUnits(), help);
  if (st.height < 0.0f) st.height = fit;
  st.height += (fit - st.height) * std::min(1.0f, dt * kGlide);
  if (std::abs(fit - st.height) < 0.05f) st.height = fit;
  const float w = std::round(st.o.width * s);
  const float h = std::round(st.height * s);
  const ImVec2 pos(std::round((io.DisplaySize.x - w) * 0.5f),
                   std::round((io.DisplaySize.y - most_units * s) * 0.5f + (1.0f - st.in) * 8.0f * s));

  if (st.o.dim) {
    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), io.DisplaySize,
                                                  Col(ImVec4(0.0f, 0.01f, 0.03f, 0.45f), glass_in));
  }
  // A click outside the sheet closes it, as the achievements panel does.
  if (!st.closing && !st.Keeping() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
      !ImGui::IsAnyItemHovered() &&
      (io.MousePos.x < pos.x || io.MousePos.x > pos.x + w || io.MousePos.y < pos.y ||
       io.MousePos.y > pos.y + h) &&
      io.MousePos.x >= 0.0f && age > 0.3f) {
    st.Close();
  }

  ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
  ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);
  if (st.just_opened) ImGui::SetNextWindowFocus();
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
  constexpr ImGuiWindowFlags kFlags =
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav;
  if (ImGui::Begin("##dock_settings", nullptr, kFlags)) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 min = pos;
    const ImVec2 max(pos.x + w, pos.y + h);
    st.DrawSheet(dl, io, min, max, glass_in, spring);
    st.DrawHeader(dl, min, max);
    float y = min.y + kHeader * s;
    if (st.HasTabs()) {
      st.DrawTabs(dl, min, max, y, dt);
      y += (kTabsH + kTabsGap) * s;
    }
    if (!st.sections.empty()) {
      st.DrawRows(dl, io, min, max, y, dt);
      // The help sits right under the section's rows, near the row it explains.
      y += (st.ListUnits() + kHelpGap) * s;
      // While the sheet grows, the footer covers what doesn't fit yet.
      st.DrawHelp(dl, min, max, y, std::min(help, (max.y - y) / s - kFooter - 8.0f));
    }
    st.DrawFooter(dl, min, max);
  }
  ImGui::End();
  ImGui::PopStyleVar(3);
  st.just_opened = false;
  return true;
}

}  // namespace dock
