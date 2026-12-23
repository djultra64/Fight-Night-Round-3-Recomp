// Always-on frame pace summary kept in memory. Project work: djultra64.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace fnr3::port::pace {
struct Summary {
  uint64_t frames = 0, steps = 0;                         // steps: at the selected frame rate
  double seconds = 0, fps = 0, low1 = 0;                  // low1: FPS of the slowest 1%
  double p50 = 0, p95 = 0, p99 = 0, p999 = 0, max = 0;    // milliseconds
  std::array<uint64_t, 4> late{};                         // more than kLate[i] ms
};
constexpr std::array<double, 4> kLate{25., 33.4, 50., 100.};

// Fixed memory: adding a frame touches one bucket. Percentiles are accurate to
// half a bucket (0.025 ms); FPS, the maximum and the late counts are exact.
class Histogram {
public:
  static constexpr uint64_t kStepNs = 50'000;
  static constexpr size_t kBuckets = 4000;  // up to 200 ms, then one overflow group
  void Reset() noexcept { *this = {}; }
  void Add(uint64_t ns, uint32_t steps = 1) noexcept {
    ++frames_; steps_ += steps; total_ns_ += ns; max_ns_ = std::max(max_ns_, ns);
    if (const auto bucket = ns / kStepNs; bucket < kBuckets) ++counts_[bucket];
    else { ++over_; over_ns_ += ns; }
    if (ns > uint64_t(kLate[0] * 1e6))
      for (size_t i = 0; i < kLate.size(); ++i) late_[i] += ns > uint64_t(kLate[i] * 1e6);
  }
  void Merge(const Histogram& other) noexcept {
    for (size_t i = 0; i < kBuckets; ++i) counts_[i] += other.counts_[i];
    for (size_t i = 0; i < late_.size(); ++i) late_[i] += other.late_[i];
    frames_ += other.frames_; steps_ += other.steps_; total_ns_ += other.total_ns_;
    over_ += other.over_; over_ns_ += other.over_ns_;
    max_ns_ = std::max(max_ns_, other.max_ns_);
  }
  uint64_t total_ns() const noexcept { return total_ns_; }
  Summary Summarize() const noexcept {
    Summary s;
    s.frames = frames_; s.steps = steps_;
    if (!frames_ || !total_ns_) return s;
    s.seconds = double(total_ns_) * 1e-9;
    s.fps = double(frames_) / s.seconds;
    s.max = double(max_ns_) * 1e-6;
    s.late = late_;
    // Same definitions as the project's trace analysis: rank ceil(q * n), and
    // the mean of the ceil(n / 100) longest intervals.
    s.p50 = Percentile(.5); s.p95 = Percentile(.95); s.p99 = Percentile(.99); s.p999 = Percentile(.999);
    uint64_t left = (frames_ + 99) / 100;
    const double worst = double(left);
    double sum = 0;
    if (over_) {
      const auto used = std::min(left, over_);
      sum += double(over_ns_) * 1e-6 / double(over_) * double(used);
      left -= used;
    }
    for (size_t i = kBuckets; left && i-- > 0;) {
      const auto used = std::min<uint64_t>(left, counts_[i]);
      sum += Middle(i) * double(used);
      left -= used;
    }
    s.low1 = 1000. * worst / sum;
    return s;
  }
private:
  double Middle(size_t bucket) const noexcept {
    return std::min((double(bucket) + .5) * double(kStepNs), double(max_ns_)) * 1e-6;
  }
  double Percentile(double q) const noexcept {
    const auto rank = uint64_t(std::ceil(q * double(frames_)));
    uint64_t seen = 0;
    for (size_t i = 0; i < kBuckets; ++i)
      if ((seen += counts_[i]) >= rank) return Middle(i);
    return double(max_ns_) * 1e-6;
  }
  std::array<uint32_t, kBuckets> counts_{};
  std::array<uint64_t, kLate.size()> late_{};
  uint64_t frames_ = 0, steps_ = 0, total_ns_ = 0, over_ = 0, over_ns_ = 0, max_ns_ = 0;
};

// Splits the session into stretches of play. A stretch survives short breaks
// (slow motion, a camera cut) and ends after kBreakNs without gameplay, so
// nothing is reported while the player is fighting. Not thread safe.
class Monitor {
public:
  static constexpr uint64_t kReportNs = 10'000'000'000, kBreakNs = 3'000'000'000;
  // True when a stretch worth reporting has just ended.
  bool Swap(uint64_t now, bool playing, uint32_t steps = 1) noexcept {
    const auto previous = previous_ns_;
    previous_ns_ = now;
    if (!previous || now <= previous) { playing_ = playing; return false; }
    const auto elapsed = now - previous;
    const bool continuous = playing && playing_;
    playing_ = playing;
    if (playing) last_play_ns_ = now;
    if (continuous) {
      if (!current_.total_ns()) begin_ns_ = previous;
      current_.Add(elapsed, steps);
      return false;
    }
    rest_.Add(elapsed);
    if (playing || !current_.total_ns() || now - last_play_ns_ < kBreakNs) return false;
    return Close();
  }
  // Ends the open stretch. False if it was too short to be reported on its own.
  bool Close() noexcept {
    const bool report = current_.total_ns() >= kReportNs;
    if (report) { finished_ = current_.Summarize(); finished_begin_ns_ = begin_ns_; ++stretches_; }
    if (current_.total_ns()) { play_.Merge(current_); current_.Reset(); }
    return report;
  }
  uint32_t stretches() const noexcept { return stretches_; }
  const Summary& finished() const noexcept { return finished_; }
  uint64_t finished_begin_ns() const noexcept { return finished_begin_ns_; }
  Summary play() const noexcept { return play_.Summarize(); }
  Summary rest() const noexcept { return rest_.Summarize(); }
private:
  Histogram current_, play_, rest_;
  Summary finished_{};
  uint64_t previous_ns_ = 0, last_play_ns_ = 0, begin_ns_ = 0, finished_begin_ns_ = 0;
  uint32_t stretches_ = 0;
  bool playing_ = false;
};

// Gameplay advances whole steps, one per frame unless the frame stood for two, so
// speed is the share of the selected rate that they reached. Pass 0 elsewhere.
inline std::string Describe(const Summary& s, unsigned target) {
  if (!s.frames) return "no frames";
  char speed[32] = "", text[256];
  if (target) std::snprintf(speed, sizeof speed, " (speed %.1f%%)", 100. * double(s.steps) / s.seconds / target);
  std::snprintf(text, sizeof text,
      "%.1f s, %.2f FPS%s, 1%% low %.2f, ms p50 %.2f p95 %.2f p99 %.2f p99.9 %.2f max %.2f, "
      "late >25 %llu >33.4 %llu >50 %llu >100 %llu",
      s.seconds, s.fps, speed, s.low1, s.p50, s.p95, s.p99, s.p999, s.max,
      static_cast<unsigned long long>(s.late[0]), static_cast<unsigned long long>(s.late[1]),
      static_cast<unsigned long long>(s.late[2]), static_cast<unsigned long long>(s.late[3]));
  return text;
}
}  // namespace fnr3::port::pace
