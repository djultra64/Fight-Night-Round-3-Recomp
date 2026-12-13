// Work by djultra64.
#include "platform.h"

#include <iostream>
#include <stdexcept>
#include <string_view>
#include <system_error>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>

#include <array>
#include <bit>
#include <cstddef>
#include <limits>
#else
#include <array>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fnr3::launcher {
namespace {

constexpr auto picker_title = "Select your Fight Night Round 3 (USA) ISO";
constexpr auto picker_cancelled = "ISO selection cancelled. Run the launcher again when ready.";
constexpr auto picker_unavailable = "No file picker available. Run the launcher with --iso \"/path/to/your/game.iso\" "
                                    "or --game-data-root \"/path/to/extracted/game\".";

void print_iso_prompt() {
  std::cout << "Fight Night Round 3 Recomp requires your own supported USA Xbox 360 disc ISO.\n"
            << "Extracted data stays in your user folder.\n" << std::flush;
}

template <typename String>
void reject_nul(const String& value) {
  if (value.find(typename String::value_type{}) != String::npos) {
    throw std::runtime_error("A launcher path, argument, or environment value contains a NUL character.");
  }
}

#ifdef _WIN32

[[noreturn]] void throw_win32(std::string_view action, DWORD error = GetLastError()) {
  throw std::system_error(static_cast<int>(error), std::system_category(), std::string(action));
}

std::wstring to_wide(std::string_view text) {
  reject_nul(text);
  if (text.empty()) {
    return {};
  }
  if (text.size() > static_cast<size_t>((std::numeric_limits<int>::max)())) {
    throw std::runtime_error("UTF-8 launcher input is too long.");
  }
  const auto size = static_cast<int>(text.size());
  const int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), size, nullptr, 0);
  if (!needed) {
    throw_win32("Decoding UTF-8 launcher input");
  }
  std::wstring wide(static_cast<size_t>(needed), L'\0');
  if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), size, wide.data(), needed) != needed) {
    throw_win32("Decoding UTF-8 launcher input");
  }
  return wide;
}

std::string to_utf8(std::wstring_view text) {
  // Both executable paths and environment values come from size-limited Win32 interfaces.
  const auto size = static_cast<int>(text.size());
  const int needed = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), size, nullptr, 0, nullptr, nullptr);
  if (!needed) {
    throw_win32("Encoding UTF-16 launcher data");
  }
  std::string utf8(static_cast<size_t>(needed), '\0');
  if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), size, utf8.data(), needed,
                          nullptr, nullptr) != needed) {
    throw_win32("Encoding UTF-16 launcher data");
  }
  return utf8;
}

void append_argument(std::wstring& line, std::wstring_view arg) {
  // The Windows CRT interprets backslashes before quotes in pairs.
  line += L'"';
  size_t slashes = 0;
  for (const wchar_t character : arg) {
    if (character == L'\\') {
      ++slashes;
      continue;
    }
    if (character == L'"') {
      line.append(slashes + 1, L'\\');
    }
    line.append(slashes, L'\\');
    line += character;
    slashes = 0;
  }
  line.append(slashes * 2, L'\\');
  line += L'"';
}

class Handle {
 public:
  explicit Handle(HANDLE handle) : handle_(handle) {}
  ~Handle() { CloseHandle(handle_); }
  Handle(const Handle&) = delete;
  Handle& operator=(const Handle&) = delete;
  HANDLE get() const { return handle_; }

 private:
  HANDLE handle_;
};

Handle child_stream(DWORD stream, bool quiet = false) {
  const HANDLE current = quiet ? nullptr : GetStdHandle(stream);
  if (current && current != INVALID_HANDLE_VALUE) {
    HANDLE inherited = nullptr;
    if (!DuplicateHandle(GetCurrentProcess(), current, GetCurrentProcess(), &inherited,
                         0, TRUE, DUPLICATE_SAME_ACCESS)) {
      throw_win32("Preparing a child stream");
    }
    return Handle(inherited);
  }
  SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
  const HANDLE null_handle = CreateFileW(L"NUL", stream == STD_INPUT_HANDLE ? GENERIC_READ : GENERIC_WRITE,
                                         FILE_SHARE_READ | FILE_SHARE_WRITE, &security, OPEN_EXISTING, 0, nullptr);
  if (null_handle == INVALID_HANDLE_VALUE) {
    throw_win32("Opening NUL for a child stream");
  }
  return Handle(null_handle);
}

class InheritedHandles {
 public:
  explicit InheritedHandles(std::array<HANDLE, 3>& handles) {
    SIZE_T bytes = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
    storage_.resize(bytes);
    list_ = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage_.data());
    if (!InitializeProcThreadAttributeList(list_, 1, 0, &bytes)) {
      throw_win32("Preparing child handle inheritance");
    }
    if (!UpdateProcThreadAttribute(list_, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                   handles.data(), handles.size() * sizeof(HANDLE), nullptr, nullptr)) {
      const DWORD error = GetLastError();
      DeleteProcThreadAttributeList(list_);
      throw_win32("Setting child handle inheritance", error);
    }
  }

  ~InheritedHandles() { DeleteProcThreadAttributeList(list_); }
  InheritedHandles(const InheritedHandles&) = delete;
  InheritedHandles& operator=(const InheritedHandles&) = delete;
  LPPROC_THREAD_ATTRIBUTE_LIST get() const { return list_; }

 private:
  std::vector<std::byte> storage_;
  LPPROC_THREAD_ATTRIBUTE_LIST list_ = nullptr;
};

#else

[[noreturn]] void throw_posix(std::string_view action, int error = errno) {
  throw std::system_error(error, std::generic_category(), std::string(action));
}

class Fd {
 public:
  Fd() = default;
  ~Fd() { close(); }
  Fd(const Fd&) = delete;
  Fd& operator=(const Fd&) = delete;

  void take(int fd) {
    fd_ = fd;
    if (fd_ >= 0 && fd_ <= STDERR_FILENO) {
      // Keep redirection and error-pipe descriptors distinct from the standard streams.
      const int replacement = fcntl(fd_, F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
      const int error = errno;
      ::close(fd_);
      fd_ = replacement;
      if (fd_ < 0) {
        throw_posix("Preparing a child descriptor", error);
      }
    }
  }

  void close() {
    if (fd_ >= 0) {
      ::close(fd_);
      fd_ = -1;
    }
  }

  int get() const { return fd_; }

 private:
  int fd_ = -1;
};

struct Pipe {
  Fd reader;
  Fd writer;

  void open() {
    int ends[2];
    if (pipe2(ends, O_CLOEXEC) < 0) {
      throw_posix("Creating a child pipe");
    }
    try {
      reader.take(ends[0]);
    } catch (...) {
      ::close(ends[1]);
      throw;
    }
    writer.take(ends[1]);
  }
};

struct LaunchFailure {
  const char* action;
  int error;
};

[[noreturn]] void report_launch_failure(int pipe, const char* action) {
  const LaunchFailure failure{action, errno};
  ssize_t result;
  do {
    result = write(pipe, &failure, sizeof(failure));
  } while (result < 0 && errno == EINTR);
  _exit(127);
}

ssize_t read_retry(int fd, void* buffer, size_t size) {
  ssize_t result;
  do {
    result = read(fd, buffer, size);
  } while (result < 0 && errno == EINTR);
  return result;
}

int wait_for_child(pid_t child) {
  int status;
  pid_t result;
  do {
    result = waitpid(child, &status, 0);
  } while (result < 0 && errno == EINTR);
  if (result < 0) {
    throw_posix("Waiting for child process");
  }
  return status;
}

int run_process(const fs::path& program, const std::vector<std::string>& args,
                const fs::path& cwd, bool quiet, std::string* output = nullptr) {
  const auto command = fs::absolute(program);
  const auto* executable = command.c_str();
  const auto* working_directory = cwd.empty() ? nullptr : cwd.c_str();
  std::vector<char*> argv;
  argv.reserve(args.size() + 2);
  argv.push_back(const_cast<char*>(executable));
  for (const auto& arg : args) {
    reject_nul(arg);
    argv.push_back(const_cast<char*>(arg.c_str()));
  }
  argv.push_back(nullptr);
  auto* arguments = argv.data();

  Fd sink;
  Pipe capture;
  if (output) {
    capture.open();
  } else if (quiet) {
    const int null_fd = open("/dev/null", O_WRONLY | O_CLOEXEC);
    if (null_fd < 0) {
      throw_posix("Opening /dev/null for child output");
    }
    sink.take(null_fd);
  }
  const int stdout_fd = output ? capture.writer.get() : sink.get();

  Pipe launch;
  launch.open();
  const int error_fd = launch.writer.get();
  const pid_t child = fork();
  if (child < 0) {
    throw_posix("Creating a child process");
  }
  if (child == 0) {
    if (working_directory && chdir(working_directory) < 0) {
      report_launch_failure(error_fd, "Changing child working directory");
    }
    if (stdout_fd >= 0 && dup2(stdout_fd, STDOUT_FILENO) < 0) {
      report_launch_failure(error_fd, "Redirecting child output");
    }
    execv(executable, arguments);
    report_launch_failure(error_fd, "Starting child process");
  }

  launch.writer.close();
  capture.writer.close();
  LaunchFailure failure{};
  const ssize_t received = read_retry(launch.reader.get(), &failure, sizeof(failure));
  int pipe_error = received < 0 ? errno : 0;
  launch.reader.close();

  if (output && received == 0) {
    try {
      std::array<char, 4096> buffer;
      ssize_t count;
      while ((count = read_retry(capture.reader.get(), buffer.data(), buffer.size())) > 0) {
        output->append(buffer.data(), static_cast<size_t>(count));
      }
      if (count < 0) {
        pipe_error = errno;
      }
    } catch (...) {
      capture.reader.close();
      wait_for_child(child);
      throw;
    }
  }
  capture.reader.close();
  const int status = wait_for_child(child);
  if (pipe_error) {
    throw_posix("Reading from child process", pipe_error);
  }
  if (received == static_cast<ssize_t>(sizeof(failure))) {
    throw_posix(std::string(failure.action) + " " + command.string(), failure.error);
  }
  if (received != 0) {
    throw std::runtime_error("Incomplete child launch error for " + command.string());
  }
  return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

fs::path find_picker(std::string_view name) {
  const auto path = getenv_utf8("PATH");
  if (path.empty()) {
    return {};
  }
  size_t start = 0;
  while (start <= path.size()) {
    const auto end = path.find(':', start);
    const auto directory = path.substr(start, end == std::string::npos ? end : end - start);
    const auto candidate = fs::path(directory) / name;
    std::error_code error;
    if (access(candidate.c_str(), X_OK) == 0 && fs::is_regular_file(candidate, error)) {
      return candidate;
    }
    if (end == std::string::npos) {
      break;
    }
    start = end + 1;
  }
  return {};
}

fs::path prompt_for_iso_path() {
  if (!isatty(STDIN_FILENO)) {
    throw std::runtime_error(picker_unavailable);
  }
  std::cout << "Path to your Fight Night Round 3 (USA) ISO: " << std::flush;
  std::string input;
  std::getline(std::cin, input);
  const auto start = input.find_first_not_of(" \t\r");
  if (start == std::string::npos) {
    throw std::runtime_error(picker_cancelled);
  }
  const auto end = input.find_last_not_of(" \t\r");
  input = input.substr(start, end - start + 1);
  if (input.size() >= 2 && input.front() == input.back() && (input.front() == '"' || input.front() == '\'')) {
    input = input.substr(1, input.size() - 2);
  }
  if (input.empty()) {
    throw std::runtime_error(picker_cancelled);
  }
  return fs::path(input);
}

#endif

}  // namespace

fs::path executable_path() {
#ifdef _WIN32
  std::wstring buffer(256, L'\0');
  for (;;) {
    const DWORD size = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (!size) {
      throw_win32("Finding launcher executable");
    }
    if (size < buffer.size()) {
      return fs::path(std::wstring_view(buffer.data(), size));
    }
    buffer.resize(buffer.size() * 2);
  }
#else
  return fs::read_symlink("/proc/self/exe");
#endif
}

int run_child(const fs::path& program, const std::vector<std::string>& args, const fs::path& cwd, bool quiet) {
  reject_nul(program.native());
  reject_nul(cwd.native());
#ifdef _WIN32
  const auto command = fs::absolute(program);
  std::wstring command_line;
  append_argument(command_line, command.native());
  for (const auto& arg : args) {
    command_line += L' ';
    append_argument(command_line, to_wide(arg));
  }
  const Handle input = child_stream(STD_INPUT_HANDLE);
  const Handle output = child_stream(STD_OUTPUT_HANDLE, quiet);
  const Handle error = child_stream(STD_ERROR_HANDLE);
  std::array<HANDLE, 3> inherited{input.get(), output.get(), error.get()};
  const InheritedHandles handle_list(inherited);
  STARTUPINFOEXW startup{};
  startup.StartupInfo.cb = sizeof(startup);
  startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
  startup.StartupInfo.hStdInput = input.get();
  startup.StartupInfo.hStdOutput = output.get();
  startup.StartupInfo.hStdError = error.get();
  startup.lpAttributeList = handle_list.get();
  PROCESS_INFORMATION process{};
  const auto* working_directory = cwd.empty() ? nullptr : cwd.c_str();
  if (!CreateProcessW(command.c_str(), command_line.data(), nullptr, nullptr, TRUE, EXTENDED_STARTUPINFO_PRESENT,
                      nullptr, working_directory, &startup.StartupInfo, &process)) {
    const DWORD error_code = GetLastError();
    throw_win32("Starting child process " + to_utf8(command.native()), error_code);
  }
  const Handle child(process.hProcess);
  const Handle thread(process.hThread);
  if (WaitForSingleObject(child.get(), INFINITE) != WAIT_OBJECT_0) {
    throw_win32("Waiting for child process");
  }
  DWORD status = 0;
  if (!GetExitCodeProcess(child.get(), &status)) {
    throw_win32("Reading child exit status");
  }
  return std::bit_cast<int>(status);
#else
  return run_process(program, args, cwd, quiet);
#endif
}

fs::path choose_iso() {
  print_iso_prompt();
#ifdef _WIN32
  const auto title = to_wide(picker_title);
  std::wstring selected(32768, L'\0');
  OPENFILENAMEW dialog{};
  dialog.lStructSize = sizeof(dialog);
  dialog.lpstrFilter = L"ISO disc images (*.iso)\0*.iso\0All files\0*.*\0";
  dialog.lpstrFile = selected.data();
  dialog.nMaxFile = static_cast<DWORD>(selected.size());
  dialog.lpstrTitle = title.c_str();
  dialog.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
  if (GetOpenFileNameW(&dialog)) {
    return fs::path(selected.c_str());
  }
  const DWORD error = CommDlgExtendedError();
  if (!error) {
    throw std::runtime_error(picker_cancelled);
  }
  throw std::runtime_error(std::string(picker_unavailable) + " File picker error " + std::to_string(error) + ".");
#else
  if (!getenv_utf8("DISPLAY").empty() || !getenv_utf8("WAYLAND_DISPLAY").empty()) {
    for (const auto* name : {"zenity", "kdialog"}) {
      const auto executable = find_picker(name);
      if (executable.empty()) {
        continue;
      }
      const std::vector<std::string> args = std::string_view(name) == "zenity"
          ? std::vector<std::string>{"--file-selection", std::string("--title=") + picker_title,
                                     "--file-filter=ISO files | *.iso *.ISO"}
          : std::vector<std::string>{"--getopenfilename", getenv_utf8("HOME"), "*.iso *.ISO|ISO files",
                                     "--title", picker_title};
      std::string selected;
      int status;
      try {
        status = run_process(executable, args, {}, false, &selected);
      } catch (const std::system_error&) {
        continue;
      }
      if (status == 1) {
        throw std::runtime_error(picker_cancelled);
      }
      if (status == 0 && !selected.empty() && selected.back() == '\n') {
        selected.pop_back();
      }
      if (status == 0 && !selected.empty()) {
        return fs::path(selected);
      }
    }
  }
  return prompt_for_iso_path();
#endif
}

std::string getenv_utf8(const char* name) {
#ifdef _WIN32
  const auto key = to_wide(name);
  std::wstring value(256, L'\0');
  for (;;) {
    SetLastError(ERROR_SUCCESS);
    const DWORD size = GetEnvironmentVariableW(key.c_str(), value.data(), static_cast<DWORD>(value.size()));
    if (!size) {
      const DWORD error = GetLastError();
      if (error != ERROR_SUCCESS && error != ERROR_ENVVAR_NOT_FOUND) {
        throw_win32("Reading environment variable " + std::string(name), error);
      }
      return {};
    }
    if (size < value.size()) {
      return to_utf8(std::wstring_view(value.data(), size));
    }
    value.resize(size);
  }
#else
  const auto* value = std::getenv(name);
  return value ? value : "";
#endif
}

void setenv_utf8(const char* name, const std::string& value) {
  reject_nul(value);
#ifdef _WIN32
  const auto key = to_wide(name);
  const auto contents = to_wide(value);
  if (!SetEnvironmentVariableW(key.c_str(), contents.c_str())) {
    const DWORD error = GetLastError();
    throw_win32("Setting environment variable " + std::string(name), error);
  }
#else
  if (setenv(name, value.c_str(), 1) < 0) {
    const int error = errno;
    throw_posix("Setting environment variable " + std::string(name), error);
  }
#endif
}

void unsetenv_utf8(const char* name) {
#ifdef _WIN32
  const auto key = to_wide(name);
  if (!SetEnvironmentVariableW(key.c_str(), nullptr)) {
    const DWORD error = GetLastError();
    if (error != ERROR_ENVVAR_NOT_FOUND) {
      throw_win32("Removing environment variable " + std::string(name), error);
    }
  }
#else
  if (unsetenv(name) < 0) {
    const int error = errno;
    throw_posix("Removing environment variable " + std::string(name), error);
  }
#endif
}

}  // namespace fnr3::launcher
