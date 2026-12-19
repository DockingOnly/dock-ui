// Dock UI's settings-file line writer. See dock_config_file.h.

#include <dock/dock_config_file.h>

#include <algorithm>
#include <fstream>
#include <utility>
#include <vector>

namespace dock {
namespace {

std::string_view Trim(std::string_view s) {
  const size_t start = s.find_first_not_of(" \t");
  if (start == std::string_view::npos) {
    return {};
  }
  const size_t end = s.find_last_not_of(" \t\r");
  return s.substr(start, end - start + 1);
}

// Whether a line sets `key` at the top level ("key = ...").
bool SetsKey(std::string_view line, std::string_view key) {
  line = Trim(line);
  if (!line.starts_with(key)) {
    return false;
  }
  line.remove_prefix(key.size());
  line = Trim(line);
  return line.starts_with('=');
}

// The value text after `key =` on a line that sets it.
std::string_view ValueOf(std::string_view line, std::string_view key) {
  line = Trim(line);
  line.remove_prefix(key.size());
  line = Trim(line);
  line.remove_prefix(1);  // '='
  return Trim(line);
}

struct Lines {
  std::vector<std::string> lines;
  bool crlf = false;
};

Lines ReadLines(const std::filesystem::path& file_path) {
  Lines out;
  if (std::ifstream in(file_path, std::ios::binary); in) {
    for (std::string l; std::getline(in, l);) {
      if (!l.empty() && l.back() == '\r') {
        out.crlf = true;
        l.pop_back();
      }
      out.lines.push_back(std::move(l));
    }
  }
  return out;
}

// Replaces the file whole: a temporary file, then a rename, so a crash never leaves half of it.
bool ReplaceFile(const std::filesystem::path& file_path, const std::vector<std::string>& lines,
                 bool crlf, std::string* problem) {
  const auto fail = [&](std::string text) {
    if (problem) {
      *problem = std::move(text);
    }
    return false;
  };
  const auto temp = std::filesystem::path(file_path).concat(".tmp");
  {
    std::ofstream file(temp, std::ios::binary | std::ios::trunc);
    if (!file) {
      return fail("can't write " + temp.string());
    }
    for (const auto& l : lines) {
      file << l << (crlf ? "\r\n" : "\n");
    }
    if (!file) {
      return fail("can't write " + temp.string());
    }
  }
  std::error_code ec;
  std::filesystem::rename(temp, file_path, ec);
  if (ec) {
    std::string text = "can't replace " + file_path.string() + ": " + ec.message();
    std::filesystem::remove(temp, ec);
    return fail(std::move(text));
  }
  return true;
}

// --- The safe-start note ---------------------------------------------------------------------
//
//   # (what the file is)
//   tried                      <- CheckSafeStart's mark
//   set render_scale = 2       <- the line the settings file had
//   unset msaa                 <- it had none

constexpr std::string_view kTried = "tried";
constexpr std::string_view kSet = "set ";
constexpr std::string_view kUnset = "unset ";

struct Note {
  bool exists = false;
  bool tried = false;
  std::vector<std::pair<std::string, std::optional<std::string>>> lines;  // key, its value then
};

Note ReadNote(const std::filesystem::path& path) {
  Note note;
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    return note;
  }
  note.exists = true;
  for (std::string l; std::getline(in, l);) {
    std::string_view line = Trim(l);
    if (line == kTried) {
      note.tried = true;
    } else if (line.starts_with(kSet)) {
      line.remove_prefix(kSet.size());
      const size_t eq = line.find('=');
      if (eq != std::string_view::npos && !Trim(line.substr(0, eq)).empty()) {
        note.lines.emplace_back(std::string(Trim(line.substr(0, eq))),
                                std::string(Trim(line.substr(eq + 1))));
      }
    } else if (line.starts_with(kUnset) && !Trim(line.substr(kUnset.size())).empty()) {
      note.lines.emplace_back(std::string(Trim(line.substr(kUnset.size()))), std::nullopt);
    }
  }
  return note;
}

bool WriteNote(const std::filesystem::path& path, const std::filesystem::path& config,
               const Note& note, std::string* problem) {
  std::vector<std::string> out = {
      "# Dock UI safe start: " + config.filename().string() +
          "'s lines from before its \"Next start\" changes,",
      "# put back if a launch with them never gets going. Delete this file to keep the settings."};
  if (note.tried) {
    out.emplace_back(kTried);
  }
  for (const auto& [key, value] : note.lines) {
    out.push_back(value ? std::string(kSet) + key + " = " + *value : std::string(kUnset) + key);
  }
  return ReplaceFile(path, out, false, problem);
}

}  // namespace

std::optional<std::string> ReadTomlLine(const std::filesystem::path& file_path,
                                        std::string_view key) {
  for (const std::string& line : ReadLines(file_path).lines) {
    if (Trim(line).starts_with('[')) {
      break;  // the top level ends at the first table
    }
    if (SetsKey(line, key)) {
      return std::string(ValueOf(line, key));
    }
  }
  return std::nullopt;
}

std::filesystem::path SafeStartPath(const std::filesystem::path& config) {
  return std::filesystem::path(config).concat(".safe-start");
}

bool NoteSafeStart(const std::filesystem::path& config, std::string_view key,
                   std::string* problem) {
  const std::filesystem::path path = SafeStartPath(config);
  Note note = ReadNote(path);
  if (note.tried) {
    note = {};  // the menu is in use, so the tried settings work: a new note
  }
  for (const auto& line : note.lines) {
    if (line.first == key) {
      return true;
    }
  }
  note.lines.emplace_back(std::string(key), ReadTomlLine(config, key));
  return WriteNote(path, config, note, problem);
}

SafeStartCheck CheckSafeStart(const std::filesystem::path& config) {
  SafeStartCheck check;
  const std::filesystem::path path = SafeStartPath(config);
  Note note = ReadNote(path);
  if (!note.exists) {
    return check;
  }
  std::error_code ec;
  if (note.lines.empty()) {
    std::filesystem::remove(path, ec);
    return check;
  }
  if (!note.tried) {
    note.tried = true;
    check.trying = WriteNote(path, config, note, &check.problem);
    return check;
  }
  for (const auto& [key, value] : note.lines) {
    std::string problem;
    const std::optional<std::string_view> line =
        value ? std::optional<std::string_view>(*value) : std::nullopt;
    if (WriteTomlLine(config, key, line, &problem)) {
      check.restored.push_back(key);
    } else {
      check.problem = std::move(problem);
    }
  }
  if (check.problem.empty()) {
    std::filesystem::remove(path, ec);
  }  // else kept, still tried: the next launch puts back what this one couldn't
  return check;
}

void ConfirmSafeStart(const std::filesystem::path& config) {
  const std::filesystem::path path = SafeStartPath(config);
  if (ReadNote(path).tried) {
    std::error_code ec;
    std::filesystem::remove(path, ec);
  }
}

bool WriteTomlLine(const std::filesystem::path& file_path, std::string_view key,
                   std::optional<std::string_view> toml_value, std::string* problem) {
  const auto [lines, crlf] = ReadLines(file_path);
  const std::string line = toml_value ? std::string(key) + " = " + std::string(*toml_value) : "";
  bool replaced = !toml_value;  // removing: nothing to add
  size_t first_table = lines.size();
  std::vector<std::string> out;
  out.reserve(lines.size() + 1);
  for (size_t i = 0; i < lines.size(); ++i) {
    if (first_table == lines.size() && Trim(lines[i]).starts_with('[')) {
      first_table = i;
    }
    if (i < first_table && SetsKey(lines[i], key)) {
      if (!replaced) {
        out.push_back(line);
        replaced = true;
      }
      continue;  // a later duplicate, or the line being removed
    }
    out.push_back(lines[i]);
  }
  if (!replaced) {
    // Above the first table (and the blank lines before it), else at the end.
    size_t at = std::min(first_table, out.size());
    while (at > 0 && Trim(out[at - 1]).empty()) {
      --at;
    }
    out.insert(out.begin() + static_cast<std::ptrdiff_t>(at), line);
  }
  return ReplaceFile(file_path, out, crlf, problem);
}

}  // namespace dock
