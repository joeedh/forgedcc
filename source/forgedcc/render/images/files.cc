#include "forgedcc/render/images/files.h"

#include <cstdio>
#include <cstring>
#include <string>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <sys/stat.h>
#endif

namespace forgedcc::render::images {

using coredcc::Result;
using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::string;
using litestl::util::Vector;

namespace {

bool isSlash(char c)
{
  return c == '/' || c == '\\';
}

Status refusedServer()
{
  return Status::error(StatusCode::InvalidArgument, "paths on a server (\\\\server\\...) and devices aren't read");
}

#ifdef _WIN32

Result<std::wstring> wide(const std::string &text)
{
  const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.c_str(), -1, nullptr, 0);
  if (n <= 0) {
    return Status::error(StatusCode::InvalidArgument, "the path isn't valid UTF-8");
  }
  std::wstring out(size_t(n), L'\0');
  MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.c_str(), -1, out.data(), n);
  out.resize(size_t(n) - 1);
  return out;
}

string narrow(const std::wstring &text)
{
  const int n = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, nullptr, 0, nullptr, nullptr);
  std::string out(size_t(n > 0 ? n : 1), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, out.data(), n, nullptr, nullptr);
  return string(out.c_str());
}

/* "C:\..." or "C:/...": the only paths that don't depend on the working directory or its drive. */
bool isAbsolute(const std::string &p)
{
  return p.size() >= 3 && ((p[0] | 32) >= 'a' && (p[0] | 32) <= 'z') && p[1] == ':' && isSlash(p[2]);
}

/* A file's case doesn't tell it apart on Windows. */
string keyOf(const string &path)
{
  Result<std::wstring> w = wide(path.c_str());
  if (!w.ok()) {
    return path;
  }
  CharLowerBuffW(w->data(), DWORD(w->size()));
  return narrow(*w);
}

#else

bool isAbsolute(const std::string &p)
{
  return p.size() >= 1 && p[0] == '/';
}

string keyOf(const string &path)
{
  return path;
}

#endif

Status cantOpen(bool exists)
{
  return exists ? Status::error(StatusCode::Internal, "the file can't be opened; another program may hold it")
                : Status::error(StatusCode::NotFound, "there is no such file");
}

/* An open file: its stamp and its bytes come from the one handle, so they belong together. */
struct OpenFile {
#ifdef _WIN32
  HANDLE handle = INVALID_HANDLE_VALUE;
  ~OpenFile()
  {
    if (handle != INVALID_HANDLE_VALUE) {
      CloseHandle(handle);
    }
  }
#else
  FILE *handle = nullptr;
  ~OpenFile()
  {
    if (handle != nullptr) {
      fclose(handle);
    }
  }
#endif

  Status open(const string &path, uint64_t *size, uint64_t *time)
  {
#ifdef _WIN32
    /* With this prefix the path may be longer than 260 characters; it takes backslashes only, as fullPath gives. */
    Result<std::wstring> w = wide(std::string("\\\\?\\") + path.c_str());
    CDCC_TRY(w.status());
    handle = CreateFileW(w->c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
      const DWORD e = GetLastError();
      const DWORD attributes = GetFileAttributesW(w->c_str());
      if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return Status::error(StatusCode::InvalidArgument, "it is a folder, not a file");
      }
      return cantOpen(e != ERROR_FILE_NOT_FOUND && e != ERROR_PATH_NOT_FOUND && e != ERROR_INVALID_NAME);
    }
    BY_HANDLE_FILE_INFORMATION info;
    if (GetFileType(handle) != FILE_TYPE_DISK || !GetFileInformationByHandle(handle, &info)) {
      return Status::error(StatusCode::InvalidArgument, "it isn't an ordinary file");
    }
    *size = uint64_t(info.nFileSizeHigh) << 32 | info.nFileSizeLow;
    *time = uint64_t(info.ftLastWriteTime.dwHighDateTime) << 32 | info.ftLastWriteTime.dwLowDateTime;
#else
    struct stat st;
    if (stat(path.c_str(), &st) != 0) {
      return cantOpen(false);
    }
    if (!S_ISREG(st.st_mode)) {
      return Status::error(StatusCode::InvalidArgument, "it isn't an ordinary file");
    }
    handle = fopen(path.c_str(), "rb");
    if (handle == nullptr) {
      return cantOpen(true);
    }
    *size = uint64_t(st.st_size);
    *time = uint64_t(st.st_mtime);
#endif
    return Status();
  }

  Status readAll(uint64_t size, Vector<uint8_t> *out)
  {
    out->resize(size_t(size));
    size_t at = 0;
    while (at < size) {
      const size_t left = size_t(size) - at, chunk = left < (size_t(1) << 24) ? left : size_t(1) << 24;
#ifdef _WIN32
      DWORD got = 0;
      if (!ReadFile(handle, out->data() + at, DWORD(chunk), &got, nullptr)) {
        got = 0;
      }
#else
      const size_t got = fread(out->data() + at, 1, chunk, handle);
#endif
      if (got == 0) {
        return Status::error(StatusCode::Internal, "the file can't be read to its end");
      }
      at += size_t(got);
    }
    return Status();
  }
};

} // namespace

Result<string> fullPath(const char *path, const char *folder)
{
  std::string p = path;
  if (p.empty()) {
    return Status::error(StatusCode::InvalidArgument, "it has no path");
  }
  if (p.size() >= 2 && isSlash(p[0]) && isSlash(p[1])) {
    return refusedServer();
  }
  if (!isAbsolute(p)) {
    if (p.find(':') != std::string::npos || isSlash(p[0])) {
      return Status::error(StatusCode::InvalidArgument, "the path is neither complete, from its drive on, nor relative");
    }
    const std::string from = folder;
    if (from.empty()) {
      return Status::error(StatusCode::FailedPrecondition, "the path is relative, and no image folder was given");
    }
    if (from.size() >= 2 && isSlash(from[0]) && isSlash(from[1])) {
      return refusedServer();
    }
    if (!isAbsolute(from)) {
      return Status::error(StatusCode::InvalidArgument, "the image folder isn't a complete path");
    }
    p = from + "/" + p;
  }
#ifdef _WIN32
  Result<std::wstring> w = wide(p);
  CDCC_TRY(w.status());
  const DWORD n = GetFullPathNameW(w->c_str(), 0, nullptr, nullptr);
  std::wstring full(size_t(n), L'\0');
  const DWORD got = n == 0 ? 0 : GetFullPathNameW(w->c_str(), n, full.data(), nullptr);
  if (got == 0 || got >= n) {
    return Status::error(StatusCode::InvalidArgument, "the path can't be read");
  }
  full.resize(got);
  /* A name such as CON or NUL becomes a device's. */
  if (full.size() >= 2 && full[0] == L'\\' && full[1] == L'\\') {
    return refusedServer();
  }
  return narrow(full);
#else
  return string(p.c_str());
#endif
}

void ImageFiles::read(Entry &e, const string &path, const DecodeLimits &limits)
{
  OpenFile file;
  Stamp now;
  Status s = file.open(path, &now.size, &now.time);
  if (s.ok() && e.loaded != nullptr && now.size == e.stamp.size && now.time == e.stamp.time) {
    e.error = Status();
    return;
  }
  e.loaded.reset();
  e.stamp = now;
  if (s.ok() && now.size > kMaxFileBytes) {
    s = Status::error(StatusCode::OutOfRange, "the file is over 256 MiB");
  }
  Vector<uint8_t> bytes;
  if (s.ok()) {
    s = file.readAll(now.size, &bytes);
  }
  if (s.ok()) {
    filesRead_++;
    Result<DecodedImage> image = decodeImage(bytes.data(), bytes.size(), e.space, limits);
    s = image.status();
    if (s.ok()) {
      e.loaded = std::make_unique<LoadedImage>();
      e.loaded->generation = nextGeneration_++;
      e.loaded->image = std::move(image).value();
    }
  }
  e.error = s;
}

Result<const LoadedImage *> ImageFiles::load(const char *path, const char *folder, ColorSpace space,
                                             const DecodeLimits &limits)
{
  Result<string> full = fullPath(path, folder);
  CDCC_TRY(full.status());
  const string key = keyOf(*full);
  Entry *e = nullptr;
  for (std::unique_ptr<Entry> &have : entries_) {
    if (have->space == space && have->key == key) {
      e = have.get();
    }
  }
  if (e == nullptr) {
    entries_.append(std::make_unique<Entry>());
    e = entries_.last().get();
    e->key = key;
    e->space = space;
  }
  if (e->lookedAt != call_) {
    e->lookedAt = call_;
    read(*e, *full, limits);
  }
  if (!e->error.ok()) {
    return e->error;
  }
  return static_cast<const LoadedImage *>(e->loaded.get());
}

} // namespace forgedcc::render::images
