// Optional guest swap cadence tracing. Project work: djultra64.
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace fnr3::port {
struct FrameTimeSample {
  uint64_t sequence = 0;
  uint64_t steady_ns = 0;
  uint64_t id = 0;  // swap: world step it belongs to; present: guest image shown
  uint64_t replay = 0;  // swap: replay step it belongs to
  // Swap, with real time steps: bits of the round countdown, steps of its gameplay
  // pass (zero elsewhere) and blanks that the images of the fights had lost by then.
  uint32_t round_ticks = 0, steps = 0;
  uint64_t lost_blanks = 0;
};
struct FrameTimeSnapshot {
  uint64_t total_samples = 0, overwritten_samples = 0, contention_drops = 0;
  std::vector<FrameTimeSample> samples;
};
// Allocates its bounded ring once, before recording. Concurrent producers use a
// single try-lock: an overlapping sample is counted and dropped, never waited on.
class FrameTimeTrace {
public:
  explicit FrameTimeTrace(size_t capacity);
  // The recorder fills in the sequence and the time.
  void RecordNow(FrameTimeSample sample = {}) noexcept;
  void RecordAt(uint64_t steady_ns, FrameTimeSample sample = {}) noexcept;  // deterministic contract testing
  FrameTimeSnapshot Snapshot();              // allocating; shutdown/tests only
  size_t capacity() const noexcept { return ring_.size(); }
private:
  bool TryEnter() noexcept;
  void Store(uint64_t steady_ns, FrameTimeSample sample) noexcept;
  std::vector<FrameTimeSample> ring_;
  uint64_t total_ = 0;
  std::atomic<uint64_t> contention_drops_{0};
  std::atomic_flag writing_ = ATOMIC_FLAG_INIT;
};
struct FrameTimeOptions {
  std::filesystem::path output;  // empty disables tracing (the default)
  std::string cache_state = "unknown";  // cold, warm, unknown
  std::string scene = "unfiltered";
  size_t capacity = 216000;      // One hour at 60 submissions/second, including navigation.
  bool real_time_steps = false;  // world steps count 1/60 s, and the signals say so
};
// Call only before guest launch. Existing enabled traces must first be flushed.
// Validation/allocation occur here; errors are returned without starting capture.
bool InitializeFrameTimes(const FrameTimeOptions&, std::string* error = nullptr);
void RecordFrameSwap() noexcept;
// Guest simulation advanced; later swaps carry the new step number. With real
// time steps an update of 1/30 s is two steps, otherwise every update is one.
void RecordWorldStep(double seconds = 1. / 60) noexcept;
// Same for the replay player, whose steps are not world frames. A swap shows a
// new image if either number changed.
void RecordReplayStep() noexcept;
// The host presented the guest image with this ordinal. It is the return of the
// host present call, not the scan-out time.
void RecordFramePresent(uint64_t guest_image) noexcept;
// Swap steps and presents go to a sibling file (x.jsonl -> x.signals.jsonl), so
// the format of the swap trace itself does not change.
std::filesystem::path FrameSignalsPath(std::filesystem::path output);
// Freezes recording and drains active record calls before releasing the ring.
// Safe during shutdown even if a guest hook arrives late. Initialization must
// still happen only before guest launch, with no old guest callers remaining.
// Writes only the explicitly chosen path and its signals sibling;
// the directory must already exist. No directory creation or I/O occurs per frame.
bool FlushFrameTimes(std::string* error = nullptr);
}  // namespace fnr3::port
