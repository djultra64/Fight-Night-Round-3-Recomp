// Local session evidence in the runtime log. Project work: djultra64.
// Nothing here leaves the computer. No user, computer or file names are written.
#include "port_session.h"
#include "port_pace.h"
#include <rex/cvar.h>
#include <rex/logging.h>
#include <atomic>
#include <chrono>
#include <cstring>
#include <optional>
#include <thread>
#include <utility>
#if defined(__x86_64__)
#include <cpuid.h>
#endif
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <SDL3/SDL.h>
#include <fstream>
#include <sys/utsname.h>
#endif

namespace fnr3::port::session {
namespace {
std::optional<rex::LogCategoryId> category;
std::function<void(std::function<void()>)> post;
pace::Monitor monitor;
std::atomic_flag busy = ATOMIC_FLAG_INIT;
std::atomic<bool> recording{false};
std::chrono::steady_clock::time_point origin;
unsigned target_fps = 60;

void Write(const std::string& text) {
  if (!category) return;
  if (auto* logger = rex::GetLoggerRaw(*category)) logger->info(text);
}
bool Enter() noexcept { return !busy.test_and_set(std::memory_order_acquire); }
void Leave() noexcept { busy.clear(std::memory_order_release); }

std::string Processor() {
  std::string name = "unknown processor";
#if defined(__x86_64__)
  unsigned registers[12];
  if (__get_cpuid_max(0x80000000, nullptr) >= 0x80000004) {
    for (unsigned i = 0; i < 3; ++i)
      __cpuid(0x80000002 + i, registers[4 * i], registers[4 * i + 1], registers[4 * i + 2], registers[4 * i + 3]);
    char text[49]{};
    std::memcpy(text, registers, 48);
    name = text;
    name.erase(0, name.find_first_not_of(' '));
    if (const auto end = name.find_last_not_of(' '); end != std::string::npos) name.erase(end + 1);
  }
#endif
  return name + ", " + std::to_string(std::thread::hardware_concurrency()) + " threads";
}

#if defined(_WIN32)
std::string System() {
  std::string text = "Windows";
  // GetVersionEx reports a compatibility version; ntdll has the real one.
  if (auto* module = GetModuleHandleW(L"ntdll.dll")) {
    using GetVersion = LONG(WINAPI*)(OSVERSIONINFOW*);
    OSVERSIONINFOW info{};
    info.dwOSVersionInfoSize = sizeof info;
    auto get = reinterpret_cast<GetVersion>(reinterpret_cast<void*>(GetProcAddress(module, "RtlGetVersion")));
    if (get && get(&info) == 0)
      text += " " + std::to_string(info.dwMajorVersion) + "." + std::to_string(info.dwMinorVersion) + "." +
              std::to_string(info.dwBuildNumber);
  }
  MEMORYSTATUSEX memory{};
  memory.dwLength = sizeof memory;
  if (GlobalMemoryStatusEx(&memory)) text += ", " + std::to_string((memory.ullTotalPhys + (1ull << 29)) >> 30) + " GiB";
  return text;
}
std::string Displays() {
  // user32 is resolved here so that the host does not need a new import.
  auto* module = LoadLibraryExW(L"user32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (!module) return "unknown";
  auto devices = reinterpret_cast<decltype(&EnumDisplayDevicesW)>(reinterpret_cast<void*>(GetProcAddress(module, "EnumDisplayDevicesW")));
  auto settings = reinterpret_cast<decltype(&EnumDisplaySettingsW)>(reinterpret_cast<void*>(GetProcAddress(module, "EnumDisplaySettingsW")));
  std::string text;
  DISPLAY_DEVICEW device{};
  device.cb = sizeof device;
  for (DWORD i = 0; devices && settings && devices(nullptr, i, &device, 0); ++i) {
    DEVMODEW mode{};
    mode.dmSize = sizeof mode;
    if (!(device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) ||
        !settings(device.DeviceName, ENUM_CURRENT_SETTINGS, &mode)) continue;
    if (!text.empty()) text += ", ";
    text += std::to_string(mode.dmPelsWidth) + "x" + std::to_string(mode.dmPelsHeight) + " at " +
            std::to_string(mode.dmDisplayFrequency) + " Hz";
    if (device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) text += " (primary)";
  }
  return text.empty() ? "unknown" : text;
}
#else
std::string System() {
  std::string text = "Linux", line;
  std::ifstream release("/etc/os-release");
  while (std::getline(release, line))
    if (line.starts_with("PRETTY_NAME=")) {
      text = line.substr(12);
      std::erase(text, '"');
    }
  utsname kernel{};
  if (uname(&kernel) == 0) text += std::string(", kernel ") + kernel.release;
  return text + ", " + std::to_string((SDL_GetSystemRAM() + 512) / 1024) + " GiB";
}
std::string Displays() {
  std::string text;
  int count = 0;
  SDL_Window** windows = SDL_GetWindows(&count);
  const auto game = windows && count ? SDL_GetDisplayForWindow(windows[0]) : 0;
  SDL_free(windows);
  SDL_DisplayID* displays = SDL_GetDisplays(&count);
  for (int i = 0; displays && i < count; ++i) {
    const auto* mode = SDL_GetCurrentDisplayMode(displays[i]);
    if (!mode) continue;
    char item[96];
    std::snprintf(item, sizeof item, "%s%dx%d at %.2f Hz%s", text.empty() ? "" : ", ",
                  int(mode->w * mode->pixel_density + .5f), int(mode->h * mode->pixel_density + .5f),
                  mode->refresh_rate, displays[i] == game ? " (game)" : "");
    text += item;
  }
  SDL_free(displays);
  return text.empty() ? "unknown" : text;
}
#endif

// Options that differ from their defaults, without the ones that hold a path.
std::string Options() {
  std::string text;
  for (const auto& name : rex::cvar::ListModifiedFlags()) {
    const auto value = rex::cvar::GetFlagByName(name);
    if (value.find_first_of("/\\") != std::string::npos || name.ends_with("_root") || name.ends_with("_file") ||
        name.starts_with("keybind_"))
      continue;
    text += (text.empty() ? "" : ", ") + name + "=" + value;
  }
  return text.empty() ? "none" : text;
}

// The options that decide the pace of a fight, each with its value, on or off.
// One that this system does not have is left out.
std::string Pacing() {
  std::string text;
  for (const char* name : {"fnr3_late_frame_release", "fnr3_real_time_steps", "fnr3_guest_queue_frames", "fnr3_fence_wait"})
    if (const auto value = rex::cvar::GetFlagByName(name); !value.empty())
      text += (text.empty() ? "" : ", ") + std::string(name) + "=" + value;
  return text.empty() ? "unknown" : text;
}

struct Stretch { uint32_t number; uint64_t begin_ns; pace::Summary summary; };
Stretch Last() noexcept { return {monitor.stretches(), monitor.finished_begin_ns(), monitor.finished()}; }
uint64_t Ns(std::chrono::steady_clock::time_point time) noexcept {
  return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(time.time_since_epoch()).count());
}
void Publish(const Stretch& play) {
  char number[32], begin[48];
  std::snprintf(number, sizeof number, "Play %u: ", play.number);
  std::snprintf(begin, sizeof begin, ", from %.0f s after launch", (double(play.begin_ns) - double(Ns(origin))) * 1e-9);
  Write(number + pace::Describe(play.summary, target_fps) + begin);
}
}  // namespace

void InitializeLog(const std::filesystem::path& settings) {
  // Only at the launcher's default level. An explicit choice is left alone, both
  // here and in [log.levels] of the settings file.
  if (rex::cvar::GetFlagByName("log_level") == "error" && !rex::ParseCategoryLevelsFromConfig(settings).contains("core"))
    rex::SetCategoryLevel(rex::log::core(), spdlog::level::info);
  category = rex::RegisterLogCategory("session");
  if (rex::cvar::GetFlagByName("log_level") != "off") rex::SetCategoryLevel(*category, spdlog::level::info);
}

void Begin(const std::string& version, std::function<void(std::function<void()>)> poster) {
  target_fps = rex::cvar::GetFlagByName("fnr3_frame_rate") == "30" ? 30 : 60;
  Write("Game " + version + ", preset " + rex::cvar::GetFlagByName("fnr3_resolution") + ", " +
        std::to_string(target_fps) + " FPS");
  Write("System: " + System() + "; " + Processor());
  Write("Displays: " + Displays());
  Write("Options: " + Options());
  Write("Pacing: " + Pacing());
  post = std::move(poster);
  origin = std::chrono::steady_clock::now();
  recording.store(true, std::memory_order_release);
}

void OnSwap() noexcept {
  if (!recording.load(std::memory_order_acquire) || !Enter()) return;
  const bool ended = monitor.Swap(Ns(std::chrono::steady_clock::now()), gameplay_pass, gameplay_steps);
  const auto play = ended ? Last() : Stretch{};
  Leave();
  if (!ended) return;
  // Only after a stretch of play, never inside it.
  try {
    post([=] { Publish(play); });
  } catch (...) {}  // Evidence is optional; the game is not.
}

void End() {
  if (!recording.exchange(false)) return;
  // A guest thread holds the flag for less than a microsecond. Never wait for
  // one that has stopped inside it.
  for (int i = 0; !Enter(); ++i) {
    if (i == 100) { Write("Session totals unavailable"); return; }
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  const bool open = monitor.Close();
  const auto last = Last();
  const auto play = monitor.play(), rest = monitor.rest();
  Leave();
  if (open) Publish(last);
  Write("All play: " + pace::Describe(play, target_fps));
  Write("Menus, scenes and loading: " + pace::Describe(rest, 0));
}
}  // namespace fnr3::port::session
