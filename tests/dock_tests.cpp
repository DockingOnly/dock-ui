// Dock UI's tests: the core's logic, run headless (ImGui with no window or renderer).
//
//   cmake -S . -B out/tests -DDOCK_UI_TESTS=ON && cmake --build out/tests && ctest --test-dir out/tests
//
// Each test is a function; CHECK records a failure and goes on. Time moves by the frames each test
// draws (ImGui::GetTime follows io.DeltaTime), so the 15 s and 3 s waits take no real time.

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

#include <imgui.h>

#include <dock/dock_achievements_sheet.h>
#include <dock/dock_config_file.h>
#include <dock/dock_settings.h>
#include <dock/dock_toast_stack.h>

namespace {

int g_failures = 0;
int g_checks = 0;
const char* g_test = "";

#define CHECK(cond)                                                                  \
  do {                                                                               \
    ++g_checks;                                                                      \
    if (!(cond)) {                                                                   \
      ++g_failures;                                                                  \
      std::printf("  FAIL %s, line %d: %s\n", g_test, __LINE__, #cond);              \
    }                                                                                \
  } while (0)

#define CHECK_EQ(got, want)                                                          \
  do {                                                                               \
    ++g_checks;                                                                      \
    const auto got_ = (got);                                                         \
    const auto want_ = (want);                                                       \
    if (!(got_ == want_)) {                                                          \
      ++g_failures;                                                                  \
      std::ostringstream out_;                                                       \
      out_ << "got [" << got_ << "], want [" << want_ << "]";                        \
      std::printf("  FAIL %s, line %d: %s == %s: %s\n", g_test, __LINE__, #got, #want, \
                  out_.str().c_str());                                               \
    }                                                                                \
  } while (0)

// --- ImGui with no window --------------------------------------------------------------------

struct ImGuiHost {
  ImGuiHost() {
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(1920.0f, 1080.0f);
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    // Textures are the (absent) renderer's to upload; ImGui only needs to be told someone will.
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    io.Fonts->AddFontDefault();  // dock::AddFonts never runs: Dock UI falls back to this
  }
  ~ImGuiHost() { ImGui::DestroyContext(); }
};

// One frame of `dt` seconds around `draw`. Returns what it returned.
bool Frame(const std::function<bool(ImGuiIO&)>& draw, float dt = 1.0f / 60.0f) {
  ImGuiIO& io = ImGui::GetIO();
  io.DeltaTime = dt;
  ImGui::NewFrame();
  const bool result = draw(io);
  ImGui::Render();
  return result;
}

// Frames of 1/20 s for `seconds`. Returns the last frame's result.
bool Run(const std::function<bool(ImGuiIO&)>& draw, float seconds) {
  bool result = true;
  for (float t = 0.0f; t < seconds; t += 0.05f) result = Frame(draw, 0.05f);
  return result;
}

// --- The settings-file writer ------------------------------------------------------------------

struct TempFile {
  std::filesystem::path path;
  TempFile() {
    path = std::filesystem::temp_directory_path() / "dock_ui_tests";
    std::filesystem::create_directories(path);
    path /= "settings.toml";
    std::filesystem::remove(path);
  }
  ~TempFile() {
    std::error_code ec;
    std::filesystem::remove(path, ec);
  }
  std::string Read() const {
    std::ifstream in(path, std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
  }
  void Write(const char* text) const { std::ofstream(path, std::ios::binary) << text; }
};

void TestWriterNewFile() {
  TempFile f;
  CHECK(dock::WriteTomlLine(f.path, "vsync", "false"));
  CHECK_EQ(f.Read(), std::string("vsync = false\n"));
}

void TestWriterReplacesTopLevelOnly() {
  TempFile f;
  f.Write("# hi\nvsync = true\nvsync_x = 3\n\n[log]\nvsync = 1\n");
  CHECK(dock::WriteTomlLine(f.path, "vsync", "false"));
  CHECK_EQ(f.Read(), std::string("# hi\nvsync = false\nvsync_x = 3\n\n[log]\nvsync = 1\n"));
}

void TestWriterAddsAboveFirstTable() {
  TempFile f;
  f.Write("# hi\nvsync = false\n\n[log]\nvsync = 1\n");
  CHECK(dock::WriteTomlLine(f.path, "fullscreen", "true"));
  CHECK_EQ(f.Read(), std::string("# hi\nvsync = false\nfullscreen = true\n\n[log]\nvsync = 1\n"));
}

void TestWriterRemoves() {
  TempFile f;
  f.Write("# hi\nvsync = false\nfullscreen = true\n\n[log]\nvsync = 1\n");
  CHECK(dock::WriteTomlLine(f.path, "vsync", std::nullopt));
  CHECK_EQ(f.Read(), std::string("# hi\nfullscreen = true\n\n[log]\nvsync = 1\n"));
}

void TestWriterKeepsCrlfAndDropsDuplicates() {
  TempFile f;
  f.Write("a = 1\r\n  a=2\r\nb = 3\r\n");
  CHECK(dock::WriteTomlLine(f.path, "a", "5"));
  CHECK_EQ(f.Read(), std::string("a = 5\r\nb = 3\r\n"));
}

void TestWriterAddsBeforeTrailingBlankLines() {
  TempFile f;
  f.Write("x = 1\n\n\n");
  CHECK(dock::WriteTomlLine(f.path, "y", "2"));
  CHECK_EQ(f.Read(), std::string("x = 1\ny = 2\n\n\n"));
}

void TestWriterReportsAFolderItCantWrite() {
  std::string problem;
  const auto missing = std::filesystem::temp_directory_path() / "dock_ui_tests_no_such_dir" / "x.toml";
  CHECK(!dock::WriteTomlLine(missing, "a", "1", &problem));
  CHECK(!problem.empty());
}

void TestReadTomlLine() {
  TempFile f;
  CHECK(!dock::ReadTomlLine(f.path, "vsync"));  // no file
  f.Write("# hi\n  vsync = true # on\nvsync = false\nvsync_x = 3\nname = \"a = b\"\n[log]\nlevel = 1\n");
  CHECK_EQ(dock::ReadTomlLine(f.path, "vsync").value_or("-"), std::string("true # on"));
  CHECK_EQ(dock::ReadTomlLine(f.path, "name").value_or("-"), std::string("\"a = b\""));
  CHECK(!dock::ReadTomlLine(f.path, "level"));  // in a table
  CHECK(!dock::ReadTomlLine(f.path, "vsync_"));
}

// --- Safe start --------------------------------------------------------------------------------

struct SafeStartFiles : TempFile {
  ~SafeStartFiles() {
    std::error_code ec;
    std::filesystem::remove(dock::SafeStartPath(path), ec);
  }
  bool HasNote() const { return std::filesystem::exists(dock::SafeStartPath(path)); }
};

void TestSafeStartPutsBackAfterALaunchThatNeverGotGoing() {
  SafeStartFiles f;
  f.Write("render = 1\n\n[log]\nmsaa = 9\n");
  CHECK(dock::NoteSafeStart(f.path, "render"));
  CHECK(dock::NoteSafeStart(f.path, "msaa"));  // no top-level line: put back as none
  CHECK(dock::WriteTomlLine(f.path, "render", "2"));
  CHECK(dock::WriteTomlLine(f.path, "msaa", "4"));
  const std::string changed = f.Read();

  dock::SafeStartCheck first = dock::CheckSafeStart(f.path);  // the launch that tries them
  CHECK(first.trying);
  CHECK(first.restored.empty());
  CHECK_EQ(f.Read(), changed);

  dock::SafeStartCheck second = dock::CheckSafeStart(f.path);  // it never got going
  CHECK(!second.trying);
  CHECK_EQ(second.restored.size(), size_t(2));
  CHECK(second.problem.empty());
  CHECK_EQ(f.Read(), std::string("render = 1\n\n[log]\nmsaa = 9\n"));
  CHECK(!f.HasNote());
  CHECK(!dock::CheckSafeStart(f.path).trying);  // nothing left to try
}

void TestSafeStartConfirmedKeepsTheChanges() {
  SafeStartFiles f;
  f.Write("render = 1\n");
  CHECK(dock::NoteSafeStart(f.path, "render"));
  CHECK(dock::WriteTomlLine(f.path, "render", "2"));
  dock::ConfirmSafeStart(f.path);  // untried: stays
  CHECK(f.HasNote());
  CHECK(dock::CheckSafeStart(f.path).trying);
  dock::ConfirmSafeStart(f.path);
  CHECK(!f.HasNote());
  CHECK(dock::CheckSafeStart(f.path).restored.empty());
  CHECK_EQ(f.Read(), std::string("render = 2\n"));
}

void TestSafeStartKeepsTheValueThatWorked() {
  SafeStartFiles f;
  f.Write("render = 1\n");
  CHECK(dock::NoteSafeStart(f.path, "render"));
  CHECK(dock::WriteTomlLine(f.path, "render", "2"));
  CHECK(dock::NoteSafeStart(f.path, "render"));  // changed again before a launch: 1 still worked
  CHECK(dock::WriteTomlLine(f.path, "render", "3"));
  CHECK(dock::CheckSafeStart(f.path).trying);
  CHECK_EQ(dock::CheckSafeStart(f.path).restored.size(), size_t(1));
  CHECK_EQ(f.Read(), std::string("render = 1\n"));
}

void TestSafeStartNewNoteWhileOneIsTried() {
  SafeStartFiles f;
  f.Write("render = 1\nmsaa = 2\n");
  CHECK(dock::NoteSafeStart(f.path, "render"));
  CHECK(dock::WriteTomlLine(f.path, "render", "2"));
  CHECK(dock::CheckSafeStart(f.path).trying);
  // The menu is in use on the tried launch: render = 2 works, and msaa starts a new note.
  CHECK(dock::NoteSafeStart(f.path, "msaa"));
  CHECK(dock::WriteTomlLine(f.path, "msaa", "8"));
  dock::ConfirmSafeStart(f.path);  // the new note is untried: it stays
  CHECK(f.HasNote());
  CHECK(dock::CheckSafeStart(f.path).trying);
  CHECK_EQ(dock::CheckSafeStart(f.path).restored.size(), size_t(1));
  CHECK_EQ(f.Read(), std::string("render = 2\nmsaa = 2\n"));
}

// --- The settings sheet ----------------------------------------------------------------------------

// A setting the rows read and write. Labels differ per test: the sheet remembers each row's value
// at launch for the whole process, by section and label.
struct Value {
  int now = 0;
  int chosen = 0;  // calls to choose
};

dock::SettingRow Row(std::string label, Value& v, int count = 3, std::string section = "Display") {
  dock::SettingRow r;
  r.section = std::move(section);
  r.label = std::move(label);
  for (int i = 0; i < count; ++i) r.choices.push_back("Choice " + std::to_string(i));
  r.current = [&v] { return v.now; };
  r.choose = [&v](int i) {
    v.now = i;
    ++v.chosen;
    return std::string();
  };
  return r;
}

bool Draw(dock::SettingsSheet& sheet, ImGuiIO& io) { return sheet.Draw(io); }

// Opens the sheet on `rows` and draws a frame, so it's ready for input.
void Open(dock::SettingsSheet& sheet, std::vector<dock::SettingRow> rows) {
  sheet.SetRows(std::move(rows));
  sheet.Open();
  Frame([&](ImGuiIO& io) { return Draw(sheet, io); });
}

// Sends a key press and draws the frame that handles it.
void Press(dock::SettingsSheet& sheet, dock::SheetInput input) {
  sheet.Send(input);
  Frame([&](ImGuiIO& io) { return Draw(sheet, io); });
}

void TestSheetRightAndLeftStep() {
  Value v;
  dock::SettingsSheet sheet;
  Open(sheet, {Row("Step", v)});
  Press(sheet, dock::SheetInput::kRight);
  CHECK_EQ(v.now, 1);
  Press(sheet, dock::SheetInput::kLeft);
  CHECK_EQ(v.now, 0);
}

void TestSheetStopsAtTheEnds() {
  Value v{.now = 2};
  dock::SettingsSheet sheet;
  Open(sheet, {Row("Ends", v)});
  Press(sheet, dock::SheetInput::kRight);
  CHECK_EQ(v.now, 2);
  CHECK_EQ(v.chosen, 0);
  v.now = 0;
  Press(sheet, dock::SheetInput::kLeft);
  CHECK_EQ(v.now, 0);
  CHECK_EQ(v.chosen, 0);
}

void TestSheetAcceptGoesRound() {
  Value v{.now = 2};
  dock::SettingsSheet sheet;
  Open(sheet, {Row("Round", v)});
  Press(sheet, dock::SheetInput::kAccept);
  CHECK_EQ(v.now, 0);
}

void TestSheetCustomValueStartsAtAnEnd() {
  Value v{.now = -1};  // none of the choices: shown as "Custom"
  dock::SettingsSheet sheet;
  Open(sheet, {Row("Custom", v)});
  Press(sheet, dock::SheetInput::kLeft);
  CHECK_EQ(v.now, 2);
}

void TestSheetLockedRowDoesntChange() {
  Value v;
  dock::SettingRow r = Row("Locked", v);
  r.locked = [] { return true; };
  dock::SettingsSheet sheet;
  Open(sheet, {r});
  Press(sheet, dock::SheetInput::kRight);
  Press(sheet, dock::SheetInput::kAccept);
  CHECK_EQ(v.chosen, 0);
}

void TestSheetButtonRow() {
  int pressed = 0;
  dock::SettingRow r;
  r.section = "Diagnostics";
  r.label = "Open the logs folder";
  r.button = "Open";
  r.press = [&] { ++pressed; };
  dock::SettingsSheet sheet;
  Open(sheet, {r});
  Press(sheet, dock::SheetInput::kAccept);
  CHECK_EQ(pressed, 1);
}

void TestSheetDownMovesFocus() {
  Value a, b;
  dock::SettingsSheet sheet;
  Open(sheet, {Row("Focus A", a), Row("Focus B", b)});
  Press(sheet, dock::SheetInput::kDown);
  Press(sheet, dock::SheetInput::kRight);
  CHECK_EQ(a.now, 0);
  CHECK_EQ(b.now, 1);
}

void TestSheetSectionsTurn() {
  Value a, b;
  dock::SettingsSheet sheet;
  Open(sheet, {Row("Tab A", a, 3, "Display"), Row("Tab B", b, 3, "Audio")});
  Press(sheet, dock::SheetInput::kNextSection);
  Press(sheet, dock::SheetInput::kRight);
  CHECK_EQ(a.now, 0);
  CHECK_EQ(b.now, 1);
  Press(sheet, dock::SheetInput::kNextSection);  // goes round to the first
  Press(sheet, dock::SheetInput::kRight);
  CHECK_EQ(a.now, 1);
}

void TestSheetConfirmGoesBackAfter15Seconds() {
  Value v;
  dock::SettingRow r = Row("Window mode (back)", v);
  r.confirm = true;
  dock::SettingsSheet sheet;
  Open(sheet, {r});
  Press(sheet, dock::SheetInput::kRight);
  CHECK_EQ(v.now, 1);
  Run([&](ImGuiIO& io) { return Draw(sheet, io); }, 14.0f);
  CHECK_EQ(v.now, 1);  // still asking
  Run([&](ImGuiIO& io) { return Draw(sheet, io); }, 1.5f);
  CHECK_EQ(v.now, 0);  // put back
}

void TestSheetConfirmKept() {
  Value v;
  dock::SettingRow r = Row("Window mode (kept)", v);
  r.confirm = true;
  dock::SettingsSheet sheet;
  Open(sheet, {r});
  Press(sheet, dock::SheetInput::kRight);
  Press(sheet, dock::SheetInput::kAccept);  // keep it
  Run([&](ImGuiIO& io) { return Draw(sheet, io); }, 16.0f);
  CHECK_EQ(v.now, 1);
}

void TestSheetConfirmBackOnClose() {
  Value v;
  dock::SettingRow r = Row("Window mode (B)", v);
  r.confirm = true;
  dock::SettingsSheet sheet;
  Open(sheet, {r});
  Press(sheet, dock::SheetInput::kRight);
  Press(sheet, dock::SheetInput::kClose);  // B: put it back, the sheet stays
  CHECK_EQ(v.now, 0);
  CHECK(!sheet.closing());
  Press(sheet, dock::SheetInput::kRight);
  sheet.Close();  // closed without an answer: put back too
  CHECK_EQ(v.now, 0);
}

void TestSheetConfirmOnlyThatRowWhileAsking() {
  Value a, b;
  dock::SettingRow r = Row("Display (asking)", a);
  r.confirm = true;
  dock::SettingsSheet sheet;
  Open(sheet, {r, Row("Other (asking)", b)});
  Press(sheet, dock::SheetInput::kRight);
  Press(sheet, dock::SheetInput::kDown);  // ignored while asking
  Press(sheet, dock::SheetInput::kRight);  // tries the next value on the asking row
  CHECK_EQ(a.now, 2);
  CHECK_EQ(b.chosen, 0);
}

void TestSheetRestartAsked() {
  Value v;
  int restarts = 0;
  dock::SettingRow r = Row("Resolution (restart)", v);
  r.next_start = true;
  dock::SettingsSheet sheet({.restart = [&] { ++restarts; }});
  Open(sheet, {r});
  Press(sheet, dock::SheetInput::kRight);
  Press(sheet, dock::SheetInput::kAccept);  // "Restart now?" yes
  CHECK_EQ(restarts, 1);
  CHECK_EQ(v.now, 1);
}

void TestSheetRestartLater() {
  Value v;
  int restarts = 0;
  dock::SettingRow r = Row("Resolution (later)", v);
  r.next_start = true;
  dock::SettingsSheet sheet({.restart = [&] { ++restarts; }});
  Open(sheet, {r});
  Press(sheet, dock::SheetInput::kRight);
  Press(sheet, dock::SheetInput::kClose);  // "Later": the sheet stays open
  CHECK(!sheet.closing());
  CHECK_EQ(restarts, 0);
  Press(sheet, dock::SheetInput::kRestart);  // X / R still restarts while it waits
  CHECK_EQ(restarts, 1);
}

void TestSheetNoRestartWhenChangedBack() {
  Value v;
  int restarts = 0;
  dock::SettingRow r = Row("Resolution (back)", v);
  r.next_start = true;
  dock::SettingsSheet sheet({.restart = [&] { ++restarts; }});
  Open(sheet, {r});
  Press(sheet, dock::SheetInput::kRight);
  Press(sheet, dock::SheetInput::kLeft);   // back to the launch value: nothing waits
  Press(sheet, dock::SheetInput::kRestart);
  CHECK_EQ(restarts, 0);
  Press(sheet, dock::SheetInput::kAccept);  // steps the value instead of restarting
  CHECK_EQ(v.now, 1);
  CHECK_EQ(restarts, 0);
}

void TestSheetRestartIf() {
  Value v;
  int restarts = 0;
  dock::SettingRow r = Row("Frame rate (restart if)", v, 4);
  r.next_start = true;
  r.restart_if = [](int launch, int now) { return (launch >= 2) != (now >= 2); };
  dock::SettingsSheet sheet({.restart = [&] { ++restarts; }});
  Open(sheet, {r});
  Press(sheet, dock::SheetInput::kRight);    // 0 -> 1: no restart needed
  Press(sheet, dock::SheetInput::kRestart);
  CHECK_EQ(restarts, 0);
  Press(sheet, dock::SheetInput::kRight);    // 1 -> 2: crosses, so it waits
  Press(sheet, dock::SheetInput::kRestart);
  CHECK_EQ(restarts, 1);
}

void TestSheetRestoreDefaultsAsksTwice() {
  Value v;
  int restored = 0;
  dock::SettingsSheet sheet({.restore_defaults = [&] {
    ++restored;
    return std::string();
  }});
  Open(sheet, {Row("Defaults", v)});
  Press(sheet, dock::SheetInput::kDefaults);
  CHECK_EQ(restored, 0);
  Press(sheet, dock::SheetInput::kDefaults);
  CHECK_EQ(restored, 1);
  // Too slow: the second press asks again.
  Press(sheet, dock::SheetInput::kDefaults);
  Run([&](ImGuiIO& io) { return Draw(sheet, io); }, 3.5f);
  Press(sheet, dock::SheetInput::kDefaults);
  CHECK_EQ(restored, 1);
}

void TestSheetClosesAndFades() {
  Value v;
  int closed = 0;
  dock::SettingsSheet sheet({.on_close = [&] { ++closed; }});
  Open(sheet, {Row("Close", v)});
  Press(sheet, dock::SheetInput::kClose);
  CHECK(sheet.closing());
  CHECK_EQ(closed, 1);
  CHECK(!Run([&](ImGuiIO& io) { return Draw(sheet, io); }, 1.0f));
}

// The host hands the sheet its pad before every draw, the first one included.
void OpenWithPad(dock::SettingsSheet& sheet, std::vector<dock::SettingRow> rows,
                 const dock::PadState& pad) {
  sheet.SetRows(std::move(rows));
  sheet.Open();
  sheet.SetPad(pad);
  Frame([&](ImGuiIO& io) { return Draw(sheet, io); });
}

void TestSheetPadButtonHeldAtOpenWaits() {
  Value v;
  dock::SettingsSheet sheet;
  dock::PadState pad{.connected = true, .buttons = dock::PadState::kA};
  OpenWithPad(sheet, {Row("Pad", v)}, pad);
  Run([&](ImGuiIO& io) { return Draw(sheet, io); }, 0.5f);
  CHECK_EQ(v.chosen, 0);  // A was down when the sheet opened
  pad.buttons = 0;
  sheet.SetPad(pad);
  Frame([&](ImGuiIO& io) { return Draw(sheet, io); });
  pad.buttons = dock::PadState::kA;
  sheet.SetPad(pad);
  Frame([&](ImGuiIO& io) { return Draw(sheet, io); });
  CHECK_EQ(v.now, 1);
}

void TestSheetPadChordCloses() {
  Value v;
  dock::SettingsSheet sheet;
  dock::PadState pad{.connected = true,
                     .buttons = dock::PadState::kBack | dock::PadState::kStart};
  OpenWithPad(sheet, {Row("Chord", v)}, pad);  // still held from opening it: nothing
  Frame([&](ImGuiIO& io) { return Draw(sheet, io); });
  CHECK(!sheet.closing());
  pad.buttons = 0;
  sheet.SetPad(pad);
  Frame([&](ImGuiIO& io) { return Draw(sheet, io); });
  pad.buttons = dock::PadState::kBack | dock::PadState::kStart;
  sheet.SetPad(pad);
  Frame([&](ImGuiIO& io) { return Draw(sheet, io); });
  CHECK(sheet.closing());
}

void TestSheetRowsReplacedKeepFocus() {
  Value a, b;
  dock::SettingsSheet sheet;
  Open(sheet, {Row("Keep A", a), Row("Keep B", b)});
  Press(sheet, dock::SheetInput::kDown);
  sheet.SetRows({Row("New first", a), Row("Keep A", a), Row("Keep B", b)});
  Press(sheet, dock::SheetInput::kRight);
  CHECK_EQ(b.now, 1);
}

// --- The toast stack ---------------------------------------------------------------------------------

// A stack on ImGui's clock, which the tests' frames move.
struct Toasts : dock::ToastStack {
  Toasts() { SetClock([] { return ImGui::GetTime(); }); }
};

bool DrawToasts(dock::ToastStack& stack, bool ready = true,
                const std::function<ImTextureID(const dock::Unlock&)>& icon = {}) {
  return Frame([&](ImGuiIO& io) { return stack.Draw(io, ready, icon); });
}

void TestToastsEmpty() {
  Toasts stack;
  CHECK(stack.Empty());
  CHECK(!DrawToasts(stack));
}

void TestToastsWaitUntilReady() {
  Toasts stack;
  stack.Push(dock::Notice{.text = "Hello", .seconds = 1.0f});
  Run([&](ImGuiIO& io) { return stack.Draw(io, false, {}); }, 5.0f);
  CHECK(!stack.Empty());
  CHECK(!Run([&](ImGuiIO& io) { return stack.Draw(io, true, {}); }, 2.0f));
  CHECK(stack.Empty());
}

void TestToastsAtLeastASecond() {
  Toasts stack;
  stack.Push(dock::Notice{.text = "Quick", .seconds = 0.1f});
  Run([&](ImGuiIO& io) { return stack.Draw(io, true, {}); }, 0.9f);
  CHECK(!stack.Empty());
}

void TestToastsThreeAtATime() {
  Toasts stack;
  for (int i = 0; i < 4; ++i) {
    stack.Push(dock::Notice{.text = "Toast " + std::to_string(i), .seconds = 1.0f});
  }
  // The first three are gone by 1.8 s; the fourth only started once one left.
  Run([&](ImGuiIO& io) { return stack.Draw(io, true, {}); }, 2.0f);
  CHECK(!stack.Empty());
  Run([&](ImGuiIO& io) { return stack.Draw(io, true, {}); }, 1.5f);
  CHECK(stack.Empty());
}

void TestToastsUnlockAsksForItsIcon() {
  Toasts stack;
  stack.Push(dock::Unlock{.label = "First goal", .gamerscore = 10, .id = 7});
  int asked = 0;
  uint32_t id = 0;
  DrawToasts(stack, true, [&](const dock::Unlock& u) {
    ++asked;
    id = u.id;
    return ImTextureID{};
  });
  CHECK(asked > 0);
  CHECK_EQ(id, 7u);
}

void TestToastsClear() {
  Toasts stack;
  stack.Push(dock::Notice{.text = "Gone"});
  stack.Clear();
  CHECK(stack.Empty());
  CHECK(!DrawToasts(stack));
}

// --- Key rows ------------------------------------------------------------------------------------

struct Listener {
  int begun = 0, polls = 0, ended = 0;
  dock::ListenResult answer = dock::ListenResult::kWaiting;
  std::string message;
};

dock::SettingRow KeyRow(std::string label, Listener& l) {
  dock::SettingRow r;
  r.section = "Keys";
  r.label = std::move(label);
  r.keys = [] { return std::vector<std::string>{"Space"}; };
  r.listen.begin = [&l] { ++l.begun; };
  r.listen.poll = [&l](const dock::PadState&, std::string* message) {
    ++l.polls;
    *message = l.message;
    return l.answer;
  };
  r.listen.end = [&l] { ++l.ended; };
  return r;
}

void TestKeyRowAcceptListens() {
  Listener l;
  dock::SettingsSheet sheet;
  Open(sheet, {KeyRow("Jump key", l)});
  Press(sheet, dock::SheetInput::kAccept);
  CHECK_EQ(l.begun, 1);
  Frame([&](ImGuiIO& io) { return Draw(sheet, io); });
  CHECK(l.polls >= 1);
  CHECK_EQ(l.ended, 0);
  l.answer = dock::ListenResult::kBound;
  Frame([&](ImGuiIO& io) { return Draw(sheet, io); });
  CHECK_EQ(l.ended, 1);
  const int polls = l.polls;
  Frame([&](ImGuiIO& io) { return Draw(sheet, io); });
  CHECK_EQ(l.polls, polls);  // done listening
}

void TestKeyRowPadBCancels() {
  Listener l;
  dock::SettingsSheet sheet;
  Open(sheet, {KeyRow("Shoot key", l)});
  Press(sheet, dock::SheetInput::kAccept);
  dock::PadState pad;
  pad.connected = true;
  sheet.SetPad(pad);
  Frame([&](ImGuiIO& io) { return Draw(sheet, io); });
  pad.buttons = dock::PadState::kB;
  sheet.SetPad(pad);
  Frame([&](ImGuiIO& io) { return Draw(sheet, io); });
  CHECK_EQ(l.ended, 1);
  CHECK(Frame([&](ImGuiIO& io) { return Draw(sheet, io); }));  // still open: B only stopped listening
}

void TestKeyRowCloseStopsListening() {
  Listener l;
  dock::SettingsSheet sheet;
  Open(sheet, {KeyRow("Pass key", l)});
  Press(sheet, dock::SheetInput::kAccept);
  sheet.Close();
  CHECK_EQ(l.ended, 1);
}

void TestKeyRowLeftRightDontListen() {
  Listener l;
  dock::SettingsSheet sheet;
  Open(sheet, {KeyRow("Check key", l)});
  Press(sheet, dock::SheetInput::kRight);
  Press(sheet, dock::SheetInput::kLeft);
  CHECK_EQ(l.begun, 0);
}

// --- Achievements sheet ----------------------------------------------------------------------------

void TestAchievementsSheetOpensAndFades() {
  int lists = 0;
  dock::AchievementsSheet sheet({.list = [&lists] {
    ++lists;
    std::vector<dock::AchievementItem> items(3);
    items[0].label = "Hat trick";
    items[0].gamerscore = 20;
    items[0].unlocked = true;
    items[1].label = "Shutout";
    items[1].gamerscore = 30;
    items[2].label = "Overtime winner";
    items[2].gamerscore = 10;
    return items;
  }});
  sheet.Open();
  for (int i = 0; i < 5; ++i) CHECK(Frame([&](ImGuiIO& io) { return sheet.Draw(io); }));
  CHECK(lists >= 1);
  sheet.Send(dock::SheetInput::kNextSection);
  sheet.Send(dock::SheetInput::kDown);
  CHECK(Frame([&](ImGuiIO& io) { return sheet.Draw(io); }));
  sheet.Close();
  CHECK(sheet.closing());
  bool open = true;
  for (int i = 0; i < 200 && open; ++i) open = Frame([&](ImGuiIO& io) { return sheet.Draw(io); });
  CHECK(!open);
}

struct Test {
  const char* name;
  void (*run)();
};

const Test kTests[] = {
    {"writer: new file", TestWriterNewFile},
    {"writer: replaces top-level only", TestWriterReplacesTopLevelOnly},
    {"writer: adds above the first table", TestWriterAddsAboveFirstTable},
    {"writer: removes", TestWriterRemoves},
    {"writer: keeps CRLF, drops duplicates", TestWriterKeepsCrlfAndDropsDuplicates},
    {"writer: adds before trailing blank lines", TestWriterAddsBeforeTrailingBlankLines},
    {"writer: reports a folder it can't write", TestWriterReportsAFolderItCantWrite},
    {"reader: top-level lines", TestReadTomlLine},
    {"safe start: puts back after a launch that never got going",
     TestSafeStartPutsBackAfterALaunchThatNeverGotGoing},
    {"safe start: confirmed keeps the changes", TestSafeStartConfirmedKeepsTheChanges},
    {"safe start: keeps the value that worked", TestSafeStartKeepsTheValueThatWorked},
    {"safe start: new note while one is tried", TestSafeStartNewNoteWhileOneIsTried},
    {"sheet: right and left step", TestSheetRightAndLeftStep},
    {"sheet: stops at the ends", TestSheetStopsAtTheEnds},
    {"sheet: accept goes round", TestSheetAcceptGoesRound},
    {"sheet: a custom value starts at an end", TestSheetCustomValueStartsAtAnEnd},
    {"sheet: a locked row doesn't change", TestSheetLockedRowDoesntChange},
    {"sheet: button row", TestSheetButtonRow},
    {"sheet: down moves focus", TestSheetDownMovesFocus},
    {"sheet: sections turn", TestSheetSectionsTurn},
    {"sheet: confirm goes back after 15 s", TestSheetConfirmGoesBackAfter15Seconds},
    {"sheet: confirm kept", TestSheetConfirmKept},
    {"sheet: confirm back on B and on close", TestSheetConfirmBackOnClose},
    {"sheet: only the asking row while asking", TestSheetConfirmOnlyThatRowWhileAsking},
    {"sheet: restart asked", TestSheetRestartAsked},
    {"sheet: restart later", TestSheetRestartLater},
    {"sheet: no restart when changed back", TestSheetNoRestartWhenChangedBack},
    {"sheet: restart_if", TestSheetRestartIf},
    {"sheet: restore defaults asks twice", TestSheetRestoreDefaultsAsksTwice},
    {"sheet: closes and fades", TestSheetClosesAndFades},
    {"sheet: a pad button held at open waits", TestSheetPadButtonHeldAtOpenWaits},
    {"sheet: Back and Start close it", TestSheetPadChordCloses},
    {"sheet: rows replaced keep focus", TestSheetRowsReplacedKeepFocus},
    {"toasts: empty", TestToastsEmpty},
    {"toasts: wait until ready", TestToastsWaitUntilReady},
    {"toasts: at least a second", TestToastsAtLeastASecond},
    {"toasts: three at a time", TestToastsThreeAtATime},
    {"toasts: an unlock asks for its icon", TestToastsUnlockAsksForItsIcon},
    {"toasts: clear", TestToastsClear},
    {"key rows: accept listens until bound", TestKeyRowAcceptListens},
    {"key rows: B cancels", TestKeyRowPadBCancels},
    {"key rows: closing stops listening", TestKeyRowCloseStopsListening},
    {"key rows: left and right don't listen", TestKeyRowLeftRightDontListen},
    {"achievements: opens and fades", TestAchievementsSheetOpensAndFades},
};

}  // namespace

int main() {
  ImGuiHost host;
  for (const Test& t : kTests) {
    g_test = t.name;
    const int before = g_failures;
    t.run();
    std::printf("%s %s\n", g_failures == before ? "ok  " : "FAIL", t.name);
  }
  std::printf("\n%d checks, %d failed\n", g_checks, g_failures);
  return g_failures == 0 ? 0 : 1;
}
