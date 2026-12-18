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

}  // namespace

bool WriteTomlLine(const std::filesystem::path& file_path, std::string_view key,
                   std::optional<std::string_view> toml_value, std::string* problem) {
  const auto fail = [&](std::string text) {
    if (problem) {
      *problem = std::move(text);
    }
    return false;
  };
  std::vector<std::string> lines;
  bool crlf = false;
  if (std::ifstream in(file_path, std::ios::binary); in) {
    for (std::string l; std::getline(in, l);) {
      if (!l.empty() && l.back() == '\r') {
        crlf = true;
        l.pop_back();
      }
      lines.push_back(std::move(l));
    }
  }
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

  const auto temp = std::filesystem::path(file_path).concat(".tmp");
  {
    std::ofstream file(temp, std::ios::binary | std::ios::trunc);
    if (!file) {
      return fail("can't write " + temp.string());
    }
    for (const auto& l : out) {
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

}  // namespace dock
