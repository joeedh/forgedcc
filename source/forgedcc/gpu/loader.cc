#include "forgedcc/gpu/loader.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace forgedcc::gpu {

using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::string;

namespace {

litestl::util::Vector<LoadedLibrary> g_loaded;

string toUtf8(const wchar_t *w)
{
  char buf[4 * MAX_PATH];
  const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, buf, int(sizeof(buf)), nullptr, nullptr);
  return n > 0 ? string(buf) : string("?");
}

/** The module this function is linked into. */
HMODULE thisModule()
{
  HMODULE m = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     reinterpret_cast<LPCWSTR>(&thisModule), &m);
  return m;
}

Status loadOne(const wchar_t *dir, const wchar_t *name)
{
  wchar_t full[MAX_PATH];
  if (swprintf(full, MAX_PATH, L"%ls\\%ls", dir, name) < 0) {
    return Status::error(StatusCode::Internal, "the GPU DLL path is too long");
  }
  if (HMODULE already = GetModuleHandleW(name)) {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(already, path, MAX_PATH);
    if (_wcsicmp(path, full) != 0) {
      return Status::error(StatusCode::FailedPrecondition,
                           string("another copy is already loaded: ") + toUtf8(path).c_str() +
                               ", not " + toUtf8(full).c_str());
    }
  }
  /* Its own imports resolve from its directory first. */
  HMODULE m = LoadLibraryExW(full, nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
  if (m == nullptr) {
    char code[32];
    snprintf(code, sizeof(code), " (error %lu)", GetLastError());
    return Status::error(StatusCode::NotFound,
                         string("can't load ") + toUtf8(full).c_str() + code +
                             ": it ships beside the module, from node tools/install-gpu-deps.mjs");
  }
  g_loaded.append(LoadedLibrary{toUtf8(name), toUtf8(full)});
  return Status();
}

} // namespace

Status loadLibraries()
{
  if (!g_loaded.isEmpty()) {
    return Status();
  }
  wchar_t dir[MAX_PATH];
  const DWORD n = GetModuleFileNameW(thisModule(), dir, MAX_PATH);
  if (n == 0 || n >= MAX_PATH) {
    return Status::error(StatusCode::Internal, "can't find the module's own path");
  }
  if (wchar_t *slash = wcsrchr(dir, L'\\')) {
    *slash = 0;
  }
  for (const wchar_t *name : {L"forgedcc_dawn.dll", L"slang-compiler.dll"}) {
    Status s = loadOne(dir, name);
    if (!s.ok()) {
      g_loaded.clear();
      return s;
    }
  }
  return Status();
}

const litestl::util::Vector<LoadedLibrary> &loadedLibraries()
{
  return g_loaded;
}

string modulePath(const char *name)
{
  HMODULE m = GetModuleHandleA(name);
  if (m == nullptr) {
    return string("");
  }
  wchar_t path[MAX_PATH];
  GetModuleFileNameW(m, path, MAX_PATH);
  return toUtf8(path);
}

} // namespace forgedcc::gpu
