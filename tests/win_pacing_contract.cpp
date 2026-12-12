// Compile with the SDK's src/graphics on the header path. Project work by
// djultra64. Deterministic faults and clock boundaries exercise the SDK patch
// without sleeping.
#include <windows.h>

#include <cassert>
#include <cstdint>
namespace {
int closed, calls, spins;
bool create = true, arm = true;
uint64_t ticks;
double scalar = 1;
long long due;
DWORD result;
int object;
HANDLE FakeCreate(void*, void*, DWORD flags, DWORD access) {
  assert(flags == 2 && access == (TIMER_MODIFY_STATE | SYNCHRONIZE));
  return create ? &object : nullptr;
}
HANDLE FakeEvent(void*, BOOL manual, BOOL initial, void*) {
  assert(!manual && !initial);
  return &object;
}
BOOL FakeClose(HANDLE h) {
  assert(h == &object);
  ++closed;
  return TRUE;
}
BOOL FakeArm(HANDLE h, LARGE_INTEGER* d, LONG, void*, void*, BOOL) {
  assert(h == &object && d->QuadPart < 0);
  due = d->QuadPart;
  return arm;
}
DWORD FakeOne(HANDLE h, DWORD ms) {
  assert(h == &object && ms == 25);
  ++calls;
  return result;
}
DWORD FakeMany(DWORD n, HANDLE* h, BOOL all, DWORD ms) {
  assert(n == 2 && !all && h[0] == &object && h[1] == &object && ms == 10);
  ++calls;
  return result;
}
struct Clock {
  static double guest_time_scalar() { return scalar; }
  static uint64_t QueryGuestTickCount() { return ticks; }
};
}  // namespace
#undef YieldProcessor
#define YieldProcessor() (++spins, ++::ticks)
#define CreateEventW FakeEvent
#define CreateWaitableTimerExW FakeCreate
#define CloseHandle FakeClose
#define SetWaitableTimer FakeArm
#define WaitForSingleObject FakeOne
#define WaitForMultipleObjects FakeMany
#include "fnr3_win_pacing.h"

int main() {
  using namespace fnr3::win_pacing;
  assert(!WaitForRegister(0) && !WaitForRegister(1) && !WaitForRegister(0x200));
  {
    Timer t(false);
    assert(!t.available() && !t.Wait(2500, nullptr, 25));
  }
  create = false;
  {
    Timer t(true);
    assert(!t.available() && !t.UntilVblank<Clock>(0, 100, 6000));
  }
  create = true;
  {
    Timer t(true);
    assert(!t.UntilVblank<Clock>(0, 100, 0));
    scalar = .5;
    assert(!t.UntilVblank<Clock>(0, 100, 6000));
    scalar = 1;
    ticks = 101;
    assert(t.UntilVblank<Clock>(0, 100, 6000) && calls == 0);
    ticks = 0;
    assert(t.UntilVblank<Clock>(0, 100, 6000) && due == -161166);
    assert(t.UntilVblank<Clock>(0, 100, 1) && due == -170000);
    ticks = 97;
    assert(t.UntilVblank<Clock>(0, 100, 6000) && spins == 3);
    result = WAIT_OBJECT_0 + 1;
    assert(t.Wait(2500, WakeEvent(), 10) && due == -2500 && t.available());
    result = WAIT_TIMEOUT;
    assert(t.Wait(2500, WakeEvent(), 10) && !t.available());
    assert(!t.Wait(2500, WakeEvent(), 10));
  }
  assert(closed == 1);
  {
    Timer t(true);
    result = WAIT_FAILED;
    assert(!t.Wait(2500, WakeEvent(), 10) && !t.available());
  }
  {
    Timer t(true);
    arm = false;
    assert(!t.Wait(2500, WakeEvent(), 10) && !t.available());
  }
  assert(closed == 3);
  arm = true;
  result = WAIT_OBJECT_0;
  assert(WaitForRegister(0x100) && due == -2500);
}
