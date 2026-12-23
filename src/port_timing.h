// Guest scheduling hooks. Project work: djultra64.
#pragma once
#include <atomic>
#include <cstdint>
#include "port_timing_policy.h"
namespace fnr3::port::timing {
// Written by the scheduling thread. Read by the swap hook and at shutdown.
struct StepStats {
  std::atomic<uint64_t> passes{0}, doubles{0};
  std::atomic<uint32_t> round_ticks{0};  // bits of the round countdown, a float in 1/60 s
};
inline StepStats step_stats;
inline LostBlanks lost_blanks;
void LogSteps();
}  // namespace fnr3::port::timing
extern "C" {
void Fnr3PassBegin() noexcept;
void Fnr3PassListeners(uint8_t* base, uint32_t listeners) noexcept;
void Fnr3PassPresent(uint8_t* base) noexcept;
void Fnr3RoundTick(uint32_t remaining) noexcept;
void Fnr3Native60Begin(uint8_t* base) noexcept;
void Fnr3Native60End(uint8_t* base) noexcept;
void Fnr3ReplaySequenceBegin(uint8_t* base, uint32_t parent) noexcept;
void Fnr3ReplaySequenceEnd(uint8_t* base) noexcept;
void Fnr3ReplayPhaseEnd(uint8_t* base) noexcept;
float Fnr3ReplayTickScale(uint8_t* base) noexcept;
uint32_t Fnr3ReplayCountdown(uint32_t object, uint32_t current, float scale) noexcept;
}
