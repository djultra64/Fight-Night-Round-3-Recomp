// Work by djultra64.
#include "storage.h"
#include <iomanip>
#include <random>
#include <sstream>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace fnr3::launcher {

std::string unique_id() {
  std::random_device source;
  std::ostringstream id;
  for (int i = 0; i < 4; ++i) id << std::hex << std::setw(8) << std::setfill('0') << source();
  return id.str();
}

Staging::Staging(const fs::path& parent) : path(parent / (".fnr3-import-" + unique_id())) {
  if (!fs::create_directory(path)) throw std::runtime_error("Could not create an empty staging folder.");
}

Staging::~Staging() {
  std::error_code ignored;
  fs::remove_all(path, ignored);
}

SetupLock::SetupLock(const fs::path& root) {
  auto lock = root / ".fnr3-setup.lock";
  check_path(lock);
#ifdef _WIN32
  file_ = CreateFileW(lock.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                      OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file_ != INVALID_HANDLE_VALUE) return;
#else
  file_ = open(lock.c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
  if (file_ >= 0) {
    if (flock(file_, LOCK_EX | LOCK_NB) == 0) return;
    close(file_);
  }
#endif
  throw std::runtime_error("Cannot lock the data folder. Close other setup windows and check write access.");
}

SetupLock::~SetupLock() {
#ifdef _WIN32
  CloseHandle(file_);
#else
  close(file_);
#endif
}

void atomic_text(const fs::path& file, std::string_view text) {
  auto temp = file.parent_path() / (".fnr3-write-" + unique_id());
  try {
    write_text(temp, text);
    fs::rename(temp, file);
  } catch (...) {
    std::error_code ignored;
    fs::remove(temp, ignored);
    throw;
  }
}

bool is_inside(const fs::path& path, const fs::path& dir) {
  const auto rel = path.lexically_relative(dir);
  return !rel.empty() && !rel.is_absolute() && *rel.begin() != "..";
}

void check_path(const fs::path& path) {
  const auto status = fs::symlink_status(path);
  if (status.type() == fs::file_type::not_found) return;
#ifdef _WIN32
  const auto attributes = GetFileAttributesW(path.c_str());
  if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
    throw WrongInput("Choose a regular folder without junctions or links.");
#endif
  if (fs::is_directory(status)) return;
  if (!fs::is_regular_file(status) || fs::hard_link_count(path) > 1)
    throw WrongInput("Choose a regular folder without links or special files.");
}

void check_tree(const fs::path& dir) {
  check_path(dir);
  if (fs::is_directory(dir))
    for (const auto& file : fs::recursive_directory_iterator(dir)) check_path(file.path());
}

std::string digest_marker(const fs::path& path) {
  check_path(path);
  if (!fs::is_regular_file(path) || fs::file_size(path) > 66) return {};
  auto value = read_text(path);
  while (!value.empty() && (value.back() == '\r' || value.back() == '\n')) value.pop_back();
  return value.size() == 64 && value.find_first_not_of("abcdef0123456789") == std::string::npos
             ? value : std::string{};
}
}  // namespace fnr3::launcher
