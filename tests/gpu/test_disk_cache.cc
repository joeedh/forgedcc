/* The results kept on disk (gpu/disk_cache.h, docs/plans/2026-12-23-renderer-startup.md), without a GPU:
 *
 *   forgedcc_disk_cache_tests files|damage|trim|threads|refused|programs
 *   forgedcc_disk_cache_tests fill <folder> <seed>   (what `threads` starts as other processes)
 *
 * Every case works in a folder of its own under the current one. */
#include "forgedcc/gpu/disk_cache.h"
#include "forgedcc/gpu/embedded_files.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/gpu/shader_compiler.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

FORGEDCC_EMBEDDED_FILES(cache_test_shaders)

using namespace forgedcc::gpu;
namespace fs = std::filesystem;

namespace {

int failures = 0;

void check(bool ok, const char *what, int line)
{
  if (!ok) {
    printf("FAILED (line %d): %s\n", line, what);
    failures++;
  }
}
#define CHECK(expr) check((expr), #expr, __LINE__)

using Bytes = std::vector<uint8_t>;

/* The value that belongs to a key in these tests, so that any reader can check what it got. */
Bytes valueOf(uint32_t key, size_t size)
{
  Bytes v(size);
  uint32_t s = key * 2654435761u + 1;
  for (uint8_t &b : v) {
    s = s * 1664525u + 1013904223u;
    b = uint8_t(s >> 24);
  }
  return v;
}

Bytes get(DiskCache &c, CacheKind kind, const void *key, size_t n)
{
  Bytes out(c.load(kind, key, n, nullptr, 0));
  if (!out.empty() && c.load(kind, key, n, out.data(), out.size()) != out.size()) {
    out.clear();
  }
  return out;
}

fs::path freshFolder(const char *name)
{
  std::error_code ec;
  fs::remove_all(name, ec);
  return fs::path(name);
}

Bytes readFile(const fs::path &p)
{
  std::ifstream f(p, std::ios::binary);
  return Bytes(std::istreambuf_iterator<char>(f), {});
}

void writeFile(const fs::path &p, const Bytes &b)
{
  std::ofstream f(p, std::ios::binary | std::ios::trunc);
  f.write(reinterpret_cast<const char *>(b.data()), std::streamsize(b.size()));
}

std::vector<fs::path> filesIn(const fs::path &folder)
{
  std::vector<fs::path> out;
  for (const fs::directory_entry &e : fs::directory_iterator(folder)) {
    out.push_back(e.path());
  }
  return out;
}

void testFiles()
{
  const fs::path folder = freshFolder("cache_files") / "made" / "\xc3\xa4 b";
  const std::string name = "cache_files/made/\xc3\xa4 b"; /* UTF-8 */
  const Bytes a = valueOf(1, 100000), b = valueOf(2, 3);
  {
    DiskCache c(name.c_str());
    CHECK(get(c, CacheKind::Program, "key", 3).empty());
    c.store(CacheKind::Program, "key", 3, a.data(), a.size());
    c.store(CacheKind::Dawn, "key", 3, b.data(), b.size());
    CHECK(get(c, CacheKind::Program, "key", 3) == a);
    CHECK(get(c, CacheKind::Dawn, "key", 3) == b);
    CHECK(get(c, CacheKind::Program, "ke", 2).empty());
    CHECK(c.stores() == 2);
    /* Too small a buffer gets the size and nothing else. */
    uint8_t small[2] = {7, 7};
    CHECK(c.load(CacheKind::Dawn, "key", 3, small, 2) == 3 && small[0] == 7 && small[1] == 7);
    /* Stored again: replaced. */
    c.store(CacheKind::Dawn, "key", 3, a.data(), a.size());
    CHECK(get(c, CacheKind::Dawn, "key", 3) == a);
    c.store(CacheKind::Dawn, "empty", 5, a.data(), 0);
    CHECK(get(c, CacheKind::Dawn, "empty", 5).empty());
  }
  DiskCache again(name.c_str());
  CHECK(get(again, CacheKind::Program, "key", 3) == a);
  int files = 0;
  for (const fs::directory_entry &e : fs::recursive_directory_iterator("cache_files")) {
    files += e.is_regular_file() ? 1 : 0;
  }
  CHECK(files == 2);
}

/* A file changed at any byte, cut at any length, or longer, is a miss; the next store mends it. */
void testDamage()
{
  const fs::path folder = freshFolder("cache_damage");
  DiskCache c("cache_damage");
  const Bytes v = valueOf(3, 40);
  c.store(CacheKind::Program, "key", 3, v.data(), v.size());
  const fs::path file = filesIn(folder).at(0);
  const Bytes good = readFile(file);
  for (size_t i = 0; i < good.size(); i++) {
    Bytes bad = good;
    bad[i] ^= 1;
    writeFile(file, bad);
    CHECK(get(c, CacheKind::Program, "key", 3).empty());
    writeFile(file, Bytes(good.begin(), good.begin() + std::ptrdiff_t(i)));
    CHECK(get(c, CacheKind::Program, "key", 3).empty());
  }
  Bytes longer = good;
  longer.push_back(0);
  writeFile(file, longer);
  CHECK(get(c, CacheKind::Program, "key", 3).empty());
  /* Another key's file under this name: whole, and still not this key's. */
  c.store(CacheKind::Program, "yek", 3, v.data(), v.size());
  for (const fs::path &p : filesIn(folder)) {
    if (p != file) {
      writeFile(file, readFile(p));
    }
  }
  CHECK(get(c, CacheKind::Program, "key", 3).empty());
  c.store(CacheKind::Program, "key", 3, v.data(), v.size());
  CHECK(get(c, CacheKind::Program, "key", 3) == v);
}

void testTrim()
{
  const fs::path folder = freshFolder("cache_trim");
  fs::create_directories(folder);
  const auto old = fs::file_time_type::clock::now() - std::chrono::hours(72);
  /* Not the cache's: never deleted, whatever their age and size. */
  writeFile(folder / "notes.txt", Bytes(50000));
  fs::last_write_time(folder / "notes.txt", old);
  /* Left by a killed process long ago, and being written now. */
  writeFile(folder / "a.1.0.fcache-tmp", Bytes(10));
  fs::last_write_time(folder / "a.1.0.fcache-tmp", old);
  writeFile(folder / "b.2.0.fcache-tmp", Bytes(10));
  DiskCacheLimits limits;
  limits.maxBytes = 100000;
  limits.keepBytes = 60000;
  limits.checkEvery = 20000;
  const auto put = [](DiskCache &c, uint32_t key) {
    const Bytes v = valueOf(key, 10000);
    c.store(CacheKind::Dawn, &key, sizeof(key), v.data(), v.size());
  };
  const auto has = [](DiskCache &c, uint32_t key) {
    return get(c, CacheKind::Dawn, &key, sizeof(key)) == valueOf(key, 10000);
  };
  {
    DiskCache c("cache_trim", limits);
    CHECK(!fs::exists(folder / "a.1.0.fcache-tmp"));
    CHECK(fs::exists(folder / "b.2.0.fcache-tmp"));
    for (uint32_t k = 0; k < 6; k++) {
      put(c, k);
    }
    for (const fs::path &p : filesIn(folder)) {
      if (p.extension() == ".fcache") {
        fs::last_write_time(p, old);
      }
    }
    CHECK(has(c, 2)); /* a load marks it as used */
    for (uint32_t k = 10; k < 200; k++) {
      put(c, k);
      uint64_t total = 0;
      for (const fs::path &p : filesIn(folder)) {
        total += p.extension() == ".fcache" ? fs::file_size(p) : 0;
      }
      CHECK(total <= limits.maxBytes + limits.checkEvery + 11000); /* also without opening it again */
      if (k == 16) {
        CHECK(has(c, 2) && !has(c, 0) && !has(c, 1));
      }
    }
    CHECK(has(c, 199));
    /* More than is ever kept: not stored. */
    const Bytes huge(70000, 1);
    c.store(CacheKind::Dawn, "huge", 4, huge.data(), huge.size());
    CHECK(get(c, CacheKind::Dawn, "huge", 4).empty());
  }
  CHECK(fs::file_size(folder / "notes.txt") == 50000);
}

/* Loads and stores 40 keys over and over: a load gives the right value or none. */
int fill(const char *folder, uint32_t seed)
{
  DiskCache c(folder);
  int wrong = 0;
  for (uint32_t i = 0; i < 400; i++) {
    seed = seed * 1664525u + 1013904223u;
    const uint32_t key = (seed >> 16) % 40;
    const Bytes want = valueOf(key, 500 + key * 700);
    if ((seed >> 8 & 3) == 0) {
      c.store(CacheKind::Dawn, &key, sizeof(key), want.data(), want.size());
    }
    else {
      const Bytes got = get(c, CacheKind::Dawn, &key, sizeof(key));
      wrong += !got.empty() && got != want ? 1 : 0;
    }
  }
  return wrong;
}

void testThreads(const char *program)
{
  const fs::path folder = freshFolder("cache_threads");
  std::vector<std::thread> threads;
  std::vector<int> wrong(6, -1);
  for (int i = 0; i < 6; i++) {
    threads.emplace_back([&, i]() {
      if (i < 3) {
        wrong[size_t(i)] = fill("cache_threads", uint32_t(i));
        return;
      }
      const std::string command =
          "\"\"" + std::string(program) + "\" fill cache_threads " + std::to_string(i) + "\""; /* cmd drops the outer quotes */
      wrong[size_t(i)] = system(command.c_str());
    });
  }
  for (std::thread &t : threads) {
    t.join();
  }
  for (int w : wrong) {
    CHECK(w == 0);
  }
  for (const fs::path &p : filesIn(folder)) {
    CHECK(p.extension() == ".fcache"); /* no temporary file is left */
  }
  DiskCache c("cache_threads");
  int found = 0;
  for (uint32_t key = 0; key < 40; key++) {
    found += get(c, CacheKind::Dawn, &key, sizeof(key)) == valueOf(key, 500 + key * 700) ? 1 : 0;
  }
  CHECK(found == 40);
}

/* A folder that can't be: a file has its name. A file that can't be written: it is read only. */
void testRefused()
{
  freshFolder("cache_refused");
  writeFile("cache_refused", Bytes(3));
  const Bytes v = valueOf(4, 10), w = valueOf(5, 10);
  {
    DiskCache c("cache_refused");
    c.store(CacheKind::Dawn, "key", 3, v.data(), v.size());
    CHECK(get(c, CacheKind::Dawn, "key", 3).empty() && c.stores() == 0);
  }
  CHECK(fs::file_size("cache_refused") == 3);
  const fs::path folder = freshFolder("cache_read_only");
  DiskCache c("cache_read_only");
  c.store(CacheKind::Dawn, "key", 3, v.data(), v.size());
  const fs::path file = filesIn(folder).at(0);
  fs::permissions(file, fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write,
                  fs::perm_options::remove);
  CHECK(get(c, CacheKind::Dawn, "key", 3) == v);
  c.store(CacheKind::Dawn, "key", 3, w.data(), w.size());
  const Bytes got = get(c, CacheKind::Dawn, "key", 3);
  CHECK(got == v || got == w);
  CHECK(filesIn(folder).size() == 1); /* no temporary file is left */
  fs::permissions(file, fs::perms::owner_write, fs::perm_options::add);

  /* A file that everyone may only read, last used three days ago: still found, and its time stays. */
  c.store(CacheKind::Dawn, "key", 3, v.data(), v.size());
  fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::hours(72));
  const auto used = fs::last_write_time(file);
  const std::string name = "\"" + file.string() + "\"";
  CHECK(system(("icacls " + name + " /deny *S-1-1-0:(WA,WD,AD) > NUL").c_str()) == 0);
  CHECK(get(c, CacheKind::Dawn, "key", 3) == v);
  CHECK(fs::last_write_time(file) == used);
  CHECK(system(("icacls " + name + " /reset > NUL").c_str()) == 0);
  CHECK(get(c, CacheKind::Dawn, "key", 3) == v);
  CHECK(fs::last_write_time(file) > used);
}

struct Compiled {
  bool ok = false;
  std::string wgsl, said; /* the warnings, or why it failed */
};

const char *const kImportsFile = R"(import warns;
[shader("compute")] [numthreads(1, 1, 1)] void main(uint3 at : SV_DispatchThreadID) { result[at.x] = rounded(2.5); }
)";
const char *const kLibrary = R"([[vk::binding(0, 0)]] RWStructuredBuffer<int> numbers;
int seven(float x) { int y = x; return y + 7; }
[shader("compute")] [numthreads(1, 1, 1)] void main(uint3 at : SV_DispatchThreadID) { numbers[at.x] = seven(at.x); }
)";
const char *const kImportsText = R"(import library;
[shader("compute")] [numthreads(1, 1, 1)] void main(uint3 at : SV_DispatchThreadID) { numbers[at.x] = seven(1.0); }
)";

/* Four programs in one session: a file with a warning, a text that imports that file, a text with a warning, and a
 * text that imports the text before it, which must fail. */
std::vector<Compiled> compileAll(DiskCache *cache, uint32_t *compiled)
{
  ShaderCompiler slang;
  CHECK(slang.init(cache).ok());
  CHECK(slang.newSession(litestl::util::Vector<const EmbeddedFiles *>{&forgedcc::embedded::cache_test_shaders}).ok());
  std::vector<Compiled> out;
  const auto add = [&](const coredcc::Result<CompiledProgram> &r, const litestl::util::string &said) {
    out.push_back({r.ok(), r.ok() ? r.value().wgsl.c_str() : "", r.ok() ? said.c_str() : r.status().message()});
  };
  {
    litestl::util::string said;
    const auto r = slang.compileModule("warns", {"warnsMain"}, &said);
    add(r, said);
  }
  const std::pair<const char *, const char *> texts[] = {
      {"imports_file", kImportsFile}, {"library", kLibrary}, {"imports_text", kImportsText}};
  for (const auto &[name, text] : texts) {
    litestl::util::string said;
    const auto r = slang.compileSource(name, text, {"main"}, &said);
    add(r, said);
  }
  *compiled = slang.compiled();
  return out;
}

/* A program and its warnings are the same without a cache, filling it and from it; and so is what can be imported. */
void testPrograms()
{
  CHECK(loadLibraries().ok());
  freshFolder("cache_programs");
  uint32_t compiled = 0;
  const std::vector<Compiled> without = compileAll(nullptr, &compiled);
  CHECK(compiled == 3);
  CHECK(without[0].ok && without[1].ok && without[2].ok && !without[3].ok);
  CHECK(without[0].said.find("warning") != std::string::npos);
  CHECK(without[2].said.find("warning") != std::string::npos);
  CHECK(without[3].said.find("library") != std::string::npos);
  for (int i = 0; i < 2; i++) {
    DiskCache cache("cache_programs");
    const std::vector<Compiled> got = compileAll(&cache, &compiled);
    CHECK(compiled == (i == 0 ? 3u : 0u));
    for (size_t k = 0; k < got.size(); k++) {
      const bool same = got[k].ok == without[k].ok && got[k].wgsl == without[k].wgsl && got[k].said == without[k].said;
      if (!same) {
        printf("program %d, %s: %s\n  without a cache: %s\n", int(k), i == 0 ? "filling" : "full", got[k].said.c_str(),
               without[k].said.c_str());
      }
      CHECK(same);
    }
  }
  /* The file from the cache, then a new text that imports it: Slang reads the file for it. */
  DiskCache cache("cache_programs");
  ShaderCompiler slang;
  CHECK(slang.init(&cache).ok());
  CHECK(slang.newSession(litestl::util::Vector<const EmbeddedFiles *>{&forgedcc::embedded::cache_test_shaders}).ok());
  CHECK(slang.compileModule("warns", {"warnsMain"}).ok() && slang.fromCache() == 1);
  const std::string changed = std::string(kImportsFile) + "// changed\n";
  CHECK(slang.compileSource("changed", changed.c_str(), {"main"}).ok() && slang.compiled() == 1);
}

} // namespace

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  const std::string which = argc > 1 ? argv[1] : "";
  if (which == "fill" && argc > 3) {
    return fill(argv[2], uint32_t(atoi(argv[3]))) == 0 ? 0 : 1;
  }
  if (which == "files") {
    testFiles();
  }
  else if (which == "damage") {
    testDamage();
  }
  else if (which == "trim") {
    testTrim();
  }
  else if (which == "threads") {
    testThreads(argv[0]);
  }
  else if (which == "refused") {
    testRefused();
  }
  else if (which == "programs") {
    testPrograms();
  }
  else {
    printf("usage: forgedcc_disk_cache_tests files|damage|trim|threads|refused|programs\n");
    return 1;
  }
  printf(failures ? "%d failed\n" : "passed\n", failures);
  return failures ? 1 : 0;
}
