// Work by djultra64.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace fnr3::launcher {

namespace fs = std::filesystem;

fs::path executable_path();
int run_child(const fs::path& program, const std::vector<std::string>& args,
              const fs::path& cwd, bool quiet = false);
fs::path choose_iso();
std::string getenv_utf8(const char* name);
void setenv_utf8(const char* name, const std::string& value);
void unsetenv_utf8(const char* name);

}  // namespace fnr3::launcher
