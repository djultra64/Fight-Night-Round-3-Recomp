// Local session evidence in the runtime log. Project work: djultra64.
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace fnr3::port::session {
// Call once after logging starts. Keeps port and renderer startup events in the
// log at the launcher's default level; nothing is written per frame.
void InitializeLog(const std::filesystem::path& settings);
// Call on the UI thread before the guest starts. The poster must run a task on
// that thread, which keeps every write away from the guest threads.
void Begin(const std::string& version, std::function<void(std::function<void()>)> poster);
// Set by the scheduling thread while it runs a gameplay pass, whose frame it
// also submits. Other threads that submit frames keep their own copy unset.
inline thread_local bool gameplay_pass = false;
// Steps of 1/60 s that the frame of that pass stands for.
inline thread_local uint32_t gameplay_steps = 1;
// Called on every guest swap. Reads the clock and updates one counter.
void OnSwap() noexcept;
// Writes the totals. Call before the guest threads are terminated.
void End();
}  // namespace fnr3::port::session
