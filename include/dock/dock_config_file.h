// Writes one setting into a TOML settings file the player may also edit by hand: only that
// setting's line changes, and comments, other settings, tables and line endings stay as they were.
// The settings menus save through it (the ReX layer's to the game's <game>.toml).

#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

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

}  // namespace dock
