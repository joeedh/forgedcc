#include "forgedcc/gpu/compile_times.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cstdio>
#include <mutex>

namespace forgedcc::gpu {

namespace {

/* The process's file, or null. It stays open until the process ends, and every line is flushed: some are killed. */
FILE *timesFile()
{
  static FILE *const file = []() -> FILE * {
    char folder[MAX_PATH], path[MAX_PATH + 64], here[MAX_PATH];
    const DWORD n = GetEnvironmentVariableA("FORGEDCC_COMPILE_TIMES", folder, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
      return nullptr;
    }
    snprintf(path, sizeof(path), "%s\\%lu-%llu.txt", folder, GetCurrentProcessId(), GetTickCount64());
    FILE *f = nullptr;
    if (fopen_s(&f, path, "w") != 0) {
      return nullptr;
    }
    const DWORD size = GetCurrentDirectoryA(MAX_PATH, here);
    fprintf(f, "%s\n", size > 0 && size < MAX_PATH ? here : "?");
    return f;
  }();
  return file;
}

} // namespace

CompileTimer::~CompileTimer()
{
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start_).count();
  FILE *f = ms >= 0.5 ? timesFile() : nullptr;
  if (f == nullptr) {
    return;
  }
  static std::mutex writing;
  const std::lock_guard<std::mutex> lock(writing);
  fprintf(f, "%s %.2f\n", part_, ms);
  fflush(f);
}

} // namespace forgedcc::gpu
