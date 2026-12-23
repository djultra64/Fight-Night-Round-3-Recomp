// Synthetic extractor / game process for launch and restart tests. Work by djultra64.
#include "common.h"
#include "platform.h"
#include <fstream>

static int fixture(const std::vector<std::string>& args) {
  using namespace fnr3::launcher;
  if (args.size() == 5 && args[0] == "-x" && args[1] == "-q" && args[2] == "-d") {
    if (read_text(path_from_utf8(args[4])) != "iso") return 8;
    auto output = path_from_utf8(args[3]);
    write_text(output / "default.xex", "xex");
    write_text(output / "gui/menu.big", "menu");
    return 0;
  }
  auto out = path_from_utf8(getenv_utf8("FNR3_TEST_OUT"));
  auto rows = fs::exists(out) ? read_json(out) : Json::array();
  rows.push_back({{"args", args}, {"diagnostics", getenv_utf8("FNR3_DIAGNOSTICS_DIR")}});
  write_json(out, rows);
  // Append like the game's log does, after whatever the launcher wrote.
  if (const auto text = getenv_utf8("FNR3_TEST_LOG"); !text.empty())
    for (const auto& arg : args)
      if (arg.starts_with("--log_file=")) std::ofstream(path_from_utf8(arg.substr(11)), std::ios::app) << text;
  if (getenv_utf8("FNR3_TEST_RESTART") == "1" && rows.size() == 1) return 42;
  auto value = getenv_utf8("FNR3_TEST_EXIT");
  return value.empty() ? 0 : std::stoi(value);
}

#ifdef _WIN32
int wmain(int argc, wchar_t* argv[]) {
  std::vector<std::string> args;
  for (int i = 1; i < argc; ++i) args.push_back(fnr3::launcher::path_utf8(argv[i]));
  return fixture(args);
}
#else
int main(int argc, char* argv[]) { return fixture({argv + 1, argv + argc}); }
#endif
