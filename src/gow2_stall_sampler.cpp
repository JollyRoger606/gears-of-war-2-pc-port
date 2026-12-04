// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
// Diagnostic stall sampler: samples every guest thread's call stack about 1000 times a second and,
// for an engine frame longer than gow2_stall_sampler_ms, writes what each thread was doing during
// that frame to gow2_stalls.txt next to the exe. Off by default; costs one cvar read per frame off.
#include "gow2_engine_tick.h"

#ifdef _WIN32
#include <windows.h>
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc.h>
#include <rex/ppc/func.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xthread.h>

REXCVAR_DEFINE_INT32(gow2_stall_sampler_ms, 0, "debug",
                     "Diagnostics: an engine frame longer than this many ms writes what every game "
                     "thread was doing to gow2_stalls.txt next to the exe. 0 = off.")
    .range(0, 1000);

namespace rex::glue {
namespace {

constexpr int kMaxThreads = 64;
constexpr int kFrames = 12;
constexpr int kSigFrames = 8;
constexpr size_t kRing = size_t(1) << 17;
constexpr size_t kQueue = 64;
constexpr int kMaxStalls = 3000;
constexpr size_t kStackBytes = 64 * 1024;

int64_t g_freq = 1;
int64_t Qpc() {
  LARGE_INTEGER v;
  QueryPerformanceCounter(&v);
  return v.QuadPart;
}

// ---- game thread -> sampler thread: single-producer single-consumer queue of stalled frames ----
struct Request {
  int64_t t0, t1;
};
Request g_queue[kQueue];
std::atomic<size_t> g_head{0};  // written by the game thread
std::atomic<size_t> g_tail{0};  // written by the sampler thread
std::atomic<int> g_threshold_ms{0};
std::atomic<bool> g_started{false};

// ---- guest function table, sorted by host address ----
struct FuncEntry {
  uintptr_t host;
  uint32_t guest;
};
std::vector<FuncEntry> g_funcs;
uintptr_t g_image_base = 0, g_image_end = 0;

// The containing recompiled function of a host address: nearest-lower host entry, as the crash watch.
bool FindGuest(uintptr_t addr, uint32_t* guest, uintptr_t* host = nullptr) {
  if (addr < g_image_base || addr >= g_image_end) return false;
  auto it = std::upper_bound(g_funcs.begin(), g_funcs.end(), addr,
                             [](uintptr_t a, const FuncEntry& e) { return a < e.host; });
  if (it == g_funcs.begin()) return false;
  *guest = (it - 1)->guest;
  if (host) *host = (it - 1)->host;
  return true;
}

bool BuildTable() {
  for (const PPCFuncMapping* m = PPCFuncMappings; m->host; ++m)
    g_funcs.push_back({reinterpret_cast<uintptr_t>(m->host), static_cast<uint32_t>(m->guest)});
  if (g_funcs.empty()) return false;
  std::stable_sort(g_funcs.begin(), g_funcs.end(), [](const FuncEntry& a, const FuncEntry& b) {
    return a.host < b.host;
  });
  // Several guest addresses can share one host entry; keep the first.
  g_funcs.erase(std::unique(g_funcs.begin(), g_funcs.end(),
                            [](const FuncEntry& a, const FuncEntry& b) { return a.host == b.host; }),
                g_funcs.end());
  HMODULE self = GetModuleHandleA(nullptr);
  g_image_base = reinterpret_cast<uintptr_t>(self);
  auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(reinterpret_cast<uint8_t*>(self) +
                                                 reinterpret_cast<IMAGE_DOS_HEADER*>(self)->e_lfanew);
  g_image_end = g_image_base + nt->OptionalHeader.SizeOfImage;
  for (size_t i : {size_t(0), g_funcs.size() / 2, g_funcs.size() - 1}) {
    uint32_t g = 0;
    if (!FindGuest(g_funcs[i].host, &g) || g != g_funcs[i].guest)
      REXLOG_ERROR("stall sampler: table self-check failed at entry {} (guest {:08X}, got {:08X})", i,
                   g_funcs[i].guest, g);
  }
  return true;
}

// ---- modules outside the exe (for leaf frames in rexruntime, ntdll, the GPU driver ...) ----
struct Module {
  uintptr_t base, end;
  std::string name;
};
std::vector<Module> g_modules(1, Module{0, 0, "?"});  // id 0 = unknown

uint64_t ModuleLeaf(uintptr_t rip) {
  for (size_t i = 1; i < g_modules.size(); ++i)
    if (rip >= g_modules[i].base && rip < g_modules[i].end)
      return (1ull << 63) | (uint64_t(i) << 32) | uint32_t(rip - g_modules[i].base);
  HMODULE mod = nullptr;
  if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                             GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         reinterpret_cast<LPCWSTR>(rip), &mod) &&
      g_modules.size() < 4096) {
    char path[MAX_PATH] = {};
    GetModuleFileNameA(mod, path, sizeof(path) - 1);
    const char* slash = strrchr(path, '\\');
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(reinterpret_cast<uint8_t*>(mod) +
                                                   reinterpret_cast<IMAGE_DOS_HEADER*>(mod)->e_lfanew);
    const uintptr_t base = reinterpret_cast<uintptr_t>(mod);
    g_modules.push_back({base, base + nt->OptionalHeader.SizeOfImage, slash ? slash + 1 : path});
    return (1ull << 63) | (uint64_t(g_modules.size() - 1) << 32) | uint32_t(rip - base);
  }
  return (1ull << 63) | uint32_t(rip);
}

std::string LeafName(uint64_t leaf) {
  char b[48];
  if ((leaf >> 62) == 1) {  // host code in the exe: the start RVA of its function (see the linker map)
    snprintf(b, sizeof(b), "exe+0x%X", uint32_t(leaf));
    return b;
  }
  if (!(leaf >> 63)) {
    snprintf(b, sizeof(b), "sub_%08X", uint32_t(leaf));
    return b;
  }
  const size_t id = (leaf >> 32) & 0x7FFFFFFF;
  snprintf(b, sizeof(b), "+0x%X", uint32_t(leaf));
  return (id < g_modules.size() ? g_modules[id].name : std::string("?")) + b;
}

// ---- samples ----
struct Sample {
  int64_t t;
  uint64_t leaf;
  uint32_t frames[kFrames];
  uint16_t thread;  // index into g_info
  uint8_t n;
};
std::vector<Sample> g_ring;
uint64_t g_written = 0;

struct ThreadInfo {
  uint32_t tid;
  uint32_t start;
};
std::vector<ThreadInfo> g_info;  // every thread ever seen, never reordered

struct Active {
  HANDLE handle;
  uint16_t info;
};

// A stack that vanishes under us (thread exit right after ResumeThread) must not kill the game.
bool CopyStack(const void* from, void* to, size_t bytes) {
  __try {
    memcpy(to, from, bytes);
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

void Record(const Active& a, const CONTEXT& c, int64_t now) {
  Sample& s = g_ring[g_written % kRing];
  s.t = now;
  s.thread = a.info;
  s.n = 0;
  const uintptr_t rip = c.Rip;
  uint32_t leaf_guest = 0;
  uintptr_t leaf_host = 0;
  const bool in_image = FindGuest(rip, &leaf_guest, &leaf_host);
  s.leaf = in_image ? leaf_guest : ModuleLeaf(rip);
  // Host code linked after the last hook (our glue, fmt, spdlog, SDL) would otherwise be credited to
  // the nearest recompiled function; its own unwind entry names the function it really is.
  DWORD64 img = 0;
  if (in_image)
    if (auto* rf = RtlLookupFunctionEntry(rip, &img, nullptr); rf && img + rf->BeginAddress != leaf_host)
      s.leaf = (1ull << 62) | rf->BeginAddress;

  MEMORY_BASIC_INFORMATION mbi{};
  if (VirtualQuery(reinterpret_cast<void*>(c.Rsp), &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT &&
      !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) {
    size_t bytes = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize - c.Rsp;
    bytes = std::min(bytes, kStackBytes) & ~size_t(7);
    uint64_t buf[kStackBytes / 8];
    if (CopyStack(reinterpret_cast<void*>(c.Rsp), buf, bytes)) {
      uint32_t last = in_image ? leaf_guest : 0;
      for (size_t i = 0; i < bytes / 8 && s.n < kFrames; ++i) {
        uint32_t g;
        if (!FindGuest(buf[i], &g) || g == last) continue;
        last = g;
        s.frames[s.n++] = g;
      }
    }
  }
  ++g_written;
}

// ---- output ----
std::string g_path;

void Put(std::string& out, const char* fmt, ...) {
  char b[512];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(b, sizeof(b), fmt, ap);
  va_end(ap);
  out += b;
}

void Flush(const std::string& s) {
  FILE* f = nullptr;
  if (fopen_s(&f, g_path.c_str(), "ab") == 0 && f) {
    fwrite(s.data(), 1, s.size(), f);
    fclose(f);
  }
}

double Secs(int64_t t, int64_t start) { return double(t - start) / double(g_freq); }

void WriteStall(const Request& r, int64_t start) {
  std::string out;
  Put(out, "== stall at %.3f s: frame %.1f ms\n", Secs(r.t1, start), 1000.0 * double(r.t1 - r.t0) / double(g_freq));
  std::vector<std::map<std::array<uint32_t, 2 + kSigFrames>, uint32_t>> sigs(g_info.size());
  std::vector<uint32_t> count(g_info.size(), 0);
  const uint64_t first = g_written > kRing ? g_written - kRing : 0;
  for (uint64_t i = first; i < g_written; ++i) {
    const Sample& s = g_ring[i % kRing];
    if (s.t < r.t0 || s.t > r.t1) continue;
    std::array<uint32_t, 2 + kSigFrames> k{};
    k[0] = uint32_t(s.leaf >> 32);
    k[1] = uint32_t(s.leaf);
    for (int j = 0; j < kSigFrames && j < s.n; ++j) k[2 + j] = s.frames[j];
    ++sigs[s.thread][k];
    ++count[s.thread];
  }
  for (size_t t = 0; t < g_info.size(); ++t) {
    if (!count[t]) continue;
    Put(out, "thread %u start sub_%08X: %u samples\n", g_info[t].tid, g_info[t].start, count[t]);
    std::vector<std::pair<uint32_t, std::array<uint32_t, 2 + kSigFrames>>> top;
    for (auto& [k, n] : sigs[t]) top.push_back({n, k});
    std::sort(top.begin(), top.end(), [](auto& a, auto& b) { return a.first > b.first; });
    for (size_t j = 0; j < top.size() && j < 6; ++j) {
      const auto& k = top[j].second;
      out += "  " + std::to_string(top[j].first) + "x " + LeafName((uint64_t(k[0]) << 32) | k[1]);
      for (int f = 0; f < kSigFrames && k[2 + f]; ++f) Put(out, " <- sub_%08X", k[2 + f]);
      out += "\n";
    }
  }
  Flush(out);
}

using Tally = std::unordered_map<uint64_t, uint32_t>;

void WriteBaseline(std::vector<Tally>& tallies) {
  std::string out = "== baseline last 60 s\n";
  for (size_t t = 0; t < tallies.size() && t < g_info.size(); ++t) {
    uint64_t total = 0;
    for (auto& [l, n] : tallies[t]) total += n;
    if (!total) continue;
    Put(out, "thread %u start sub_%08X: %llu samples\n", g_info[t].tid, g_info[t].start,
        static_cast<unsigned long long>(total));
    std::vector<std::pair<uint32_t, uint64_t>> top;
    for (auto& [l, n] : tallies[t]) top.push_back({n, l});
    std::sort(top.begin(), top.end(), [](auto& a, auto& b) { return a.first > b.first; });
    for (size_t j = 0; j < top.size() && j < 8; ++j)
      Put(out, "  %5.1f%% %s\n", 100.0 * top[j].first / double(total), LeafName(top[j].second).c_str());
    tallies[t].clear();
  }
  Flush(out);
}

// ---- the sampler thread ----
DWORD WINAPI SamplerMain(void*) {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
  SetThreadDescription(GetCurrentThread(), L"gow2 stall sampler");
  g_ring.resize(kRing);
  if (!BuildTable() || !rex::system::kernel_state()) {
    REXLOG_WARN("stall sampler: function table or kernel state unavailable, sampler stopped");
    return 0;
  }
  char exe[MAX_PATH];
  const DWORD n = GetModuleFileNameA(nullptr, exe, sizeof(exe));
  char* slash = strrchr(exe, '\\');
  if (!n || !slash) {
    REXLOG_WARN("stall sampler: cannot locate the exe folder, sampler stopped");
    return 0;
  }
  strcpy_s(slash + 1, sizeof(exe) - (slash + 1 - exe), "gow2_stalls.txt");
  g_path = exe;

  HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                        TIMER_ALL_ACCESS);
  if (timer) {
    LARGE_INTEGER due;
    due.QuadPart = -10000;
    SetWaitableTimer(timer, &due, 1, nullptr, nullptr, FALSE);
  }

  const DWORD self_tid = GetCurrentThreadId();
  const int64_t start = Qpc();
  std::vector<Active> active;
  std::vector<rex::system::object_ref<rex::system::XThread>> held;  // keeps the handles valid
  std::vector<Tally> tallies;
  int64_t next_refresh = 0, next_baseline = start + 60 * g_freq;
  bool header_written = false, warned = false;
  uint64_t suspended_ok = 0;
  int stalls = 0;
  Request pending{};
  bool have_pending = false;

  for (;;) {
    const int64_t now = Qpc();

    if (now >= next_refresh) {
      next_refresh = now + g_freq / 2;
      active.clear();
      held = rex::system::kernel_state()->object_table()->GetObjectsByType<rex::system::XThread>();
      for (auto& t : held) {
        if (active.size() >= kMaxThreads) break;
        if (!t->is_guest_thread() || !t->thread()) continue;
        HANDLE h = static_cast<HANDLE>(t->thread()->native_handle());
        const DWORD tid = h ? GetThreadId(h) : 0;
        if (!tid || tid == self_tid) continue;
        size_t idx = 0;
        while (idx < g_info.size() && g_info[idx].tid != tid) ++idx;
        if (idx == g_info.size()) {
          if (idx >= 4096) continue;
          g_info.push_back({tid, t->creation_params()->start_address});
          tallies.emplace_back();
        }
        active.push_back({h, static_cast<uint16_t>(idx)});
      }
      if (!header_written && !active.empty()) {
        header_written = true;
        std::string out;
        Put(out, "=== stall sampler run: threshold %d ms, threads:", g_threshold_ms.load());
        for (auto& a : active) Put(out, " %u(sub_%08X)", g_info[a.info].tid, g_info[a.info].start);
        out += "\n";
        Flush(out);
      }
      if (!warned && !suspended_ok && now - start > 5 * g_freq) {
        warned = true;
        REXLOG_WARN("stall sampler: no guest thread could be suspended in 5 s; samples will be empty");
      }
    }

    for (const Active& a : active) {
      CONTEXT c;
      c.ContextFlags = CONTEXT_CONTROL;
      // Nothing between suspend and resume: the thread may hold the heap or logger lock.
      if (SuspendThread(a.handle) == DWORD(-1)) continue;
      const BOOL ok = GetThreadContext(a.handle, &c);
      ResumeThread(a.handle);
      if (!ok) continue;
      ++suspended_ok;
      Record(a, c, now);
      ++tallies[a.info][g_ring[(g_written - 1) % kRing].leaf];
    }

    if (!have_pending) {
      const size_t tail = g_tail.load(std::memory_order_relaxed);
      if (tail != g_head.load(std::memory_order_acquire)) {
        pending = g_queue[tail % kQueue];
        g_tail.store(tail + 1, std::memory_order_release);
        have_pending = true;
      }
    }
    if (have_pending && Qpc() > pending.t1 + 2 * g_freq / 1000) {
      have_pending = false;
      if (stalls < kMaxStalls) {
        ++stalls;
        WriteStall(pending, start);
      }
    }
    if (Qpc() >= next_baseline) {
      next_baseline += 60 * g_freq;
      WriteBaseline(tallies);
    }

    if (timer)
      WaitForSingleObject(timer, 100);
    else
      Sleep(1);
  }
}

// ---- game thread ----
void StallSamplerTick(const PPCContext& ctx, uint8_t* base) {
  (void)ctx;
  (void)base;
  static int64_t prev = 0;
  const int ms = REXCVAR_GET(gow2_stall_sampler_ms);
  if (ms <= 0) {
    prev = 0;
    return;
  }
  g_threshold_ms.store(ms, std::memory_order_relaxed);
  if (!g_started.exchange(true)) {
    QueryPerformanceFrequency(reinterpret_cast<LARGE_INTEGER*>(&g_freq));
    if (HANDLE h = CreateThread(nullptr, 0, &SamplerMain, nullptr, 0, nullptr)) CloseHandle(h);
  }
  const int64_t t = Qpc();
  if (prev && (t - prev) * 1000 > int64_t(ms) * g_freq) {
    const size_t head = g_head.load(std::memory_order_relaxed);
    if (head - g_tail.load(std::memory_order_acquire) < kQueue) {
      g_queue[head % kQueue] = {prev, t};
      g_head.store(head + 1, std::memory_order_release);
    }
  }
  prev = t;
}

[[maybe_unused]] const bool kRegistered = (AddEngineTickListener(&StallSamplerTick), true);

}  // namespace
}  // namespace rex::glue
#endif  // _WIN32
