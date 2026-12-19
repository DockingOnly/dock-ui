// Writes one setting into a TOML settings file the player may also edit by hand: only that
// setting's line changes, and comments, other settings, tables and line endings stay as they were.
// The settings menus save through it (the ReX layer's to the game's <game>.toml). Below it, safe
// start for "Next start" settings.

#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dock {

// Writes `key = toml_value` (toml_value as TOML text: true, 2, "fsr") at the file's top level:
// replacing the key's top-level line (and dropping later duplicates there), else adding one above
// the first [table], where it would read as that table's. With no value, removes the key's
// top-level lines. A missing file is created. Keys inside tables are never touched. The file is
// replaced whole (a temporary file, then a rename), so a crash never leaves half of it. Returns
// false, with what went wrong in `problem`, if it couldn't be written. Not thread-safe for one
// file: callers that write from more than one thread hold a lock.
bool WriteTomlLine(const std::filesystem::path& file, std::string_view key,
                   std::optional<std::string_view> toml_value, std::string* problem = nullptr);

// The value of `key`'s top-level line as TOML text (true, 2, "fsr"), or nothing when the file has
// no such line (or there is no file). The first line wins, as WriteTomlLine keeps it.
std::optional<std::string> ReadTomlLine(const std::filesystem::path& file, std::string_view key);

// --- Safe start --------------------------------------------------------------------------------
//
// A "Next start" setting can keep the game from starting (a render size the GPU can't take, say).
// Safe start puts back the settings that last worked after a launch that tried new ones and never
// got going:
//
//   NoteSafeStart(config, key);   // before a "Next start" choice is saved (the settings menu)
//   CheckSafeStart(config);       // each launch, before the settings file is read
//   ConfirmSafeStart(config);     // once the launch got going (the game's first frame)
//
// The note is a file beside the settings file (SafeStartPath): each key's line as it was before
// the first change since a launch last got going. CheckSafeStart marks it tried; a launch that
// finds it marked follows one that never got going (it crashed or hung, or was closed first), and
// writes the noted lines back before they are read. A note made while a tried one is still there
// starts a new one: the menu is in use, so the tried settings work.
//
// Not thread-safe for one file: callers keep each file's calls on one thread, or hold a lock.

// <settings file>.safe-start
std::filesystem::path SafeStartPath(const std::filesystem::path& config);

// Notes `key`'s line as the settings file has it now, unless the note has the key already (its
// first line is the one that worked). Returns false, with what went wrong, if it couldn't.
bool NoteSafeStart(const std::filesystem::path& config, std::string_view key,
                   std::string* problem = nullptr);

struct SafeStartCheck {
  // This launch tries noted changes: call ConfirmSafeStart once it gets going.
  bool trying = false;
  // The keys put back, after a launch that never got going.
  std::vector<std::string> restored;
  // What went wrong, if anything: a line that couldn't be put back, a note that couldn't be marked.
  std::string problem;
};
SafeStartCheck CheckSafeStart(const std::filesystem::path& config);

// The launch got going: drops a tried note. One made since, untried, stays for the next launch.
void ConfirmSafeStart(const std::filesystem::path& config);

}  // namespace dock
