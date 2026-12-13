// Work by djultra64.
#include "platform.h"

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string_view>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace {

using namespace fnr3::launcher;

constexpr auto env_name = "FNR3_PLATFORM_TEST_VALUE";
constexpr auto child_folder = u8"esquina á 漢 😊 &";

std::string utf8(std::u8string_view text) {
  return {reinterpret_cast<const char*>(text.data()), text.size()};
}

void check(bool condition, const char* message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

template <typename Call>
void expect_error(Call&& call, const char* message) {
  try {
    call();
  } catch (const std::runtime_error&) {
    return;
  }
  throw std::runtime_error(message);
}

int contract(const std::vector<std::u8string>& argv) {
#ifndef _WIN32
  const auto basename = fs::path(argv.front()).filename();
  if (basename == "zenity" || basename == "kdialog") {
    const auto result = getenv_utf8("FNR3_PLATFORM_PICKER_RESULT");
    if (basename == "zenity" && result == "fallback") {
      return 2;
    }
    if (result == "cancel") {
      return 1;
    }
    std::cout << "/tmp/" << basename.string() << utf8(u8" & habitación.iso \n");
    return 0;
  }
  if (argv.size() > 1 && argv[1] == u8"--choose") {
    const auto selected = choose_iso().u8string();
    std::cout << "picked=" << utf8(selected) << '\n';
    return 0;
  }
#endif
  if (argv.size() > 1 && argv[1] == u8"--probe") {
    const std::vector<std::u8string> expected = {
        u8"--probe", u8"", u8"área 漢 😊", u8"with spaces\tand a tab", u8"&|<>^%$!;*?",
        u8R"(with "double" and 'single' quotes)", u8R"(backslash before \"quote)",
        u8R"(trailing with spaces\\)", u8R"(C:\plain\)", u8"line one\nline two"};
    check(std::vector(argv.begin() + 1, argv.end()) == expected, "child arguments changed");
    check(fs::current_path().filename() == fs::path(child_folder), "wrong child working directory");
    check(getenv_utf8(env_name) == utf8(u8"línea 😊 &\t\""), "child did not inherit UTF-8 environment");
    check(executable_path().is_absolute() && fs::equivalent(executable_path(), fs::path(argv.front())),
          "wrong path for copied child executable");
    return 42;
  }
  if (argv.size() > 1 && argv[1] == u8"--list-streams") {
    const auto label = utf8(argv.at(2));
    std::cout << label << " stdout\n";
    std::cerr << label << " stderr\n";
    return 0;
  }
#ifdef _WIN32
  if (argv.size() > 1 && argv[1] == u8"--wide-status") {
    ExitProcess(0x81234567u);
  }
#endif

  const auto self = executable_path();
  check(self.is_absolute() && fs::equivalent(self, fs::path(argv.front())), "wrong launcher executable path");
  const auto cwd = fs::current_path();
  const auto child_cwd = cwd / child_folder;
  fs::create_directory(child_cwd);
  auto child = child_cwd / u8"probador á 漢 😊 &";
  child += self.extension();
  fs::copy_file(self, child);

  unsetenv_utf8(env_name);
  check(getenv_utf8(env_name).empty(), "absent environment value was populated");
  setenv_utf8(env_name, utf8(u8"línea 😊 &\t\""));
  check(getenv_utf8(env_name) == utf8(u8"línea 😊 &\t\""), "environment value changed");
  setenv_utf8(env_name, std::string(8192, 'x'));
  check(getenv_utf8(env_name) == std::string(8192, 'x'), "long environment value truncated");
  setenv_utf8(env_name, utf8(u8"línea 😊 &\t\""));

  check(run_child(child, {"--probe", "", utf8(u8"área 漢 😊"), "with spaces\tand a tab", "&|<>^%$!;*?",
                         R"(with "double" and 'single' quotes)", R"(backslash before \"quote)",
                         R"(trailing with spaces\\)", R"(C:\plain\)", "line one\nline two"}, child_cwd) == 42,
        "child status 42 was lost");
  check(fs::current_path() == cwd, "launcher working directory changed");
  setenv_utf8(env_name, "");
  check(getenv_utf8(env_name).empty(), "environment could not be set to empty");
  unsetenv_utf8(env_name);
  check(getenv_utf8(env_name).empty(), "environment variable was not unset");

  check(run_child(child, {"--list-streams", "normal"}, {}, false) == 0, "normal child launch failed");
  check(run_child(child, {"--list-streams", "quiet"}, child_cwd, true) == 0, "quiet child launch failed");
#ifdef _WIN32
  check(static_cast<std::uint32_t>(run_child(child, {"--wide-status"}, child_cwd)) == 0x81234567u,
        "Windows child status was truncated");
#endif
  expect_error([&] { run_child(cwd / "nonexistent.exe", {}, child_cwd); }, "missing image was accepted");
  expect_error([&] { run_child(child, {}, cwd / "missing directory"); }, "missing cwd was accepted");
  expect_error([&] { run_child(child, {std::string("x\0y", 3)}, child_cwd); }, "NUL argument was accepted");
  return 0;
}

}  // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t* argv[]) {
#else
int main(int argc, char* argv[]) {
#endif
  try {
    std::vector<std::u8string> args;
    for (int i = 0; i < argc; ++i) {
      args.push_back(std::filesystem::path(argv[i]).u8string());
    }
    return contract(args);
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
