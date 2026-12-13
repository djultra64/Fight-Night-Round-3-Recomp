// Offline installation and asset preparation. Work by djultra64.
#pragma once
#include "common.h"

namespace fnr3::launcher {

struct Options {
  fs::path iso, game, user, cache;
  std::vector<std::string> extra;
  bool managed = false;
  bool install = false;
  bool prepare_only = false;
  bool regenerate = false;
  bool diagnostics = false;
};

struct Paths {
  fs::path package, user, cache, data;
  fs::path generated, logs;
};

Paths prepare(const Options& options);
std::string unique_id();
void atomic_text(const fs::path& file, std::string_view text);
void check_path(const fs::path& path);

}  // namespace fnr3::launcher
