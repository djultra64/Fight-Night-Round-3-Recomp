// Work by djultra64.
#include "report.h"
#include "platform.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>

namespace fnr3::launcher {
namespace {
constexpr size_t kLongestFailure = 500;

bool separator(char value) { return value == '/' || value == '\\'; }

char fold(char value) {
#if defined(_WIN32) || defined(FNR3_TEST_WINDOWS_PATHS)
  if (value >= 'A' && value <= 'Z') return char(value - 'A' + 'a');
  if (value == '\\') return '/';
#endif
  return value;
}

// Where a path that starts here ends, or 0. Every separator after the first one
// also matches a run of them: escaped text writes C:\\\\Users for C:\\Users.
size_t match_end(std::string_view text, size_t at, std::string_view wanted) {
  for (size_t i = 0; i < wanted.size(); ++i, ++at) {
    if (at >= text.size() || fold(text[at]) != fold(wanted[i])) return 0;
    if (i && separator(wanted[i]))
      while (at + 1 < text.size() && separator(text[at + 1])) ++at;
  }
  return at;
}

// End of an account name that starts at this position. It may contain spaces
// when a separator follows on the same line; otherwise the first space ends it.
size_t name_end(std::string_view text, size_t at) {
  const auto end = std::min(text.find_first_of("/\\\"'\r\n", at), text.size());
  if (end < text.size() && separator(text[end])) return end;
  return std::min(text.find(' ', at), end);
}

struct Location { std::string_view before, after; };
constexpr std::array<Location, 7> kLocations{{
    {"/var/home/", "~"}, {"/home/", "~"}, {"/Users/", "~"}, {"\\Users\\", "~"},
    {"/run/media/", "/run/media/*"}, {"/media/", "/media/*"}, {"\\Documents and Settings\\", "~"}}};
}  // namespace

// Names may hold any other character, so only these can continue one.
static bool continues_name(char value) {
  return std::isalnum(static_cast<unsigned char>(value)) || value == '_' || value == '-' || value == '.';
}

// A log is a record of a failure: replace it whole or leave it as it was.
static void replace_text(const fs::path& file, std::string_view text) {
  auto temporary = file;
  temporary += ".tmp";
  write_text(temporary, text);
  fs::rename(temporary, file);
}

std::string redact(std::string_view text, const std::vector<std::string>& homes) {
  std::string result;
  result.reserve(text.size());
  for (size_t at = 0; at < text.size();) {
    size_t next = 0;
    // A path starts here, not in the middle of another name such as /srv/home.
    // Another separator before it does not make it one: file:///home, //home.
    const bool start = at == 0 || !continues_name(text[at - 1]);
    if (start)
      for (const auto& home : homes)
        if (const auto end = match_end(text, at, home); end == text.size() || (end && !continues_name(text[end])))
          next = std::max(next, end);
    if (next) { result += '~'; at = next; continue; }
    const bool drive = start && at + 2 < text.size() && text[at + 1] == ':' && separator(text[at + 2]) &&
                       std::isalpha(static_cast<unsigned char>(text[at]));
    size_t root = drive ? at + 2 : at;
    while (drive && root + 1 < text.size() && separator(text[root + 1])) ++root;
    if (drive || (start && separator(text[at])))
      for (const auto& [before, after] : kLocations)
        // Windows folds separators, but game:\media is not the /media of Linux.
        if (const auto name = before.front() == '/' && text[root] != '/' ? 0 : match_end(text, root, before);
            name && name_end(text, name) > name) {
          result += after;
          next = name_end(text, name);
          break;
        }
    if (next) at = next;
    else result += text[at++];
  }
  return result;
}

std::vector<std::string> home_folders() {
  std::vector<std::string> homes;
  for (const auto* name : {"USERPROFILE", "HOME"}) {
    auto value = getenv_utf8(name);
    if (value.empty()) continue;
    std::error_code error;
    const auto resolved = fs::weakly_canonical(path_from_utf8(value), error);
    for (auto home : {value, error ? value : path_utf8(resolved)}) {
      while (home.size() > 1 && separator(home.back())) home.pop_back();
      // Never treat a drive or the file system root as a personal folder.
      if (home.size() > 3 && std::find(homes.begin(), homes.end(), home) == homes.end()) homes.push_back(home);
    }
  }
  return homes;
}

std::string first_failure(std::string_view log) {
  while (!log.empty()) {
    const auto end = std::min(log.find('\n'), log.size());
    auto line = log.substr(0, end);
    log.remove_prefix(std::min(end + 1, log.size()));
    // [time] [level] [category] ... The level is always the second field.
    const auto level = line.find("] [");
    if (level == std::string_view::npos || line.front() != '[') continue;
    const auto field = line.substr(level + 3);
    if (!field.starts_with("error]") && !field.starts_with("critical]")) continue;
    while (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    size_t size = std::min(line.size(), kLongestFailure);
    while (size < line.size() && size && (static_cast<unsigned char>(line[size]) & 0xC0) == 0x80) --size;
    return std::string(line.substr(0, size));
  }
  return {};
}

std::string package_identity(const fs::path& package) {
  try {
    const auto file = package / "package-manifest.json";
    return read_json(file).at("version").get<std::string>() + ", package " + sha256_file(file).substr(0, 12);
  } catch (const std::exception&) {
    return "unknown package";
  }
}

std::string exit_text(int code) {
#ifdef _WIN32
  // Windows reports a crash as an NTSTATUS value.
  if (static_cast<uint32_t>(code) >= 0xC0000000u) {
    char text[32];
    std::snprintf(text, sizeof text, "crash 0x%08X", static_cast<uint32_t>(code));
    return text;
  }
#else
  if (code > 128 && code < 160) {
    const int signal = code - 128;
    const char* name = signal == 4 ? " (illegal instruction)" : signal == 6 ? " (abort)" : signal == 7 ? " (bus error)"
                     : signal == 8 ? " (arithmetic error)" : signal == 9 ? " (killed)" : signal == 11 ? " (memory access)"
                     : signal == 15 ? " (terminated)" : "";
    return "signal " + std::to_string(signal) + name;
  }
#endif
  return "code " + std::to_string(code);
}

std::string close_log(const fs::path& log, const std::string& stamp, int code, double seconds) {
  const auto homes = home_folders();
  std::string failure;
  // Older parts of a rotated log are named runtime.1.log, runtime.2.log... The
  // failure that started it all is in the oldest part that has one.
  for (int part = 1;; ++part) {
    auto rotated = log;
    rotated.replace_filename(path_from_utf8(path_utf8(log.stem()) + "." + std::to_string(part) + path_utf8(log.extension())));
    std::error_code error;
    if (!fs::is_regular_file(rotated, error)) break;
    const auto text = read_text(rotated), clean = redact(text, homes);
    if (clean != text) replace_text(rotated, clean);
    if (auto found = first_failure(clean); !found.empty()) failure = std::move(found);
  }
  auto text = redact(read_text(log), homes);
  if (failure.empty()) failure = first_failure(text);
  if (!text.empty() && text.back() != '\n') text += '\n';
  char elapsed[32];
  std::snprintf(elapsed, sizeof elapsed, "%.1f", seconds);
  text += "[" + stamp + "] [info] [launcher] Game ended with " + exit_text(code) + " after " + elapsed +
          " s. First error: " + (failure.empty() ? "none" : failure) + "\n";
  replace_text(log, text);
  return failure;
}
}  // namespace fnr3::launcher
