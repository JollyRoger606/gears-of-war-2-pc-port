// Tiny launcher: starts gow2.exe from its own folder with the settings of one variant, so a
// variant is a double-click. Built four times by scripts/build-launchers.ps1:
//   LAUNCH_PERF 1  the performance patch: ROV render target path (SDK patch 0018)
//   LAUNCH_PERF 0  without it: host render targets, the way the port ran before
//   LAUNCH_NR   1  DLSS Super Resolution plus DLSS NR at half size (SDK patches 0019, 0020, experimental)
//   LAUNCH_NR   0  no NR; the upscaler stays as gow2.toml says
// Extra arguments given to the launcher are passed on to gow2.exe.
#ifndef LAUNCH_PERF
#error define LAUNCH_PERF (0 or 1)
#endif
#ifndef LAUNCH_NR
#error define LAUNCH_NR (0 or 1)
#endif
// LAUNCH_UPSTREAM 1: the copy in the "upstream" folder next to the launcher, whose SDK DLLs carry the
// patches of sdk/patches-upstream on top of ours. It shares this folder's settings: at every start the
// newer of the two gow2.toml files replaces the other, so a change saved in either build reaches both.
// Its "textures" folder is a junction to this one's.
#ifndef LAUNCH_UPSTREAM
#define LAUNCH_UPSTREAM 0
#endif

#include <windows.h>

#include <string>

namespace {

bool Exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

// Last write time, zero when the file is not there.
ULONGLONG WrittenAt(const std::wstring& path) {
  WIN32_FILE_ATTRIBUTE_DATA data = {};
  if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return 0;
  return (ULONGLONG(data.ftLastWriteTime.dwHighDateTime) << 32) | data.ftLastWriteTime.dwLowDateTime;
}

// The newer of the two files replaces the other (a missing one counts as oldest).
void SyncNewest(const std::wstring& a, const std::wstring& b) {
  const ULONGLONG ta = WrittenAt(a), tb = WrittenAt(b);
  if (ta > tb) CopyFileW(a.c_str(), b.c_str(), FALSE);
  if (tb > ta) CopyFileW(b.c_str(), a.c_str(), FALSE);
}

std::wstring DirOf(const std::wstring& path) {
  const size_t cut = path.find_last_of(L"\\/");
  return cut == std::wstring::npos ? L"." : path.substr(0, cut);
}

// The command line after our own program name.
std::wstring ForwardedArgs() {
  const wchar_t* c = GetCommandLineW();
  if (*c == L'"') {
    ++c;
    while (*c && *c != L'"') ++c;
    if (*c) ++c;
  } else {
    while (*c && *c != L' ') ++c;
  }
  while (*c == L' ') ++c;
  return c;
}

// <folder or a parent>\game-data\default.xex, up to five levels up; empty when there is none.
std::wstring FindGameData(std::wstring dir) {
  for (int i = 0; i < 6 && !dir.empty(); ++i) {
    const std::wstring candidate = dir + L"\\game-data";
    if (Exists(candidate + L"\\default.xex")) return candidate;
    const std::wstring parent = DirOf(dir);
    if (parent == dir || parent == L".") break;
    dir = parent;
  }
  return L"";
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
  wchar_t self[MAX_PATH * 2] = {};
  GetModuleFileNameW(nullptr, self, MAX_PATH * 2);
  const std::wstring dir = DirOf(self);
#if LAUNCH_UPSTREAM
  const std::wstring run_dir = dir + L"\\upstream";
#else
  const std::wstring run_dir = dir;
#endif
  const std::wstring exe = run_dir + L"\\gow2.exe";
  if (!Exists(exe)) {
    MessageBoxW(nullptr, (L"gow2.exe was not found here:\n" + run_dir).c_str(), L"Gears of War 2",
                MB_ICONERROR);
    return 1;
  }
#if LAUNCH_UPSTREAM
  SyncNewest(dir + L"\\gow2.toml", run_dir + L"\\gow2.toml");
#endif
#if LAUNCH_NR
  if (!Exists(dir + L"\\nvngx_dlssnr.dll")) {
    MessageBoxW(nullptr,
                L"nvngx_dlssnr.dll is not next to the launcher, so DLSS NR will stay off (DLSS alone still runs).",
                L"Gears of War 2", MB_ICONWARNING);
  }
#endif

  const std::wstring forwarded = ForwardedArgs();
  std::wstring cmd = L"\"" + exe + L"\"";
#if LAUNCH_PERF
  cmd += L" --render_target_path_d3d12=rov";
#else
  cmd += L" --render_target_path_d3d12=rtv";
#endif
#if LAUNCH_NR
  cmd += L" --gow2_temporal=true --gow2_upscaler=dlss --gow2_nr=true --gow2_nr_scale=0.5";
#endif
  if (forwarded.find(L"game_data_root") == std::wstring::npos) {
    const std::wstring data = FindGameData(dir);
    if (!data.empty()) cmd += L" \"--game_data_root=" + data + L"\"";
  }
  if (!forwarded.empty()) cmd += L" " + forwarded;

  STARTUPINFOW si = {sizeof si};
  PROCESS_INFORMATION pi = {};
  if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, run_dir.c_str(), &si, &pi)) {
    MessageBoxW(nullptr, (L"Could not start " + exe).c_str(), L"Gears of War 2", MB_ICONERROR);
    return 1;
  }
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return 0;
}
