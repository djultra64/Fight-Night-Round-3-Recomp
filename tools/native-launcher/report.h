// Launch evidence that stays on this computer. Work by djultra64.
#pragma once
#include "common.h"

namespace fnr3::launcher {
// Replace the player's home folder with ~ and drop account names from other paths.
std::string redact(std::string_view text, const std::vector<std::string>& homes);
std::vector<std::string> home_folders();
// First [error] or [critical] line of a runtime log, or an empty string.
std::string first_failure(std::string_view log);
// Version and digest of the installed package, "unknown" outside a package.
std::string package_identity(const fs::path& package);
std::string exit_text(int code);
// Redact the log of a finished game, add how it ended and return its first
// failure. The game has already closed the file.
std::string close_log(const fs::path& log, const std::string& stamp, int code, double seconds);
}  // namespace fnr3::launcher
