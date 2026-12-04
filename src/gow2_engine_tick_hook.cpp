// gow2 - ReXGlue Recompiled Project
//
// Runs the registered per-frame listeners, then the real UGameEngine::Tick.
#include "gow2_engine_tick.h"

#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc.h>

namespace rex::glue {
namespace {

std::vector<EngineTickListener>& Listeners() {
  // Function-local static, so registration from other files' static initializers works in any order.
  static std::vector<EngineTickListener> listeners;
  return listeners;
}

}  // namespace

void AddEngineTickListener(EngineTickListener listener) {
  if (listener == nullptr) return;
  Listeners().push_back(listener);
}

void RunEngineTickListeners(const PPCContext& ctx, uint8_t* base) {
  // With the stall sampler on, each listener is timed and every 30 s its total and worst cost are logged
  // (TICKCOST; the RVA names the function in the linker map), so our own per-frame work can be ruled in or out.
  static int frames = 0;
  static bool timed = false;
#ifdef _WIN32
  if (frames++ % 600 == 0) timed = rex::cvar::Query<int32_t>("gow2_stall_sampler_ms") > 0;
#endif
  if (!timed) {
    for (EngineTickListener listener : Listeners()) listener(ctx, base);
    return;
  }
#ifdef _WIN32
  struct Cost { int64_t total = 0, worst = 0; int over2ms = 0; };
  static std::vector<Cost> costs;
  static int64_t freq = 0, next_log = 0;
  if (!freq) QueryPerformanceFrequency(reinterpret_cast<LARGE_INTEGER*>(&freq));
  std::vector<EngineTickListener>& list = Listeners();
  costs.resize(list.size());
  LARGE_INTEGER a, b;
  for (size_t i = 0; i < list.size(); ++i) {
    QueryPerformanceCounter(&a);
    list[i](ctx, base);
    QueryPerformanceCounter(&b);
    const int64_t d = b.QuadPart - a.QuadPart;
    costs[i].total += d;
    if (d > costs[i].worst) costs[i].worst = d;
    if (d * 500 > freq) ++costs[i].over2ms;
  }
  if (b.QuadPart < next_log) return;
  if (next_log) {
    const uintptr_t image = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr));
    for (size_t i = 0; i < list.size(); ++i)
      REXLOG_INFO("TICKCOST listener exe+0x{:X}: {:.1f} ms in 30 s, worst {:.2f} ms, {} calls over 2 ms",
                  reinterpret_cast<uintptr_t>(list[i]) - image, 1000.0 * costs[i].total / freq,
                  1000.0 * costs[i].worst / freq, costs[i].over2ms);
  }
  costs.assign(list.size(), Cost{});
  next_log = b.QuadPart + 30 * freq;
#endif
}

}  // namespace rex::glue

REX_EXTERN(__imp__sub_824A2EA0);

// UGameEngine::Tick(float): r3 = engine, f1 = delta; called once per frame from UGearEngine::Tick (sub_828A4180).
REX_HOOK_RAW(sub_824A2EA0) {
  rex::glue::RunEngineTickListeners(ctx, base);
  __imp__sub_824A2EA0(ctx, base);
}
