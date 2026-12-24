#include "forgedcc/gpu/disk_cache.h"

#include "forgedcc/gpu/embedded_files.h"

#include "litestl/util/alloc.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstring>

FORGEDCC_EMBEDDED_FILES(gpu_pins)

namespace forgedcc::gpu {

using litestl::hash::Hash128;
using litestl::hash::SipHash128;

namespace {

/* A file: this, the key, the value. The hash is of the header with a zero hash, the key and the value. */
struct Header {
  char magic[8];
  uint32_t kind;
  uint32_t reserved;
  uint64_t keySize;
  uint64_t valueSize;
  Hash128 hash;
};
static_assert(sizeof(Header) == 48);

/* The digit is the format's version. */
constexpr char kMagic[8] = {'f', 'c', 'c', 'a', 'c', 'h', 'e', '1'};
/* Only files with these endings are ever deleted: the folder may be one with other things in it. */
constexpr wchar_t kEnding[] = L".fcache";
constexpr wchar_t kTemporaryEnding[] = L".fcache-tmp";
constexpr uint64_t kDay = 24ull * 3600 * 10'000'000; /* FILETIME's 100 ns */

struct File {
  HANDLE h = INVALID_HANDLE_VALUE;
  explicit File(HANDLE handle) : h(handle) {}
  ~File()
  {
    if (h != INVALID_HANDLE_VALUE) {
      CloseHandle(h);
    }
  }
  File(const File &) = delete;
  File &operator=(const File &) = delete;
};

HANDLE openExisting(const std::wstring &path, DWORD access)
{
  return CreateFileW(path.c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                     OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
}

Hash128 hashFile(Header header, const void *key, const void *value)
{
  header.hash = Hash128();
  SipHash128 h;
  h.put(&header, sizeof(header));
  h.put(key, size_t(header.keySize));
  h.put(value, size_t(header.valueSize));
  return h.finish();
}

uint64_t ticks(const FILETIME &t)
{
  return uint64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime;
}

uint64_t now()
{
  FILETIME t;
  GetSystemTimeAsFileTime(&t);
  return ticks(t);
}

bool endsWith(const std::wstring &s, const wchar_t *ending)
{
  const size_t n = wcslen(ending);
  return s.size() >= n && s.compare(s.size() - n, n, ending) == 0;
}

std::wstring toWide(const char *utf8)
{
  const int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
  std::wstring w(n > 0 ? size_t(n) : 1, L'\0');
  if (n > 0) {
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w.data(), n);
  }
  w.pop_back(); /* the zero */
  return w;
}

std::wstring environmentVariable(const wchar_t *name)
{
  const DWORD n = GetEnvironmentVariableW(name, nullptr, 0);
  std::wstring value(n, L'\0');
  const DWORD got = n > 0 ? GetEnvironmentVariableW(name, value.data(), n) : 0;
  value.resize(got < n ? got : 0);
  return value;
}

/* The folder and those above it. The cache works without: every load misses and every store is dropped. */
void makeFolders(const std::wstring &folder)
{
  for (size_t i = 1; i <= folder.size(); i++) {
    if (i == folder.size() || folder[i] == L'\\' || folder[i] == L'/') {
      CreateDirectoryW(folder.substr(0, i).c_str(), nullptr);
    }
  }
}

/* The whole of a file that holds @p key's value: the value's place in @p file, or null. */
const uint8_t *readValue(HANDLE h, CacheKind kind, const void *key, size_t keySize, std::vector<uint8_t> *file,
                         size_t *size)
{
  LARGE_INTEGER length;
  if (!GetFileSizeEx(h, &length) || uint64_t(length.QuadPart) < sizeof(Header) + keySize ||
      length.QuadPart > 0x7fffffff) {
    return nullptr;
  }
  file->resize(size_t(length.QuadPart));
  DWORD got = 0;
  if (!ReadFile(h, file->data(), DWORD(file->size()), &got, nullptr) || got != file->size()) {
    return nullptr;
  }
  Header header;
  memcpy(&header, file->data(), sizeof(header));
  const uint8_t *k = file->data() + sizeof(Header);
  if (memcmp(header.magic, kMagic, sizeof(kMagic)) != 0 || header.kind != uint32_t(kind) ||
      header.keySize != keySize || header.valueSize != file->size() - sizeof(Header) - keySize ||
      memcmp(k, key, keySize) != 0 || !(hashFile(header, k, k + keySize) == header.hash)) {
    return nullptr;
  }
  *size = size_t(header.valueSize);
  return k + keySize;
}

} // namespace

DiskCache::DiskCache(const char *folder, const DiskCacheLimits &limits) : folder_(toWide(folder)), limits_(limits)
{
  makeFolders(folder_);
  trim();
}

std::wstring DiskCache::pathOf(CacheKind kind, const void *key, size_t keySize) const
{
  SipHash128 h;
  const uint32_t k = uint32_t(kind);
  h.put(&k, sizeof(k));
  h.put(key, keySize);
  return folder_ + L"\\" + toWide(h.finish().hex().c_str()) + kEnding;
}

size_t DiskCache::load(CacheKind kind, const void *key, size_t keySize, void *out, size_t capacity)
{
  const std::wstring path = pathOf(kind, key, keySize);
  File f(openExisting(path, GENERIC_READ));
  if (f.h == INVALID_HANDLE_VALUE) {
    return 0;
  }
  std::vector<uint8_t> file;
  size_t size = 0;
  const uint8_t *value = readValue(f.h, kind, key, keySize, &file, &size);
  if (value == nullptr) {
    return 0;
  }
  if (out != nullptr && capacity >= size) {
    memcpy(out, value, size);
  }
  /* The write time says when a file was last used, to a day. A file that may only be read keeps its time. */
  FILETIME written;
  if (GetFileTime(f.h, nullptr, nullptr, &written) && now() > ticks(written) + kDay) {
    File touched(openExisting(path, FILE_WRITE_ATTRIBUTES));
    if (touched.h != INVALID_HANDLE_VALUE) {
      FILETIME t;
      GetSystemTimeAsFileTime(&t);
      SetFileTime(touched.h, nullptr, nullptr, &t);
    }
  }
  return size;
}

bool DiskCache::load(CacheKind kind, const litestl::io::ByteWriter &key, std::vector<uint8_t> *out)
{
  /* Another process may replace the file in between, by one of another size: a miss then. */
  const size_t size = load(kind, key.data(), key.size(), nullptr, 0);
  if (size == 0) {
    return false;
  }
  out->resize(size);
  return load(kind, key.data(), key.size(), out->data(), size) == size;
}

void DiskCache::store(CacheKind kind, const void *key, size_t keySize, const void *value, size_t size)
{
  const uint64_t total = sizeof(Header) + uint64_t(keySize) + size;
  if (size == 0 || total > limits_.keepBytes || total > 0x7fffffff) {
    return;
  }
  Header header = {};
  memcpy(header.magic, kMagic, sizeof(kMagic));
  header.kind = uint32_t(kind);
  header.keySize = keySize;
  header.valueSize = size;
  header.hash = hashFile(header, key, value);

  const std::wstring path = pathOf(kind, key, keySize);
  const std::wstring temporary = path.substr(0, path.size() - wcslen(kEnding)) + L"." +
                                 std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(temporaries_++) +
                                 kTemporaryEnding;
  bool written = false;
  {
    File f(CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (f.h == INVALID_HANDLE_VALUE) {
      return;
    }
    const auto put = [&](const void *p, size_t n) {
      DWORD done = 0;
      return WriteFile(f.h, p, DWORD(n), &done, nullptr) && done == n;
    };
    written = put(&header, sizeof(header)) && put(key, keySize) && put(value, size);
  }
  /* The rename fails while another process reads the old file, which then stays. */
  if (!written || !MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
    DeleteFileW(temporary.c_str());
    return;
  }
  stores_++;
  const uint64_t before = storedBytes_.fetch_add(total);
  if (before / limits_.checkEvery != (before + total) / limits_.checkEvery) {
    trim();
  }
}

void DiskCache::trim()
{
  std::unique_lock<std::mutex> lock(trimming_, std::try_to_lock);
  if (!lock.owns_lock()) {
    return; /* another thread is at it */
  }
  struct Kept {
    std::wstring name;
    uint64_t size, used;
  };
  std::vector<Kept> kept;
  uint64_t total = 0;
  const uint64_t time = now();
  WIN32_FIND_DATAW d;
  const HANDLE find = FindFirstFileW((folder_ + L"\\*").c_str(), &d);
  if (find == INVALID_HANDLE_VALUE) {
    return;
  }
  do {
    const std::wstring name = d.cFileName;
    const uint64_t used = ticks(d.ftLastWriteTime);
    if ((d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
      continue;
    }
    if (endsWith(name, kTemporaryEnding) && time > used + kDay) {
      DeleteFileW((folder_ + L"\\" + name).c_str()); /* a killed process left it */
    }
    if (endsWith(name, kEnding)) {
      kept.push_back({name, uint64_t(d.nFileSizeHigh) << 32 | d.nFileSizeLow, used});
      total += kept.back().size;
    }
  } while (FindNextFileW(find, &d));
  FindClose(find);
  if (total <= limits_.maxBytes) {
    return;
  }
  std::sort(kept.begin(), kept.end(), [](const Kept &a, const Kept &b) { return a.used < b.used; });
  for (const Kept &k : kept) {
    if (total <= limits_.keepBytes) {
      break;
    }
    if (DeleteFileW((folder_ + L"\\" + k.name).c_str())) {
      total -= k.size;
    }
  }
}

DiskCache *processDiskCache()
{
  static DiskCache *const cache = []() -> DiskCache * {
    std::wstring folder = environmentVariable(L"FORGEDCC_RENDER_CACHE");
    if (folder == L"off") {
      return nullptr;
    }
    if (folder.empty()) {
      folder = environmentVariable(L"LOCALAPPDATA");
      if (folder.empty()) {
        return nullptr;
      }
      folder += L"\\forgedcc\\render-cache";
    }
    std::vector<char> utf8(folder.size() * 4 + 1);
    WideCharToMultiByte(CP_UTF8, 0, folder.c_str(), -1, utf8.data(), int(utf8.size()), nullptr, nullptr);
    litestl::alloc::PermanentGuard guard;
    return litestl::alloc::New<DiskCache>("forgedcc render cache on disk", utf8.data());
  }();
  return cache;
}

Hash128 hashOf(const EmbeddedFiles &files)
{
  SipHash128 h;
  for (int i = 0; i < files.count; i++) {
    const uint64_t sizes[2] = {strlen(files.files[i].name), files.files[i].size};
    h.put(sizes, sizeof(sizes));
    h.put(files.files[i].name, size_t(sizes[0]));
    h.put(files.files[i].data, files.files[i].size);
  }
  return h.finish();
}

const Hash128 &gpuPinsHash()
{
  static const Hash128 hash = hashOf(embedded::gpu_pins);
  return hash;
}

} // namespace forgedcc::gpu
