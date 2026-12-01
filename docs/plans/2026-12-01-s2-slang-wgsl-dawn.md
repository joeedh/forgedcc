# S2: Slang to WGSL through Dawn

- Status: draft 1, not yet pressure-tested.
- Date: 2026-12-01.
- Strategy: coredcc `docs/plans/2026-12-01-dcc-host-integration-strategy.md`, §9 (Slang), §8 (renderer), §14 (spike S2).
  S3's findings 4 and 5 (the FP rule, and how third-party code comes into the image) apply.

## The question
Does Slang produce WGSL that Dawn accepts, for a PBR shader and for a generated network module? How long does a
compile take? And, from S3: how do Dawn and Slang come into the one image?

What S2 decides: whether the renderer's shaders are Slang from the first day (strategy §16, open item 2, recommended
yes if S2 passes), or WGSL written to be portable.

## What exists (checked 2026-12-01)

### Dawn's nightly release (`google/dawn`, tag `v20261130.202036`, revision `0f88ff9`)
- Windows assets: `...-windows-latest-Release.tar.gz` (109 MB, sha256 `f4faf306...307c`) and `-Debug.tar.gz` (299 MB,
  sha256 `58384e08...01ab`). GitHub publishes each asset's sha256.
- The release notes say the nightly binaries are "best-effort", "not signed or guaranteed by Google or the Dawn team".
- **The library is static:** `lib/webgpu_dawn.lib`, 586 MB, with `include/webgpu/webgpu.h`, `webgpu_cpp.h`, a CMake
  package (`lib/cmake/Dawn`), and `bin/tint.exe`. There is no DLL.
- Built by MSVC: its objects carry `/FAILIFMISMATCH:RuntimeLibrary=MD_DynamicRelease` and `_ITERATOR_DEBUG_LEVEL=0`.
  So the Release package can link only into forgedcc's RelWithDebInfo configuration; Debug (`/MDd`) needs the Debug
  package.
- forgedcc links with `lld-link` (clang-cl preset). Whether lld-link takes this library (it would refuse
  link-time-code-generation objects from MSVC) is not checked.
- Headless rendering on Windows: D3D12's WARP, the software rasterizer every Windows has, GitHub's runners included.
  Dawn picks it with `forceFallbackAdapter`.

### Slang (`shader-slang/slang`, tag `v2026.23`)
- `slang-2026.23-windows-x86_64.zip` (64 MB, sha256 `9fce5e31...c8b2`).
- DLLs: `slang.dll` (160 KB, the API), `slang-compiler.dll` (27 MB), `slang-glslang.dll` (6 MB),
  `slang-glsl-module.dll`, `slang-rt.dll`, `slang-llvm.dll` (84 MB, for CPU targets), `gfx.dll`.
  Import libraries `slang.lib`, `slang-compiler.lib`. Headers `slang.h`, `slang-com-ptr.h`.
- The standard modules ship as files beside the DLLs (`bin/slang-standard-module-2026.23/`).
- From the strategy (§2, Slang's documentation): modules and reflection are stable; the WGSL target has no geometry,
  tessellation or mesh shaders and no ray tracing, and is tested against Tint (Dawn's compiler) only.

### On this machine, not used
- `C:\dev\slang` (Slang 2026.14.1 unpacked, and the 2026.23 tarballs) and `C:\dev\tint` (a Dawn build with a
  `webgpu_dawn.dll`, from Dawn `9aa45f9` of 2026-05-24, and Mesa's lavapipe). They are the owner's.
- S2 pins its own downloads so that CI gets the same bits.

## Design

### Getting the binaries
- `tools/gpu-deps.json`: for Dawn the tag, the asset names (Release, Debug) and their sha256; for Slang the tag, the
  asset and its sha256.
- `tools/install-gpu-deps.mjs [--debug]`:
  - downloads from the GitHub release URLs;
  - checks the sha256;
  - unpacks into a new temporary directory, then renames it into `build/deps/dawn-<rev>-<config>` and
    `build/deps/slang-<version>`;
  - the main checkout's `build/deps` for a worktree, as `install-node-api.mjs` does.
  - `--debug` adds Dawn's Debug package (299 MB); without it, Debug builds leave out what needs Dawn.
- Nothing is executed from a package during install.

### CMake
- `FORGEDCC_GPU` (default ON): the GPU targets. Configuring fails with the install command if the packages are
  missing.
- `cmake/ForgedccGpu.cmake` makes imported targets:
  - `forgedcc::dawn`: STATIC IMPORTED, `IMPORTED_LOCATION_RELWITHDEBINFO` the Release package's
    `webgpu_dawn.lib`, `IMPORTED_LOCATION_DEBUG` the Debug package's when it is installed. Include directory
    marked `SYSTEM`. Not the package's own `DawnConfig.cmake`, which knows one configuration.
  - `forgedcc::slang`: SHARED IMPORTED (`slang.lib` / `slang.dll`), include directory `SYSTEM`, and a list of the
    DLLs and standard-module directory to copy beside each target that needs them.
- Third-party code is prebuilt, so forgedcc's global flags (no exceptions, FP options) don't reach it. Only
  forgedcc's own TUs that include `webgpu.h` or `slang.h` get them, which checks that the headers compile with
  `/GR- /EHs-c- _HAS_EXCEPTIONS=0` under `/W4 /WX`.

### The shaders (`spikes/s2/shaders/`)
On the stable features only (strategy §9): modules, `import`, structs, functions, reflection. No interfaces or
generics, no link-time specialization, no autodiff.
- `brdf.slang`: GGX `D`, height-correlated Smith `V`, Schlick `F`, Lambert diffuse. Plain functions of their inputs.
- `pbr.slang`: metallic-roughness shading with one sun and one point light, one shadowed sun (a depth texture and a
  comparison sampler), image-based lighting (a prefiltered cube map, a BRDF lookup texture), and a tone map.
- `pbr_main.slang`: vertex and fragment entry points over `pbr`, with the camera, object, material and lights as
  parameter blocks.
- `nodes.slang`: a small node library: a material output, a mix, a math node, a texture sample, a color ramp of
  fixed size.
- **A generated network:** a C++ generator (spike code, standing in for C4's compiler) writes `net_<hash>.slang`,
  which `import`s `nodes` and calls them in an order given by a small graph. Several graphs, so the timing has more
  than one edit.
- `brdf_eval.slang`: a compute entry point that evaluates `brdf.slang`'s functions at N given inputs into a storage
  buffer.

### The probe (`spikes/s2/`, executable `s2_probe`, forgedcc's flags, errors as coredcc `Status`)
1. **Slang to WGSL** through Slang's API (not `slangc`), target WGSL: every module above, keeping the WGSL text.
   Reflection: each entry point's parameters, with group and binding, compared with the `@group`/`@binding` in the
   WGSL text.
2. **Dawn:** an instance, the WARP adapter (`forceFallbackAdapter`, D3D12), a device.
   - Each WGSL into `CreateShaderModule`; `GetCompilationInfo` must have no errors, and warnings are recorded.
   - Then the compute and render pipelines, with bind group layouts made from Slang's reflection, not written by
     hand.
3. **Numbers:** `brdf_eval` on 1,024 random inputs (roughness 0.02 to 1, angles across the hemisphere), read back,
   compared with a C++ double-precision implementation of the same formulas. Pass: relative error under 1e-4, or
   absolute under 1e-6 near zero.
4. **A picture:** a sphere (a ray-sphere test in the fragment shader, so no mesh is needed) rendered offscreen at
   256×256 into `RGBA16Float`, read back.
   - Pass: the center pixel and four others equal the shading evaluated in C++ at the same points, to 1e-3.
   - The image is written as a `.pfm` beside the report, to look at.
5. **Timing,** each the median of 10 runs plus the first:
   - Slang: creating the global session (cold); compiling `pbr_main` the first time; compiling a generated network
     whose `nodes` module is already loaded (warm), which is the edit-a-network case;
   - Dawn on WARP: `CreateShaderModule` and pipeline creation for the PBR and network shaders;
   - the same on the machine's hardware adapter where there is one (locally only; CI has none).
6. **A report,** `build/s2/report.txt`: what compiled, warnings, the numeric and image checks, the times, and the
   sizes of the binaries.

### Into the image
- `forgedcc.node` links `forgedcc::dawn` and `forgedcc::slang` (RelWithDebInfo; Debug when Dawn's Debug package is
  installed).
- A facade `forgedcc::gpuProbe()` runs steps 1, 2 and 3 of the probe and returns its report as text.
- The smoke test calls it in plain Node: Dawn makes a WARP device in a Node process, and Slang's DLLs are found beside
  `forgedcc.node`. (Node loads an addon with `LOAD_WITH_ALTERED_SEARCH_PATH`, so its folder is searched for its DLLs.
  To check.)
- Recorded: `forgedcc.node`'s size with Dawn linked in, link time and the linker's peak memory, and the size of
  Slang's DLLs.

### Tests and CI
- ctests (label `gpu`): `s2_wgsl` (step 1), `s2_dawn` (steps 2 to 4), `s2_timing` (step 5, reports, fails only on an
  error). `forgedcc_smoke` gains the `gpuProbe` case.
- CI: `install-gpu-deps.mjs` in each job, its downloads cached by `actions/cache` keyed on `gpu-deps.json`. The
  Debug job installs Dawn's Debug package too. WARP is on GitHub's Windows runners.

### Not in S2
- The backend interface, the renderer and the page backend: C2, after S4.
- Whether the same WGSL works on the page's WebGPU (NW.js's Chromium). It stays on the strategy's "still
  unverified" list. A check through headless NW.js is optional step 8 below.
- Slang's autodiff (strategy §9: nothing depends on it yet).

## Steps
1. `tools/gpu-deps.json`, `tools/install-gpu-deps.mjs`.
2. `cmake/ForgedccGpu.cmake` and a minimal `s2_probe`: a WARP device and a trivial WGSL module; Slang compiling a
   trivial module to WGSL. This settles whether lld-link takes Dawn's library, and the link cost.
3. The shaders and the network generator; step 1 of the probe.
4. Steps 2 to 4 of the probe.
5. Timing, locally on WARP and on hardware.
6. Into the image: `forgedcc.node`, `gpuProbe`, the smoke test.
7. CI, with the downloads cached.
8. Optional: the WGSL in headless NW.js's WebGPU, `createShaderModule` and `getCompilationInfo`.
9. The report: an "Outcome" section here, the verdict on §9, and what changes in the strategy, to forge-planner.

## Exit criteria
- Every shader compiles to WGSL with Slang 2026.23, and Dawn accepts every module and pipeline with no errors.
- The numeric check and the image check pass.
- Bind group layouts made from Slang's reflection work, with none written by hand.
- `forgedcc.node` with Dawn and Slang loads in plain Node and makes a WARP device.
- The times are recorded. **The owner judges them;** the plan proposes these limits for "Slang from the first day":
  - a warm compile of a generated network under 200 ms on this machine;
  - a cold session under 2 s.

## Risks
- **lld-link and MSVC's library:** if it holds `/GL` objects, lld-link can't link it. The fallbacks are link.exe for
  targets with Dawn, or building Dawn ourselves as a shared library (a long build).
- **Size and memory:** a 586 MB static library in every link of `forgedcc.node`, on a machine where several
  repositories build at once.
- **Unsigned nightlies:** pinned by hash, but trusted on GitHub's word. Building from source is the alternative.
- **Exceptions in Dawn's objects:** Dawn may be built with `_HAS_EXCEPTIONS=1`. MSVC's STL records no mismatch check
  for it, so a mismatch would show only as odd behavior across the boundary. The API is C (`webgpu.h`), so no STL type
  crosses it.
- **Slang's WGSL:** tested against Tint only, which is what Dawn uses; generated code may need features Dawn must
  enable.
- **WARP times say little about hardware.** The local hardware run is the one that informs the limits.

## Pressure test
Not yet run.
