// Player entry point. The setup worker waits for each game process without polling it.
// Work by djultra64.
#include "platform.h"
#include "report.h"
#include "setup.h"

#include <chrono>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <cstdlib>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace fnr3::launcher {
namespace {

Options parse_args(const std::vector<std::string>& args) {
  Options opts;
  opts.managed = getenv_utf8("RECOMPLAUNCHER") == "1" || !getenv_utf8("RECOMPLAUNCHER_DATA").empty();
  bool passthrough = false;
  for (size_t i = 0; i < args.size(); ++i) {
    const std::string& arg = args[i];
    const auto eq = arg.find('=');
    const auto name = arg.substr(0, eq);
    if (!passthrough) {
      if (arg == "--") { passthrough = true; continue; }
      if (arg == "--install") { opts.install = true; continue; }
      if (arg == "--prepare-only") { opts.prepare_only = true; continue; }
      if (arg == "--regenerate-assets") { opts.regenerate = true; continue; }
      if (arg == "--diagnostics") { opts.diagnostics = true; continue; }
      if (arg == "--help" || arg == "-h") {
        std::cout << "Fight Night Round 3 Recomp launcher\n"
                     "  --install                  Import or register a game without starting it\n"
                     "  --iso PATH                 Import a supported USA disc\n"
                     "  --game-data-root PATH      Use a complete extracted game folder\n"
                     "  --prepare-only             Verify and prepare without starting the game\n"
                     "  --user-data-root PATH      Override player profile and save location\n"
                     "  --cache-root PATH          Override shader cache location\n"
                     "  --regenerate-assets        Rebuild menu artwork and controller prompts\n"
                     "  --diagnostics              Enable additional logging\n"
                     "  --                         Pass following arguments to the game\n";
        std::exit(0);
      }
      fs::path* option = nullptr;
      if (name == "--game-data-root") option = &opts.game;
      if (name == "--iso") option = &opts.iso;
      if (name == "--user-data-root") option = &opts.user;
      if (name == "--cache-root") option = &opts.cache;
      if (name == "--game") {
        if (!opts.managed) throw std::runtime_error("Use --iso or --game-data-root for standalone setup.");
        option = &opts.game;
      }
      if (option) {
        if (!option->empty()) throw std::runtime_error("Duplicate path option: " + name);
        if (eq == std::string::npos && (i + 1 == args.size() || args[i + 1].starts_with("--")))
          throw std::runtime_error("Missing path for " + name);
        const auto& value = eq == std::string::npos ? args[++i] : arg.substr(eq + 1);
        if (value.empty()) throw std::runtime_error("Empty path for " + name);
        *option = path_from_utf8(value);
        continue;
      }
    }
    for (auto key : {"--game_data_root", "--user_data_root", "--cache_root",
                     "--fnr3_frontend_root", "--fnr3_glyph_root", "--log_file"}) {
      if (name == key) throw std::runtime_error("Use launcher path options instead of " + name);
    }
    opts.extra.push_back(arg);
  }
  if (!opts.game.empty() && !opts.iso.empty()) throw std::runtime_error("Select only one game copy.");
  if (opts.managed) {
    if (opts.install) opts.prepare_only = true;
    if (!opts.user.empty() || !opts.cache.empty())
      throw std::runtime_error("RecompLauncher manages the user and cache folders.");
    if ((!opts.game.empty() || !opts.iso.empty()) && !opts.prepare_only)
      throw std::runtime_error("Select a game copy in Easy Setup before pressing Play.");
  }
  return opts;
}

std::string utc(bool compact = false) {
  using namespace std::chrono;
  const auto now = system_clock::now();
  auto value = system_clock::to_time_t(now);
  std::tm tm{};
#ifdef _WIN32
  gmtime_s(&tm, &value);
#else
  gmtime_r(&value, &tm);
#endif
  std::ostringstream out;
  if (compact) out << std::put_time(&tm, "%Y%m%dT%H%M%S");
  else out << std::put_time(&tm, "%Y-%m-%dT%H:%M:%S.") << std::setfill('0')
           << std::setw(3) << duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000 << "+00:00";
  return out.str();
}

struct Attempt {
  fs::path dir;
  fs::path log = "-";

  void save(const Json& record) const {
    if (dir.empty()) return;
    try {
      // A damaged log line must not prevent this record from being written.
      atomic_text(dir / "attempt.json", record.dump(2, ' ', false, Json::error_handler_t::replace) + "\n");
    } catch (const std::exception& error) {
      std::cerr << "Could not record launch diagnostics: " << error.what() << '\n';
    }
  }
};

Attempt begin_attempt(const fs::path& logs, const std::string& session, int number, bool managed,
                      const std::string& header) {
  const auto suffix = (number < 10 ? "0" : "") + std::to_string(number);
  auto make = [&](const fs::path& dir, const fs::path& log) {
    if (!fs::create_directories(dir) || fs::exists(log))
      throw std::runtime_error("Log location already in use.");
    write_text(log, "[" + utc() + "] [info] [launcher] " + header + ", attempt " + std::to_string(number) + "\n");
    return Attempt{dir, log};
  };
  try {
    const auto dir = logs / session / ("attempt-" + suffix);
    return make(dir, managed ? logs / (session + "-" + suffix + ".log") : dir / "runtime.log");
  } catch (const std::exception& e) {
    std::cerr << "Could not create launch diagnostics: " << e.what() << '\n';
    if (!managed) {
      try {
        auto tmp = fs::temp_directory_path() / ("fnr3-" + session + "-" + suffix);
        std::cerr << "Trying temporary log folder " << path_utf8(tmp) << '\n';
        return make(tmp, tmp / "runtime.log");
      } catch (const std::exception&) {}
    }
    return {};
  }
}

int launch(const Options& options, const Paths& paths) {
#ifdef _WIN32
  const auto exe = paths.package / "fnr3.exe";
  const auto pid = _getpid();
  const char* platform = "Windows";
#else
  const auto exe = paths.package / "fnr3";
  const auto pid = getpid();
  const char* platform = "Linux";
  if (options.managed) setenv_utf8("XDG_CACHE_HOME", path_utf8(paths.cache));
#endif
  const std::string session = utc(true) + "-" + unique_id().substr(0, 12);
  bool custom_level = false;
  for (const auto& arg : options.extra)
    if (arg == "--log_level" || arg.starts_with("--log_level=")) custom_level = true;
  const std::vector<std::string> base = {
      "--game_data_root=" + path_utf8(paths.data), "--user_data_root=" + path_utf8(paths.user),
      "--cache_root=" + path_utf8(paths.cache),
      "--fnr3_frontend_root=" + path_utf8(paths.generated / "port-overrides"),
      "--fnr3_glyph_root=" + path_utf8(paths.generated / "input-glyphs")};
  const auto identity = package_identity(paths.package);
  const auto homes = home_folders();
  for (int number = 1;; ++number) {
    auto attempt = begin_attempt(paths.logs, session, number, options.managed,
                                 "Fight Night Round 3 Recomp " + identity + ", " + platform);
    auto args = base;
    args.push_back("--log_file=" + path_utf8(attempt.log));
    if (!custom_level) args.push_back(options.diagnostics ? "--log_level=info" : "--log_level=error");
    args.insert(args.end(), options.extra.begin(), options.extra.end());
    if (options.diagnostics && !attempt.dir.empty())
      setenv_utf8("FNR3_DIAGNOSTICS_DIR", path_utf8(attempt.dir));
    else
      unsetenv_utf8("FNR3_DIAGNOSTICS_DIR");
    Json record = {{"schema", 1}, {"session", session}, {"attempt", number},
                   {"started_utc", utc()}, {"status", "launching"}, {"launcher_pid", pid},
                   {"platform", platform}, {"version", identity},
                   {"executable", redact(path_utf8(exe), homes)},
                   {"runtime_log", redact(path_utf8(attempt.log), homes)}, {"diagnostics", options.diagnostics}};
    attempt.save(record);
    auto start = std::chrono::steady_clock::now();
    int result;
    try {
      result = run_child(exe, args, paths.package);
    } catch (const std::exception& error) {
      record.update(Json{{"status", "launch_failed"}, {"error", redact(error.what(), homes)}, {"finished_utc", utc()}});
      attempt.save(record);
      throw;
    }
    auto elapsed = std::chrono::steady_clock::now() - start;
    constexpr int restart = 42;
    record.update(Json{{"returncode", result}, {"finished_utc", utc()},
                       {"elapsed_ms", std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count()},
                       {"status", result == restart ? "restart_requested" : "finished"}});
    if (!attempt.dir.empty()) {
      try {
        record["first_error"] = close_log(attempt.log, utc(), result, std::chrono::duration<double>(elapsed).count());
      } catch (const std::exception& error) {
        std::cerr << "Could not finish the game log: " << error.what() << '\n';
      }
    }
    attempt.save(record);
    if (result != restart) return result;
  }
}

int run(const std::vector<std::string>& args) {
  try {
    const auto options = parse_args(args);
    auto paths = prepare(options);
    if (options.install || options.prepare_only) return 0;
    return launch(options, paths);
  } catch (const WrongInput& error) {
    if (getenv_utf8("RECOMPLAUNCHER") == "1" || !getenv_utf8("RECOMPLAUNCHER_DATA").empty())
      std::cerr << "wrong-input game ";
    std::cerr << error.what() << '\n';
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
  }
  return 1;
}
}  // namespace
}  // namespace fnr3::launcher

#ifdef _WIN32
int wmain(int argc, wchar_t* argv[]) {
  std::vector<std::string> args;
  for (int i = 1; i < argc; ++i) args.push_back(fnr3::launcher::path_utf8(argv[i]));
  return fnr3::launcher::run(args);
}
#else
int main(int argc, char* argv[]) {
  return fnr3::launcher::run({argv + 1, argv + argc});
}
#endif
