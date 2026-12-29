# Profiling the build

How to see where compile time goes, what it showed on 2026-12-28, and the traps.

## Method
- A separate tree, so the shared cache and the normal builds are left alone:
  `tools\devshell.cmd cmake --preset native-clang -B build/profile -DFORGEDCC_SCCACHE=OFF "-DCMAKE_CXX_FLAGS=-ftime-trace -ftime-trace-granularity=2000" "-DCMAKE_C_FLAGS=-ftime-trace"`
  - The cache is off because a cache hit compiles nothing and writes no trace.
  - Build `forgedcc.node` (763 steps) rather than everything: the tests are about 900 more executables.
- clang-cl writes `<file>.cc.json` next to each `.obj`. Open one in Perfetto (ui.perfetto.dev) or `chrome://tracing`.
- To total many files, read the JSON:
  - `Total Frontend`, `Total Backend`, `Total Source` (headers), `Total InstantiateFunction` and `Total InstantiateClass` are events of their own.
  - Each header is a pair of async events (`cat: "Source"`, phase `b` and `e`, all with id 0). Sort by `ts` and pair them with a stack. A header's own cost is its time less its children's.
  - A template's own cost is its `InstantiateClass` or `InstantiateFunction` time less the instantiations nested inside it.
  - `ninja -t commands <obj>` gives one file's command line.

## Traps
- **Other builds on the machine inflate every time, several times over.** The first profile had the scene library at 17 s a file; alone it is about 4 s. Whole-build totals from two runs can't be compared.
- **To compare a change, alternate and take the minimum.** Delete the same 16 or so `.obj` files in both trees, rebuild them with `ninja -C <tree> -f build-RelWithDebInfo.ninja -j 2 <objs>`, and swap the order each round; take each file's minimum of two runs.
- **Both trees compile the same `extern/` sources.** To compare two versions of a header, check out the old commit for the baseline tree's run, then the new one for the other.
- Per-target totals from one full build are not a comparison either: a target built while the machine was busy looks slower.

## What it showed (the shape; the absolute numbers were inflated)
- Headers (`Total Source`) were about half of compile time, the backend about a third.
- `litestl/util/string.h` included `<regex>` and `<format>`, so 56 of the 60 files in coredcc's scene library paid for both, in the frontend and in the code they generate. Fixed in litestl#57: the scene files 39 s to 21 s, other files 20 s to 13 s (16 files, alternating).
- `Link2` schema instantiations (UberTopo's `topo`) looked large (about 190 s) only because nested instantiations were counted twice. Without that: about 48 s over 136 files, 1.6%.

## Open
- `Eigen/Core` comes in through `litestl/math/matrix.h` (about 1 s a file where it is included; 9% of the scene library's time after the fix above). `Matrix` multiplies and inverts through Eigen types, so replacing that touches numerics, which UberTopo's floating-point rules fix.
- `coredcc/base/status.h` and `runtime.h` are in nearly every file (about 0.6 s a file inclusive).
- `litestl::util::Map` is the largest template family by own time, and flat: thousands of small instantiations.

## Tried and not adopted: precompiled headers
- One PCH for each of litestl, UberTopo and coredcc (standard headers, litestl's string, vector and alloc, coredcc's `status.h` and `runtime.h`), shared inside a repository with `REUSE_FROM`.
- About 3% on 16 files (31.4 s to 30.4 s, one job at a time). What stays slow is the project's own headers, template instantiation and the backend.
- It needed: `-Wno-clang-cl-pch` (targets that define extra macros, such as mikktspace's, fail under `/WX`), `_CRT_RAND_S` in the header (`runtime.cc`), and a rename in coredcc's `layout/draft.cc` (its file-local `Id` clashed with `coredcc::Id`).
