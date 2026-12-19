// Dock UI key rows on SDK 0.13. See <dock/rex13/dock_keys.h>.

#include <dock/rex13/dock_keys.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <imgui.h>
#include <rex/hid/binding.h>
#include <rex/hid/input_system.h>
#include <rex/input_keys.h>
#include <rex/logging/log_category.h>
#include <rex/settings_registry.h>

namespace dock::rex13 {
namespace {

// The SDK's keyboard-as-controller bindings, by setting, in the order a player thinks of them.
struct PadKey {
  const char* setting;
  const char* label;
};
constexpr PadKey kPadKeys[] = {
    {"hid.keybind_a", "A button"},
    {"hid.keybind_b", "B button"},
    {"hid.keybind_x", "X button"},
    {"hid.keybind_y", "Y button"},
    {"hid.keybind_start", "Start"},
    {"hid.keybind_back", "Back"},
    {"hid.keybind_left_shoulder", "Left bumper"},
    {"hid.keybind_right_shoulder", "Right bumper"},
    {"hid.keybind_left_trigger", "Left trigger"},
    {"hid.keybind_right_trigger", "Right trigger"},
    {"hid.keybind_lstick_up", "Left stick up"},
    {"hid.keybind_lstick_down", "Left stick down"},
    {"hid.keybind_lstick_left", "Left stick left"},
    {"hid.keybind_lstick_right", "Left stick right"},
    {"hid.keybind_lstick_press", "Left stick press"},
    {"hid.keybind_rstick_up", "Right stick up"},
    {"hid.keybind_rstick_down", "Right stick down"},
    {"hid.keybind_rstick_left", "Right stick left"},
    {"hid.keybind_rstick_right", "Right stick right"},
    {"hid.keybind_rstick_press", "Right stick press"},
    {"hid.keybind_dpad_up", "D-pad up"},
    {"hid.keybind_dpad_down", "D-pad down"},
    {"hid.keybind_dpad_left", "D-pad left"},
    {"hid.keybind_dpad_right", "D-pad right"},
    {"hid.keybind_guide", "Guide button"},
};

rex::SettingBase* Find(std::string_view name) {
  auto found = rex::GetSettingsRegistry().Find(name);
  return found ? *found : nullptr;
}

// Held by something above the menu (the command line, the environment, the project's code).
bool HeldAbove(std::string_view name) {
  rex::SettingBase* s = Find(name);
  if (!s) return false;
  const rex::SettingLayer layer = s->GetLayer();
  return layer == rex::SettingLayer::kEnvironment || layer == rex::SettingLayer::kCommandLine ||
         layer == rex::SettingLayer::kLock;
}

std::string Saved(const std::function<std::string()>& save) { return save ? save() : std::string(); }

// The next key, read from ImGui as the SDK's own settings overlay does. While a menu shows, the
// SDK hands keys to ImGui and not to its input system, so its IKeyCapture sees none. Read inside
// the sheet's frame, on the UI thread. One for every row of a menu: only one listens at a time.
using VK = rex::VirtualKey;

VK FromImGui(ImGuiKey key) {
  if (key >= ImGuiKey_A && key <= ImGuiKey_Z) return VK(uint16_t(VK::kA) + (key - ImGuiKey_A));
  if (key >= ImGuiKey_0 && key <= ImGuiKey_9) return VK(uint16_t(VK::k0) + (key - ImGuiKey_0));
  if (key >= ImGuiKey_F1 && key <= ImGuiKey_F24) return VK(uint16_t(VK::kF1) + (key - ImGuiKey_F1));
  if (key >= ImGuiKey_Keypad0 && key <= ImGuiKey_Keypad9) {
    return VK(uint16_t(VK::kNumpad0) + (key - ImGuiKey_Keypad0));
  }
  static constexpr std::pair<ImGuiKey, VK> kKeys[] = {
      {ImGuiKey_Space, VK::kSpace},         {ImGuiKey_Enter, VK::kReturn},
      {ImGuiKey_Tab, VK::kTab},             {ImGuiKey_Backspace, VK::kBack},
      {ImGuiKey_Delete, VK::kDelete},       {ImGuiKey_Insert, VK::kInsert},
      {ImGuiKey_Home, VK::kHome},           {ImGuiKey_End, VK::kEnd},
      {ImGuiKey_PageUp, VK::kPrior},        {ImGuiKey_PageDown, VK::kNext},
      {ImGuiKey_LeftArrow, VK::kLeft},      {ImGuiKey_RightArrow, VK::kRight},
      {ImGuiKey_UpArrow, VK::kUp},          {ImGuiKey_DownArrow, VK::kDown},
      {ImGuiKey_LeftShift, VK::kShift},     {ImGuiKey_RightShift, VK::kShift},
      {ImGuiKey_LeftCtrl, VK::kControl},    {ImGuiKey_RightCtrl, VK::kControl},
      {ImGuiKey_LeftAlt, VK::kMenu},        {ImGuiKey_RightAlt, VK::kMenu},
      {ImGuiKey_CapsLock, VK::kCapital},    {ImGuiKey_GraveAccent, VK::kOem3},
      {ImGuiKey_Minus, VK::kOemMinus},      {ImGuiKey_Equal, VK::kOemPlus},
      {ImGuiKey_LeftBracket, VK::kOem4},    {ImGuiKey_RightBracket, VK::kOem6},
      {ImGuiKey_Backslash, VK::kOem5},      {ImGuiKey_Semicolon, VK::kOem1},
      {ImGuiKey_Apostrophe, VK::kOem7},     {ImGuiKey_Comma, VK::kOemComma},
      {ImGuiKey_Period, VK::kOemPeriod},    {ImGuiKey_Slash, VK::kOem2},
      {ImGuiKey_KeypadDecimal, VK::kDecimal}, {ImGuiKey_KeypadDivide, VK::kDivide},
      {ImGuiKey_KeypadMultiply, VK::kMultiply}, {ImGuiKey_KeypadSubtract, VK::kSubtract},
      {ImGuiKey_KeypadAdd, VK::kAdd},       {ImGuiKey_KeypadEnter, VK::kReturn},
  };
  for (const auto& [from, to] : kKeys) {
    if (key == from) return to;
  }
  return VK::kNone;
}

bool IsModifier(VK key) { return key == VK::kShift || key == VK::kControl || key == VK::kMenu; }

class Capture {
 public:
  void Begin() {
    active_ = true;
    canceled_ = false;
    alone_ = VK::kNone;
  }
  bool WasCanceled() const { return canceled_; }
  // The key pressed, with the modifiers held at the press. A modifier on its own counts once it
  // is let go with no other key pressed. Escape gives up.
  std::optional<rex::KeyChord> Poll(bool mouse) {
    if (!active_) return std::nullopt;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
      active_ = false;
      canceled_ = true;
      return std::nullopt;
    }
    const ImGuiIO& io = ImGui::GetIO();
    rex::KeyModifiers held = rex::KeyModifiers::kNone;
    if (io.KeyShift) held |= rex::KeyModifiers::kShift;
    if (io.KeyCtrl) held |= rex::KeyModifiers::kCtrl;
    if (io.KeyAlt) held |= rex::KeyModifiers::kAlt;
    for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; ++k) {
      const auto key = static_cast<ImGuiKey>(k);
      if (key == ImGuiKey_Escape || !ImGui::IsKeyPressed(key, false)) continue;
      const VK vk = FromImGui(key);
      if (vk == VK::kNone) continue;
      if (IsModifier(vk)) {
        if (alone_ == VK::kNone) alone_ = vk;
        continue;
      }
      active_ = false;
      return rex::KeyChord{vk, held};
    }
    if (mouse) {
      static constexpr VK kButtons[] = {VK::kLButton, VK::kRButton, VK::kMButton, VK::kXButton1,
                                        VK::kXButton2};
      for (int b = 0; b < 5; ++b) {
        if (ImGui::IsMouseClicked(b, false)) {
          active_ = false;
          return rex::KeyChord{kButtons[b], held};
        }
      }
    }
    if (alone_ != VK::kNone) {
      const bool down = alone_ == VK::kShift   ? io.KeyShift
                        : alone_ == VK::kControl ? io.KeyCtrl
                                                 : io.KeyAlt;
      if (!down) {
        active_ = false;
        return rex::KeyChord{std::exchange(alone_, VK::kNone), rex::KeyModifiers::kNone};
      }
    }
    return std::nullopt;
  }

 private:
  bool active_ = false;
  bool canceled_ = false;
  VK alone_ = VK::kNone;
};

}  // namespace

std::string KeyCapName(std::string_view text) {
  static constexpr std::pair<std::string_view, std::string_view> kNames[] = {
      {"Semicolon", ";"}, {"Quote", "'"},    {"Backtick", "`"},  {"Comma", ","},
      {"Period", "."},    {"Slash", "/"},    {"Backslash", "\\"}, {"Minus", "-"},
      {"Plus", "="},      {"LBracket", "["}, {"RBracket", "]"},  {"Return", "Enter"},
      {"Escape", "Esc"},  {"Backspace", "Bksp"}, {"Control", "Ctrl"}, {"PageUp", "PgUp"},
      {"PageDown", "PgDn"}, {"Delete", "Del"}, {"Insert", "Ins"}, {"LMB", "Left click"},
      {"RMB", "Right click"}, {"MMB", "Middle click"},
  };
  std::string out;
  size_t begin = 0;
  while (begin <= text.size()) {
    const size_t plus = text.find('+', begin + 1);  // a lone "+" key isn't split
    const std::string_view part = text.substr(begin, plus == std::string_view::npos ? text.npos : plus - begin);
    std::string name(part);
    for (const auto& [from, to] : kNames) {
      if (part == from) name = to;
    }
    if (!out.empty()) out += "+";
    out += name;
    if (plus == std::string_view::npos) break;
    begin = plus + 1;
  }
  return out;
}

std::vector<SettingRow> KeyRows(rex::hid::IInputSystem& input, KeyRowsOptions options) {
  std::vector<SettingRow> rows;
  // Esc gives up (a key row never takes Esc), and the controller's B does, in the sheet.
  auto capture = std::make_shared<Capture>();
  auto save = std::make_shared<std::function<std::string()>>(std::move(options.save));

  // --- Overlay keys --------------------------------------------------------------------------------
  auto overlays = std::make_shared<std::vector<OverlayKey>>();
  for (const OverlayKey& key : options.overlay_keys) {
    if (Find("ui.bind." + key.overlay)) overlays->push_back(key);
  }
  for (size_t index = 0; index < overlays->size(); ++index) {
    const OverlayKey& key = (*overlays)[index];
    const std::string setting = "ui.bind." + key.overlay;
    SettingRow r;
    r.section = options.section;
    r.label = key.label;
    r.help = key.help;
    r.keys = [setting] {
      std::vector<std::string> caps;
      if (rex::SettingBase* s = Find(setting)) {
        if (std::string text = s->GetText(); !text.empty()) caps.push_back(KeyCapName(text));
      }
      return caps;
    };
    r.locked = [setting] { return HeldAbove(setting); };
    r.listen.begin = [capture] { capture->Begin(); };
    r.listen.end = [] {};
    r.listen.poll = [capture, overlays, index, setting, save, &input](const PadState&,
                                                                    std::string* message) {
      const std::optional<rex::KeyChord> got = capture->Poll(false);
      if (!got) {
        return capture->WasCanceled() ? ListenResult::kCanceled : ListenResult::kWaiting;
      }
      const std::string text = input.FormatKeyChord(*got);
      // A key another overlay had moves here.
      std::string moved_from;
      for (size_t other = 0; other < overlays->size(); ++other) {
        if (other == index) continue;
        rex::SettingBase* s = Find("ui.bind." + (*overlays)[other].overlay);
        if (s && s->GetText() == text && !HeldAbove("ui.bind." + (*overlays)[other].overlay)) {
          (void)s->SetText(rex::SettingLayer::kRuntime, "");
          moved_from = (*overlays)[other].label;
        }
      }
      rex::SettingBase* s = Find(setting);
      if (!s || !s->SetText(rex::SettingLayer::kRuntime, text)) {
        *message = "That key can't be used here";
        return ListenResult::kBound;
      }
      REXLOG_INFO("dock-ui: key rows: {} = {}", setting, text);
      std::string error = Saved(*save);
      *message = !error.empty()        ? error
                 : !moved_from.empty() ? KeyCapName(text) + " moved here from " + moved_from
                                       : std::string();
      return ListenResult::kBound;
    };
    r.listen.clear = [setting, save] {
      rex::SettingBase* s = Find(setting);
      if (!s || !s->SetText(rex::SettingLayer::kRuntime, "")) return std::string("Couldn't unbind it");
      return Saved(*save);
    };
    rows.push_back(std::move(r));
  }

  // --- The keyboard as a controller ----------------------------------------------------------------
  if (options.controller_keys) {
    rex::hid::IBindingSet& set = input.GetKeyBindings();
    for (const PadKey& key : kPadKeys) {
      const std::optional<size_t> found = set.FindBySetting(key.setting);
      if (!found) continue;
      const size_t binding = *found;
      SettingRow r;
      r.section = options.section;
      r.label = key.label;
      r.help = std::string("Keys for the controller's ") + key.label +
               " while Keyboard as a controller is on. A new key replaces the first one; Delete "
               "unbinds them all.";
      r.keys = [&set, binding] {
        std::vector<std::string> caps;
        for (const rex::InputSource& source : set.GetSources(binding)) {
          if (std::string text = rex::InputSourceToString(source); !text.empty()) {
            caps.push_back(KeyCapName(text));
          }
        }
        return caps;
      };
      const std::string setting = key.setting;
      r.locked = [setting] { return HeldAbove(setting); };
      r.listen.begin = [capture] { capture->Begin(); };
      r.listen.end = [] {};
      r.listen.poll = [capture, &set, binding, save, setting](const PadState&, std::string* message) {
        const std::optional<rex::KeyChord> chord = capture->Poll(true);
        if (!chord) {
          return capture->WasCanceled() ? ListenResult::kCanceled : ListenResult::kWaiting;
        }
        rex::InputSource source;
        source.type = rex::InputSourceType::kKey;
        source.code = static_cast<uint16_t>(chord->key);
        source.modifiers = chord->modifiers;
        const std::optional<rex::InputSource> got = source;
        // A key another button had moves here.
        std::string moved_from;
        for (const size_t other : set.FindConflicts(binding, *got)) {
          std::vector<rex::InputSource> sources = set.GetSources(other);
          std::erase_if(sources, [&](const rex::InputSource& s) { return rex::IsSameInput(s, *got); });
          set.SetSources(other, sources);
          for (const PadKey& k : kPadKeys) {
            if (set.FindBySetting(k.setting) == other) moved_from = k.label;
          }
        }
        // It replaces the first key; the others stay, and none is kept twice.
        const std::vector<rex::InputSource> old = set.GetSources(binding);
        std::vector<rex::InputSource> sources = {*got};
        for (size_t i = 1; i < old.size(); ++i) {
          if (!rex::IsSameInput(old[i], *got)) sources.push_back(old[i]);
        }
        if (!set.SetSources(binding, sources)) {
          *message = "That key can't be used here";
          return ListenResult::kBound;
        }
        const std::string text = rex::InputSourceToString(*got);
        REXLOG_INFO("dock-ui: key rows: {} first key = {}", setting, text);
        std::string error = Saved(*save);
        *message = !error.empty()        ? error
                   : !moved_from.empty() ? KeyCapName(text) + " moved here from " + moved_from
                                         : std::string();
        return ListenResult::kBound;
      };
      r.listen.clear = [&set, binding, save] {
        if (!set.Clear(binding)) return std::string("Couldn't unbind it");
        return Saved(*save);
      };
      rows.push_back(std::move(r));
    }
  }
  return rows;
}

std::vector<std::string> KeyRowSettings(const KeyRowsOptions& options) {
  std::vector<std::string> names;
  for (const OverlayKey& key : options.overlay_keys) names.push_back("ui.bind." + key.overlay);
  if (options.controller_keys) {
    for (const PadKey& key : kPadKeys) names.emplace_back(key.setting);
  }
  return names;
}

}  // namespace dock::rex13
