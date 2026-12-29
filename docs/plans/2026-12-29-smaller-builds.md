# Smaller RelWithDebInfo builds

The owner asked for half the size (2026-12-28), with MSVC too. This was prototyped before it was written down, and then
pressure-tested; "Pressure test" has the result.

## What takes the space

`build/native-clang`, RelWithDebInfo only, at `3dc7330`: 22,539 MB.

| Files | MB |
|---|---|
| `.pdb` | 15,173 |
| `.obj` | 3,847 |
| `.exe` | 1,967 |
| `.dll` | 943 |
| `.lib` | 556 |

- Each static test has the debug info of all its libraries in its own PDB:
  - about 66 of UberTopo's `dcc/` tests, 95 to 126 MB each;
  - 25 of forgedcc's tests that link `forgedcc_host`, about 150 MB each.
- 12 folders have a copy of the GPU's DLLs, 74 MB each.
- UberTopo's other tests and coredcc's already link a shared library (`ubertopo_tests_shared`, `coredcc_shared`).

## Changes

- **UberTopo's `dcc/` tests and benchmarks link `ubertopo_dcc_tests_shared`,** a DLL of the objects of UberTopo, coredcc
  and litestl. `source/ubertopo/tests/test_dll.cmake` has the functions, which a host can use for its own tests.
- **forgedcc's tests that link `forgedcc_host` link `forgedcc_tests_shared`** (`cmake/ForgedccTestShared.cmake`,
  `forgedcc_link_host`). `FORGEDCC_TESTS_SHARED=OFF` links them statically again.
- **All of forgedcc's test programs are in `build/<preset>/tests/<config>`,** with one copy of the GPU's DLLs. The loader
  looks for those beside the module that has its code, which is now the test DLL, so the two must share a folder.
- **`/Zc:inline` for `cl`,** which otherwise writes every inline function that a file includes to its object. 14 objects
  were 51.1 MB without it and 32.6 MB with it. clang-cl doesn't write them.
- **`/OPT:REF /OPT:NOICF` in RelWithDebInfo.** `/debug` turns the removal of unused functions off.
  - Measured on `test_dcc_make`: PDB 95.6 to 76.4 MB. `/OPT:SAFEICF` added almost nothing, so it isn't used.

## Result

RelWithDebInfo, all targets, 2026-12-29:

| | Before | After |
|---|---|---|
| clang-cl | 22,539 MB | 9,841 MB (44%) |
| MSVC | not measured; about 29 GB by estimate | 12,152 MB |

- The estimate for MSVC: one static test (`forgedcc_extract_tests`) has a PDB of 121 MB, and 6.3 MB on the DLL. There were
  about 95 such programs, and objects and libraries were 10,757 MB before `/Zc:inline` and are 6,608 MB now.
- Tests run on clang-cl: UberTopo's `dcc/` tests that aren't `long`, 194 of forgedcc's on WARP, the three symbol scans, and
  `test_dcc_guard` in Debug. All passed. On MSVC: 30 chosen tests, with the scans. All passed.
- `forgedcc_procedural` fails, in `site.test.ts`. It fails in the same way on master (`3dc7330`) in CI.

## Exports

A DLL can export 65,535 symbols. CMake's `WINDOWS_EXPORT_ALL_SYMBOLS` would export:

| Libraries | clang-cl | MSVC |
|---|---|---|
| UberTopo and coredcc | 23,111 | 93,433 |
| forgedcc | 27,760 | 108,703 |

- So MSVC can't use it. `tools/test_dll_exports.mjs` (UberTopo) writes the `.def` file from the object files.
- It leaves out symbols whose COMDAT may be taken from any object: inline functions and template instances. A test compiles
  its own copy of those.
- Explicit instantiations (`template class Builder<double>;`) are such COMDATs too, and tests need them. They are found by
  a guess: a template instance of our namespaces, not a member of a container, that only one object defines.
  - A wrong guess is an unresolved symbol when the test links. It can't be a wrong result.
- What the DLLs export:

| DLL | clang-cl | MSVC |
|---|---|---|
| `ubertopo_dcc_tests_shared` | 8,441 | 20,678 |
| `forgedcc_tests_shared` | 12,941 | 29,925 |

## What can go wrong

- **A header's static exists once in the DLL and once in the test.** The symbol scan (`tools/scan_shared_symbols.mjs`) runs
  on both new DLLs, as the tests `check_dcc_shared_symbols` and `forgedcc_check_shared_symbols`.
  - New in its allowlist: the interface cells of coredcc's `iface.h`, which refer to one descriptor per process.
- **A second allocator in the test.** `check_shared_imports.cmake` checks each test after its link.

## Not changed

- `forgedcc_gather_copies_tests` and `forgedcc_gathered_copies_times` stay static: `forgedcc_gather_worlds`, which they
  also link, brings `forgedcc_gather` with it. The first one's PDB is 9 MB.

## Pressure test

By a fresh agent, 2026-12-29, on the plan and the prototype, without a build.

- **Broke, and fixed:**
  - The allowlist didn't have the names that MSVC gives to guards in lambdas.
  - `FORGEDCC_GPU=OFF` didn't configure: without the GPU, `forgedcc_host` doesn't link `forgedcc_extract` and
    `forgedcc_gather`, so the DLL now names them.
  - The plan said that about 5,000 symbols are exported. The table above has the real numbers.
  - An object with more than 32,767 sections would have lost exports.
- **Survived:** the exporter's reading of COFF (compared with `llvm-nm`), the guess about explicit instantiations, one copy
  of statics (clang-cl), rebuilding the `.def` file, parallel builds, UberTopo alone and on Linux, and CI, which doesn't
  name the old folders.
