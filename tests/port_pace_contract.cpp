// Always-on frame summary contract. Project work: djultra64.
#include "port_pace.h"
#include <cstdlib>
#include <iostream>
#include <random>
#include <vector>
using namespace fnr3::port::pace;
#define CHECK(x) do { if (!(x)) { std::cerr << "line " << __LINE__ << ": " #x "\n"; std::exit(1); } } while (0)
namespace {
constexpr uint64_t kFrame = 16'666'667, kMs = 1'000'000;
bool Near(double a, double b, double tolerance) { return std::abs(a - b) <= tolerance; }

// Reference computed from the sorted list, as the project's analysis does it.
void MatchesExactCalculation() {
  std::mt19937_64 random(7);
  std::vector<uint64_t> values;
  Histogram histogram;
  for (int i = 0; i < 20'011; ++i) {
    uint64_t ns = 14 * kMs + random() % (5 * kMs);
    if (i % 97 == 0) ns += 17 * kMs;
    if (i == 5000) ns = 340 * kMs;  // beyond the last bucket
    values.push_back(ns);
    histogram.Add(ns);
  }
  std::sort(values.begin(), values.end());
  const auto exact = [&](double q) { return double(values[size_t(std::ceil(q * double(values.size()))) - 1]) * 1e-6; };
  double total = 0, worst = 0;
  const size_t slow = (values.size() + 99) / 100;
  for (size_t i = 0; i < values.size(); ++i) {
    total += double(values[i]);
    if (i >= values.size() - slow) worst += double(values[i]) * 1e-6;
  }
  const auto s = histogram.Summarize();
  CHECK(s.frames == values.size());
  CHECK(Near(s.fps, double(values.size()) / (total * 1e-9), 1e-9));
  CHECK(Near(s.p50, exact(.5), .026) && Near(s.p95, exact(.95), .026));
  CHECK(Near(s.p99, exact(.99), .026) && Near(s.p999, exact(.999), .026));
  CHECK(s.max == 340. && Near(s.low1, 1000. * double(slow) / worst, .06));
  for (size_t i = 0; i < kLate.size(); ++i) {
    uint64_t late = 0;
    for (const auto ns : values) late += double(ns) > kLate[i] * 1e6;
    CHECK(s.late[i] == late);
  }
}

void LimitsAreExclusiveAndEmptyIsSafe() {
  Histogram histogram;
  CHECK(histogram.Summarize().frames == 0 && Describe(histogram.Summarize(), 60) == "no frames");
  histogram.Add(25 * kMs);
  CHECK(histogram.Summarize().late[0] == 0);
  histogram.Add(25 * kMs + 1);
  CHECK(histogram.Summarize().late[0] == 1 && histogram.Summarize().late[1] == 0);
}

struct Session {
  Monitor monitor;
  uint64_t now = kMs;
  std::vector<Summary> finished;
  std::vector<double> begins;
  void Run(double seconds, bool playing, uint64_t frame = kFrame) {
    for (uint64_t end = now + uint64_t(seconds * 1e9); now < end;) {
      now += frame;
      if (!monitor.Swap(now, playing)) continue;
      // A report queues work on another thread and writes a line: never in play.
      CHECK(!playing && monitor.stretches() == finished.size() + 1);
      finished.push_back(monitor.finished());
      begins.push_back(double(monitor.finished_begin_ns()) * 1e-9);
    }
  }
};

void RoundsAreReportedApart() {
  Session s;
  s.Run(80, false);
  s.Run(180, true);
  s.Run(1, false);   // slow motion: the same round continues
  s.Run(20, true);
  s.Run(40, false);
  s.Run(180, true, 22'222'222);
  s.Run(5, false);
  CHECK(s.finished.size() == 2 && Near(s.begins[0], 80, .1) && Near(s.begins[1], 321, .1));
  CHECK(Near(s.finished[0].seconds, 200, .1) && Near(s.finished[0].fps, 60, .01));
  CHECK(Near(s.finished[1].seconds, 180, .1) && Near(s.finished[1].fps, 45, .01));
  CHECK(!s.monitor.Close());
  CHECK(Near(s.monitor.play().seconds, 380, .2) && Near(s.monitor.rest().seconds, 126, .2));
  CHECK(Describe(s.finished[1], 60).find("45.00 FPS (speed 75.0%)") != std::string::npos);
}

void ShortStretchesOnlyCountInTheTotal() {
  Session s;
  s.Run(6, true); s.Run(10, false);
  CHECK(s.finished.empty() && s.monitor.stretches() == 0 && Near(s.monitor.play().seconds, 6, .1));
  s.Run(6, true); s.Run(1, false); s.Run(6, true);
  CHECK(s.finished.empty() && s.monitor.stretches() == 0);  // over 10 s, still playing: silence
  CHECK(s.monitor.Close() && s.monitor.stretches() == 1);   // closed while playing
  CHECK(Near(s.monitor.finished().seconds, 12, .1) && Near(double(s.monitor.finished_begin_ns()) * 1e-9, 16, .1));
  CHECK(!s.monitor.Close() && Near(s.monitor.play().seconds, 18, .2));
}

void SpeedCountsStepsNotFrames() {
  Monitor monitor;
  uint64_t now = kMs;
  for (int n = 0; n < 2401; ++n, now += 25 * kMs) monitor.Swap(now, true, 1 + n % 2);  // 40 FPS, 60 steps a second
  CHECK(monitor.Close() && monitor.finished().frames == 2400 && monitor.finished().steps == 3600);
  CHECK(Describe(monitor.finished(), 60).find("40.00 FPS (speed 100.0%)") != std::string::npos);
  CHECK(monitor.play().steps == 3600);
}

void ClockThatDoesNotAdvanceIsIgnored() {
  Monitor monitor;
  monitor.Swap(kMs, true); monitor.Swap(kMs, true); monitor.Swap(kMs - 1, true);
  CHECK(monitor.play().frames == 0 && monitor.rest().frames == 0);
}
}  // namespace

int main(int argc, char**) {
  if (argc > 1) {  // replay: one "steady_ns playing" pair per line on stdin
    Monitor monitor;
    uint64_t ns; int playing;
    while (std::cin >> ns >> playing)
      if (monitor.Swap(ns, playing)) std::cout << Describe(monitor.finished(), 60) << '\n';
    if (monitor.Close()) std::cout << Describe(monitor.finished(), 60) << '\n';
    std::cout << Describe(monitor.play(), 60) << '\n';
    return 0;
  }
  MatchesExactCalculation();
  LimitsAreExclusiveAndEmptyIsSafe();
  RoundsAreReportedApart();
  ShortStretchesOnlyCountInTheTotal();
  SpeedCountsStepsNotFrames();
  ClockThatDoesNotAdvanceIsIgnored();
  std::cout << "Frame pace contract passed\n";
}
