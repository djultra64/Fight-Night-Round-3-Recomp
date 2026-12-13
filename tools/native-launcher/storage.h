// Offline file handling for the launcher. Work by djultra64.
#pragma once
#include "setup.h"

namespace fnr3::launcher {

class Staging {
 public:
  explicit Staging(const fs::path& parent);
  ~Staging();
  Staging(const Staging&) = delete;
  Staging& operator=(const Staging&) = delete;
  fs::path path;
};

// Limit the lock to the preparation step. The OS releases it after a crash.
class SetupLock {
 public:
  explicit SetupLock(const fs::path& root);
  ~SetupLock();
  SetupLock(const SetupLock&) = delete;
  SetupLock& operator=(const SetupLock&) = delete;
 private:
#ifdef _WIN32
  void* file_;
#else
  int file_;
#endif
};

bool is_inside(const fs::path& path, const fs::path& dir);
void check_tree(const fs::path& dir);
std::string digest_marker(const fs::path& path);
void verify_game(const fs::path& game, const Json& manifest);
struct Build {
  std::string stamp;
  bool regenerated;
};
Build prepare_assets(const Paths& paths, const Options& options, const std::string& identity);
}  // namespace fnr3::launcher
