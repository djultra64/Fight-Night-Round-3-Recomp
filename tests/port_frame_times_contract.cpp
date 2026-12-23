// Guest submission trace contract. Project work: djultra64.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "port_frame_times.h"
#include "port_session.h"
#include "port_timing.h"
#include <bit>
#include <cassert>
#include <fstream>
#include <sstream>
#include <cstdlib>
#include <new>
#include <thread>
#include <array>

namespace { bool deny_allocations = false; }
void* operator new(std::size_t size) {
  if (deny_allocations) throw std::bad_alloc();
  if (void* value = std::malloc(size ? size : 1)) return value;
  throw std::bad_alloc();
}
void operator delete(void* value) noexcept { std::free(value); }
void operator delete(void* value, std::size_t) noexcept { std::free(value); }
#include <stdexcept>
namespace {
// Value of a numeric field; the exact text is this contract's own output.
uint64_t Field(const std::string& line, const std::string& name) {
  const auto at = line.find('"' + name + "\":");
  assert(at != std::string::npos);
  return std::stoull(line.substr(at + name.size() + 3));
}
std::vector<std::string> Lines(const std::filesystem::path& path) {
  std::ifstream file(path);
  assert(file);
  std::vector<std::string> lines;
  for (std::string line; std::getline(file, line);) lines.push_back(line);
  return lines;
}
void Signals(const std::filesystem::path& output) {
  using namespace fnr3::port;
  std::string error;
  FrameTimeOptions config;
  config.output = output;
  config.capacity = 4;
  assert(InitializeFrameTimes(config, &error));
  deny_allocations = true;
  RecordFrameSwap();                                              // before any match
  RecordWorldStep(); RecordFrameSwap(); RecordFramePresent(1);
  RecordFrameSwap(); RecordFramePresent(2); RecordFramePresent(2);  // paused, then a repaint
  RecordWorldStep(); RecordReplayStep(); RecordReplayStep();
  RecordFrameSwap(); RecordFramePresent(4);                         // image 3 was lost
  deny_allocations = false;
  assert(FlushFrameTimes(&error));
  // The swap trace keeps its format: only samples after the first line.
  const auto swaps = Lines(output), signals = Lines(FrameSignalsPath(output));
  assert(swaps.size() == 5 && signals.size() == 9);
  for (size_t i = 1; i < swaps.size(); ++i)
    assert(swaps[i].starts_with("{\"type\":\"sample\",") && swaps[i].find("world") == std::string::npos);
  assert(Field(signals[0], "world_steps") == 2 && Field(signals[0], "replay_steps") == 2 && Field(signals[0], "origin_ns") == Field(swaps[0], "origin_ns"));
  assert(signals[0].find("\"swaps\":{\"total\":4,\"retained\":4,\"overwritten\":0,\"contention_drops\":0}") != std::string::npos);
  assert(signals[0].find("\"presents\":{\"total\":4,\"retained\":4,\"overwritten\":0,\"contention_drops\":0}") != std::string::npos);
  const uint64_t steps[] = {0, 1, 1, 2}, replays[] = {0, 0, 0, 2}, images[] = {1, 2, 2, 4};
  for (size_t i = 0; i < 4; ++i) {
    assert(signals[1 + i].starts_with("{\"type\":\"swap\",") && signals[5 + i].starts_with("{\"type\":\"present\","));
    assert(Field(signals[1 + i], "steady_ns") == Field(swaps[1 + i], "steady_ns"));
    assert(Field(signals[1 + i], "world_step") == steps[i] && Field(signals[5 + i], "image") == images[i]);
    assert(Field(signals[1 + i], "replay_step") == replays[i]);
  }
  // Late callers after the flush and a second session starting from zero.
  RecordWorldStep(); RecordReplayStep(); RecordFramePresent(9); RecordFrameSwap();
  assert(InitializeFrameTimes(config, &error));
  RecordFrameSwap();
  assert(FlushFrameTimes(&error));
  const auto fresh = Lines(FrameSignalsPath(output));
  assert(Field(fresh[1], "world_step") == 0 && Field(fresh[1], "replay_step") == 0);
  assert(fresh[0].find("real_time") == std::string::npos && fresh[1].find("round_ticks") == std::string::npos);
}
// With real time steps an update of 1/30 s counts two steps, and each swap has
// the round countdown. Without them every update is one, as in older traces.
void RealTimeSteps(const std::filesystem::path& output) {
  using namespace fnr3::port;
  std::string error;
  for (bool enabled : {false, true}) {
    FrameTimeOptions config;
    config.output = output;
    config.capacity = 8;
    config.real_time_steps = enabled;
    assert(InitializeFrameTimes(config, &error));
    timing::step_stats.passes = 5; timing::step_stats.doubles = 2; timing::lost_blanks.lost = 7;
    float ticks = 100;
    for (double seconds : {1. / 60, 1. / 30, double(1.f / 60), double(1.f / 30), 0., 5.}) {
      timing::step_stats.round_ticks = std::bit_cast<uint32_t>(ticks -= 1.5f);
      session::gameplay_pass = seconds > 0 && seconds < 1; session::gameplay_steps = seconds > .02 ? 2 : 1;
      RecordWorldStep(seconds); RecordFrameSwap();
    }
    assert(FlushFrameTimes(&error));
    const auto lines = Lines(FrameSignalsPath(output));
    const uint64_t one[] = {1, 2, 3, 4, 5, 6}, real[] = {1, 3, 4, 6, 7, 8};
    for (size_t i = 0; i < 6; ++i) {
      assert(Field(lines[1 + i], "world_step") == (enabled ? real : one)[i]);
      assert((lines[1 + i].find("\"round_ticks\":") != std::string::npos) == enabled);
    }
    assert(!enabled || lines[1].ends_with(",\"round_ticks\":98.5,\"gameplay_steps\":1,\"lost_blanks\":7}"));
    assert(!enabled || (Field(lines[2], "gameplay_steps") == 2 && Field(lines[5], "gameplay_steps") == 0));
    assert((lines[0].find("\"real_time_steps\":{\"passes\":5,\"doubles\":2,\"images\":0,\"lost_blanks\":7,") != std::string::npos) == enabled);
  }
}
}  // namespace
int main(int argc, char** argv) {
  using namespace fnr3::port;
  FrameTimeTrace trace(3);
  deny_allocations = true;
  trace.RecordAt(100);
  trace.RecordAt(200);
  trace.RecordAt(300);
  trace.RecordAt(400);
  trace.RecordAt(500);
  trace.RecordNow();
  deny_allocations = false;
  auto snapshot = trace.Snapshot();
  assert(snapshot.total_samples == 6 && snapshot.overwritten_samples == 3);
  assert(snapshot.samples.size() == 3);
  assert(snapshot.samples.front().sequence == 3 && snapshot.samples.front().steady_ns == 400);
  assert(snapshot.samples[1].sequence == 4 && snapshot.samples[1].steady_ns == 500);
  bool rejected = false;
  try { FrameTimeTrace invalid(0); } catch (const std::invalid_argument&) { rejected = true; }
  assert(rejected);
  FrameTimeTrace burst(20);
  uint64_t timestamp = 0;
  burst.RecordAt(timestamp);
  for (unsigned i = 0; i < 13; ++i) {
    timestamp += i >= 5 && i < 8 ? 50000000 : 33333333;
    burst.RecordAt(timestamp);
  }
  auto known = burst.Snapshot();
  assert(known.samples.size() == 14 && known.overwritten_samples == 0);
  assert(known.samples[6].steady_ns - known.samples[5].steady_ns == 50000000);
  std::string error;
  assert(InitializeFrameTimes({}, &error));
  RecordFrameSwap();  // off by default
  RecordWorldStep(); RecordFramePresent(1);
  assert(FlushFrameTimes(&error));
  if (argc > 1) {
    FrameTimeOptions config;
    config.output = argv[1];
    config.cache_state = "cold";
    config.scene = "contract_fixture";
    config.capacity = 2;
    assert(InitializeFrameTimes(config, &error));
    // Reinitialization must not invalidate a published live recorder.
    assert(!InitializeFrameTimes({}, &error));
    deny_allocations = true;
    RecordFrameSwap(); RecordFrameSwap(); RecordFrameSwap();
    deny_allocations = false;
    assert(FlushFrameTimes(&error));
    assert(InitializeFrameTimes({}, &error));
    assert(InitializeFrameTimes(config, &error));
    std::atomic<bool> start{false}, stop{false};
    std::atomic<unsigned> ready{0};
    std::array<std::thread, 4> producers;
    for (auto& producer : producers) producer = std::thread([&] {
      ready.fetch_add(1);
      while (!start.load()) std::this_thread::yield();
      while (!stop.load()) { RecordWorldStep(); RecordFrameSwap(); RecordFramePresent(1); }
      // These late calls must be harmless after the ring has been freed.
      for (unsigned i = 0; i < 1000; ++i) RecordFrameSwap();
    });
    while (ready.load() != producers.size()) std::this_thread::yield();
    start.store(true);
    for (unsigned i = 0; i < 1000; ++i) RecordFrameSwap();
    assert(FlushFrameTimes(&error));  // guest producers deliberately still live
    stop.store(true);
    for (auto& producer : producers) producer.join();
    assert(InitializeFrameTimes({}, &error));
    Signals(argv[1]);
    RealTimeSteps(argv[1]);
  }
}
