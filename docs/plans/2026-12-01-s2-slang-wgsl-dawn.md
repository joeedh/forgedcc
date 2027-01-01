# S2: Slang to WGSL through Dawn

- Status: done, 2026-12-01 (see "Outcome" at the end); step 8 (NW.js) not done. The owner accepted the times (2026-12-01).
- Date: 2026-12-01.
- Strategy: coredcc `docs/plans/2026-12-01-dcc-host-integration-strategy.md`, §9 (Slang), §8 (renderer), §14 (spike S2).
  S3's findings 4 and 5 (the FP rule, and how third-party code comes into the image) apply. S4's recommendation
  (webgpu.h as the renderer's interface) makes Dawn's C API the one forgedcc builds on.

## The question
Does Slang produce WGSL that Dawn accepts, for a PBR shader and for a generated network module? How long does a
compile take? And, from S3: how do Dawn and Slang come into the one image?

What S2 decides: whether the renderer's shaders are Slang from the first day (strategy §16, open item 2, recommended
yes if S2 passes), or WGSL written to be portable.

## What exists (checked 2026-12-01, most of it by the pressure test)

### Dawn's nightly release (`google/dawn`, tag `v20261130.202036`, revision `0f88ff9`)
- `...-windows-latest-Release.tar.gz`: 109 MB, sha256 `f4faf306b4ed4f1487b36faec44672f89d080ba0d6438c2b6ce0c1c61748307c`.
- Unofficial: "best-effort", "not signed or guaranteed by Google or the Dawn team". The nightlies are kept (316
  releases, back to 2025-04), so a pinned URL stays valid.
- **Static only:** `lib/webgpu_dawn.lib` (586 MB, 1,011 objects, machine x64, no link-time code generation),
  `include/`. The rest of the package (about 75 `tint_*.lib`, the tint tools; about 840 MB unpacked) isn't needed.
- **Built by MSVC 19.52.37029,** the same as this machine's toolset:
  - `/MD`, `_ITERATOR_DEBUG_LEVEL=0`, with exceptions (`_CxxThrowException`);
  - so it links only into a target with the release CRT.
- **Dawn's Debug package isn't used:**
  - it unpacks to 2.1 GB, its library alone is 1.47 GB;
  - it ships no PDBs, so it has no debug information either.
- **Links with both linkers:**
  - lld-link: about 1 s, 0.7 GB peak;
  - link.exe: 1.5 s, 1.1 GB peak.
- **Dawn adds about 10 MB to a module.**
- **It also needs** `dxguid.lib`, `onecore_apiset.lib` and `user32.lib`.
  - `onecore_apiset.lib` replaces the module's `KERNEL32.dll` imports with `api-ms-win-*` sets.
  - The module also gains `dbghelp.dll` and `MSVCP140_ATOMIC_WAIT.dll`.
- **The Dawn package contains no HLSL compiler, but Dawn's D3D12 backend needs one at run time.**
  - DXC is Dawn's default (`use_dxc`).
  - Dawn looks for `dxcompiler.dll` (or, with `use_dxc` off, `d3dcompiler_47.dll`) beside its own module, not in
    System32. Without one, every D3D12 device fails.
- **WARP:**
  - **`forceFallbackAdapter` does not give it.** With D3D12 asked for, there is no adapter. With no backend asked
    for, on a machine with the Vulkan SDK, it gives **hardware adapters on Vulkan**: a wrong-device pass.
  - **WARP is reachable** by its LUID: `IDXGIFactory4::EnumWarpAdapter`, then `wgpuInstanceRequestAdapter` with
    Dawn's `RequestAdapterOptionsLUID` chained. It reports vendor `0x1414`, device `0x008c`, type CPU.
  - Compute and render work on it with DXC and with FXC.
  - I have **not checked** whether GitHub's `windows-2025-vs2026` runner provides the WARP adapter for D3D12.
- **API at this revision:**
  - asynchronous calls return futures, waited on with `wgpuInstanceWaitAny`. A wait with a timeout needs the
    instance feature `TimedWaitAny`.
  - `GetCompilationInfo` reports WGSL errors. Binding and layout errors appear only when a pipeline is created
    (error scopes, or the uncaptured-error callback).
  - Without a logging callback, Dawn prints to stderr on every instance it creates.

### DXC (`microsoft/DirectXShaderCompiler`, tag `v1.9.2609`)
- `dxc_2026_09_29.zip`: 32 MB, sha256 `ad31b1fc8443175d204f77a611fdb3ef2ec42759bdc2f1167368de24a4a7e7f1`. It holds
  `dxcompiler.dll` and `dxil.dll`.
- The Windows SDK's `Redist/D3D/x64` has a copy too, but a download is the same on every machine and on CI.

### Slang (`shader-slang/slang`, tag `v2026.23`)
- `slang-2026.23-windows-x86_64.zip`: 64 MB, sha256 `9fce5e31cc458a6e5752843c7b32f2f3c523efffdc65fad2031208fc0495c8b2`.
- **`slang.dll` only forwards:** every export goes to `slang-compiler.dll` (27 MB), which holds the compiler and
  the core module.
  - Only `slang-compiler.dll` is needed. The standard-module directory holds optional modules (neural, numerics,
    workgraph), and every shader compiled without it.
  - glslang, slang-rt, slang-llvm and gfx aren't needed for WGSL.
- **DLL search, from Node:**
  - an addon's own directory is searched for its imports;
  - but when `slang-compiler.dll` was missing there, the forwarder loaded the Vulkan SDK's copy (a different
    version) from `PATH`;
  - and a missing import fails the load of the whole addon.
- **The API:** `createGlobalSession`, `createSession`, `loadModule` / `loadModuleFromSourceString`,
  `findEntryPointByName`, a composite, `link`, `getEntryPointCode`; target `SLANG_WGSL`.
- **Its WGSL on Dawn:**
  - **Passes:** a PBR shader (three parameter blocks, a cube map, a lookup texture, a comparison sampler,
    `discard`), 12 generated networks and a BRDF compute kernel, with no messages.
  - **Fails:**
    - `Texture2D` with `SampleCmp`: Slang needs `DepthTexture2D` for comparison sampling.
    - A `bool` in a uniform struct gives invalid WGSL (a Slang bug).
    - `half` emits `enable f16;`, which needs the `shader-f16` feature.
    - `RWTexture2D<float4>` becomes a `read_write rgba32float` storage texture, which Dawn rejects.
    - `Sample` inside non-uniform control flow: Tint rejects it, and Slang emits no `diagnostic` directive. Generated
      networks with conditionals will hit this.
  - **A module without entry points produces no WGSL,** so library modules are checked only through what calls
    them.
- **Reflection to bind group layouts works, with rules:**
  - the group is the parameter block's register-space offset;
  - a field's binding is the block's element offset plus the field's own. The field's own offset alone is one too
    low whenever the block has uniform data.
  - Depth textures are told apart by their shape flag, comparison samplers by their type.
  - Stage visibility comes from the entry point's metadata (`isParameterLocationUsed`).
  - Whether a texture is filterable, and whether a sampler filters, aren't in the reflection: that needs a policy.

### Numbers measured by the pressure test (this machine)
- **f32 against f64 in the BRDF:**
  - uniform inputs: worst relative error 6.9e-6;
  - near the specular peak (roughness under 0.1, `NoH` over 0.9999): up to 2.1e-2, from cancellation in `D`. 812
    of 1,024 such samples fail 1e-4.
- **Slang:**
  - global session: 106 ms, not counting the DLL load;
  - first `pbr_main`: 35–51 ms;
  - a warm generated network: 27–38 ms.
- **Dawn:**
  - `CreateShaderModule`: 1–2.5 ms, and 0 ms for a source it has seen before (it deduplicates). The backend compile
    is at pipeline creation;
  - pipelines on WARP: PBR 20–47 ms (the first includes starting DXC), compute about 5 ms;
  - on the Intel GPU: 58 ms for the first PBR pipeline, 20 ms after.

### On this machine, not used
- `C:\dev\slang` (Slang 2026.14.1, and the 2026.23 archives) and `C:\dev\tint` (a Dawn build with a DLL, from
  `9aa45f9`, and Mesa's lavapipe) are the owner's. S2 pins its own downloads, so that CI gets the same bits.

## Design

### Getting the binaries
- `tools/gpu-deps.json`: Dawn, DXC and Slang, each with its tag, asset, sha256, and the files kept.
  - For Dawn, it also records the compiler that built it (19.52.37029).
- `tools/install-gpu-deps.mjs`:
  - downloads from the release URLs and checks each sha256;
  - unpacks with System32's `tar.exe` (it handles zip too) into a temporary directory inside `build/deps`;
  - keeps only the listed files, then renames the directory into place:
    - `dawn-0f88ff9/`: `webgpu_dawn.lib`, `include/`;
    - `dxc-v1.9.2609/`: `dxcompiler.dll`, `dxil.dll`;
    - `slang-2026.23/`: `slang-compiler.dll`, `include/`.
  - In a worktree it uses the main checkout's `build/deps`, as `install-node-api.mjs` does.
- Nothing from a package runs during install.
- Downloads come to about 205 MB; unpacked and kept, about 650 MB.

### Dawn in its own DLL, `forgedcc_dawn.dll`
- **Why:** Dawn's library needs the release CRT. forgedcc's Debug configuration uses the debug CRT, and Dawn's Debug
  package is 1.47 GB with no debug information. A DLL with a C interface doesn't care which CRT its caller uses.
- **What it is:** `webgpu_dawn.lib` plus `dxguid`, `onecore_apiset` and `user32`, linked into a DLL that exports
  webgpu.h's `wgpu*` functions.
  - The exports come from a `.def` file generated from webgpu.h.
  - It is built with the release CRT (`MSVC_RUNTIME_LIBRARY MultiThreadedDLL`, `_ITERATOR_DEBUG_LEVEL=0`) in every
    configuration.
  - The 586 MB library is linked only when this DLL is rebuilt, which is when the pin moves.
  - `onecore_apiset`'s import changes stay inside it.
- **The rule of one image still holds:** the rule (strategy §5) keeps C++ interfaces from crossing images.
  webgpu.h is a C interface, the same as Slang's DLL.
- **Beside it:** `dxcompiler.dll` and `dxil.dll`, because Dawn looks in its own module's directory.
- **How forgedcc loads it:**
  - it loads `forgedcc_dawn.dll` by full path from its own directory before the first call;
  - the import is delay-loaded, so a missing DLL is a `Status`, not an addon that won't load.
- **Checked at configure:** that the VC toolset is at least the one that built Dawn, since a newer Dawn may need STL
  symbols an older toolset lacks.

### Slang, loaded by full path
- forgedcc loads `slang-compiler.dll` with `LoadLibraryExW` by full path from its own directory, and takes the one
  or two entry functions with `GetProcAddress`. The rest of Slang's API is COM-style interfaces, reached through
  them.
  - So there's no import: a missing DLL is a `Status`, and `PATH` can't substitute another Slang.
  - It checks the version, `getBuildTagString()` is `2026.23`, and records the loaded path.
- `slang.dll` and the module directory aren't shipped.

### CMake
- `FORGEDCC_GPU` (default ON). Configure fails if the packages are missing, naming the install command.
- `cmake/ForgedccGpu.cmake`:
  - the `forgedcc_dawn` target (above);
  - `forgedcc::slang_headers`: the include directory only;
  - a function that copies `forgedcc_dawn.dll`, the DXC DLLs and `slang-compiler.dll` beside a target.
- **The headers aren't marked SYSTEM.** webgpu.h, `webgpu_cpp.h`, Dawn's `D3DBackend.h`, `slang.h` and
  `slang-com-ptr.h` compile cleanly with forgedcc's flags (`/GR- /EHs-c- _HAS_EXCEPTIONS=0 /W4 /WX`), so they
  stay checked.

### Device setup (the probe now, the renderer later)
- **The instance:**
  - requires `TimedWaitAny`;
  - has a logging callback, so Dawn's messages go to forgedcc's log, not stderr;
  - treats the uncaptured-error callback as a failure.
- **The adapter is chosen explicitly:**
  - WARP by LUID, checked as type CPU and vendor `0x1414` before use;
  - a hardware adapter by `highPerformance` and backend D3D12.
  - `forceFallbackAdapter` isn't used.
- **Pipeline creation is wrapped in an error scope.** Its result is a `Status`.
- **The report records:** the adapter's name, vendor, device and backend, and Dawn's toggles, including which HLSL
  compiler ran.

### Shader rules (from what failed)
- Shadows use `DepthTexture2D` and comparison samplers.
- No `bool` or `half` in uniform data. Flags are `uint`.
- No read-write storage textures in `rgba32float`.
- **Generated networks sample textures only in uniform control flow:**
  - the compiler evaluates every node unconditionally and selects results with `select` or a mix;
  - it doesn't branch around a sample.
  - Where a branch is unavoidable, it uses `SampleLevel` or `SampleGrad`.
  - Turning off the `derivative_uniformity` diagnostic is not used: it hides a real defect.
- **Filtering policy, since reflection doesn't say:**
  - float textures are filterable `float`, except depth textures (`depth`);
  - samplers are `filtering`, except comparison samplers;
  - formats that can't be filtered (`r32float`, `rgba32float`) aren't sampled.
- On the stable features only (strategy §9): modules, `import`, structs, functions, reflection. No interfaces or
  generics, no link-time specialization, no autodiff.

### The shaders (`spikes/s2/shaders/`)
- `brdf.slang`: GGX `D`, height-correlated Smith `V`, Schlick `F`, Lambert diffuse, as plain functions.
- `pbr.slang`: metallic-roughness with one sun and one point light, one shadowed sun, image-based lighting (a
  prefiltered cube map and a BRDF lookup texture), and a tone map.
- `pbr_main.slang`: vertex and fragment entry points, with the camera, object, material and lights as parameter
  blocks.
- `shadow_main.slang`: a depth-only pass for the sun's shadow map.
- `nodes.slang`: a node library: a material output, a mix, a math node, a texture sample, a color ramp of fixed size.
- **Generated networks:**
  - a C++ generator (spike code, standing in for C4's compiler) writes `net_<hash>.slang`, which imports `nodes`;
  - 12 graphs of several shapes;
  - one with a condition around a texture sample;
  - one **coverage network** that calls every node.
- `brdf_eval.slang`: a compute entry point that evaluates `brdf.slang`'s functions at given inputs into a storage
  buffer.

### The probe (`spikes/s2/`, executable `s2_probe`, forgedcc's flags, errors as coredcc `Status`)
1. **Slang to WGSL** for every entry point, through the API.
   - The bindings computed from reflection (by the rules above) are compared with the `@group`/`@binding` in the
     WGSL text.
2. The probe runs these **Dawn** steps on WARP every time, and also on the hardware adapter if the machine has one:
   - each WGSL into `CreateShaderModule`; `GetCompilationInfo` must have no errors, and warnings are recorded;
   - then every compute and render pipeline in an error scope, with bind group layouts from reflection, none
     written by hand.
3. **Numbers:**
   - `brdf_eval` on 1,024 inputs in two strata: uniform, and near the specular peak;
   - **the check:** against a C++ **float** implementation of the same formulas, relative error under 1e-5 (or
     absolute under 1e-7);
   - the probe also **reports** how far the float results differ from the double results. The probe does not fail on that difference, because the GPU plays no part in the comparison of float with double.
4. **A picture:**
   - a shadow pass into `depth32float`, then a sphere on a plane, at 256×256 into `RGBA16Float`;
   - the environment map and the lookup texture are constant, sampled with `SampleLevel`, so C++ can evaluate the
     same shading;
   - To **pass**, the probe checks five pixels (two of them lie in the plane's shadow), and each must match the C++ shading within 1e-3. A shadow map left
     cleared would fail the shadowed pixels.
   - The image is written as a `.pfm` beside the report.
5. **Timing** (median of 10, and the first, reported apart):
   - every compile's source carries a nonce comment, so no cache answers it;
   - Slang: global session, including the DLL load; first `pbr_main` in a new session; a warm network (new source,
     `nodes` loaded);
   - Dawn: `CreateShaderModule`, then pipeline creation, timed apart; the first pipeline apart from the rest;
   - on WARP, and on hardware locally. Driver shader caches can make a hardware "first" warm: recorded as is.
6. **A report,** `build/s2/report.txt`:
   - the adapter and toggles;
   - what compiled, and the warnings;
   - the checks;
   - the times;
   - the sizes of the binaries;
   - the paths of the loaded DLLs.

### Into the image
- `forgedcc.node` delay-loads `forgedcc_dawn.dll` and loads `slang-compiler.dll`, both from its own directory.
- A facade, `forgedcc::gpuProbe()`, runs probe steps 1 to 3 on WARP, and returns the report as text.
- The smoke test calls it under plain Node. This checks that:
  - Dawn makes a WARP device in a Node process;
  - the DLLs resolve beside the addon;
  - nothing reaches stderr.
- **Recorded:** `forgedcc.node`'s size, `forgedcc_dawn.dll`'s size and link time, and the DLLs shipped beside it.

### Tests and CI
- **ctests (label `gpu`), in both configurations:**
  - `s2_wgsl` (step 1);
  - `s2_dawn` (steps 2 to 4 on WARP);
  - `s2_timing` (step 5; reports, and fails only on an error).
  - `forgedcc_smoke` gains the `gpuProbe` case.
  - `s3.mjs`'s required list gains these tests.
- **CI:**
  - `install-gpu-deps.mjs` in each job, with the downloads (not the unpacked trees) cached by `actions/cache`,
    keyed on `gpu-deps.json`;
  - if the runner has no WARP adapter, `s2_dawn` fails and says so; it doesn't fall back.

### Not in S2
- The renderer and its interface: C2, after S4.
- Whether the same WGSL works on the page's WebGPU (NW.js's Chromium): optional step 8.
- Slang's autodiff (strategy §9: nothing depends on it yet).

## Steps
1. `tools/gpu-deps.json`, `tools/install-gpu-deps.mjs`.
2. `cmake/ForgedccGpu.cmake`, `forgedcc_dawn.dll`, and a minimal `s2_probe`:
   - a WARP device and a trivial pipeline;
   - Slang compiling a trivial module to WGSL.
   - **This step settles:** the `.def` exports, the release CRT inside a Debug build, the delay-load, and loading
     Slang by path.
   - **Fallback:** if the DLL doesn't work in Debug, the GPU targets are built in RelWithDebInfo only, and
     `s3.mjs`'s Debug list leaves them out.
3. The shaders and the network generator; probe step 1.
4. Probe steps 2 to 4.
5. Timing, on WARP and on hardware.
6. Into the image: `forgedcc.node`, `gpuProbe`, the smoke test.
7. CI, with the downloads cached; check WARP on the runner.
8. Optional: the WGSL in headless NW.js's WebGPU (`createShaderModule`, `getCompilationInfo`, a pipeline).
9. The report: an "Outcome" section here, the verdict on §9, and what changes in the strategy, to forge-planner.

## Exit criteria
- Every entry point compiles to WGSL with Slang 2026.23. Dawn accepts every module and pipeline with no errors, on
  WARP and on this machine's GPU.
- The numeric and image checks pass, including the near-peak stratum and the shadowed pixels.
- Bind group layouts come from Slang's reflection, with none written by hand.
- `forgedcc.node`, with Dawn and Slang, loads in plain Node and makes a WARP device, and loses no DLL to `PATH`.
- The times are recorded. **The owner judges them;** the plan proposes, for "Slang from the first day":
  - **an edited network ready to draw on this machine's GPU within 100 ms:** Slang, the module and the pipeline
    together. The pressure test measured about 30 + 2 + 20 ms;
  - **a cold start within 500 ms:** the DLL load and the global session.

## Risks
- **Unsigned nightlies:** pinned by hash, but trusted on GitHub's word. Building Dawn from source is the
  alternative, and so is a pinned release from a Chromium build.
- **Re-pinning Dawn:** a nightly built by a newer MSVC than the local or CI toolset leaves STL symbols unresolved.
  Configure checks this.
- **Exceptions inside Dawn:** its objects use them. They stay inside `forgedcc_dawn.dll`, behind a C interface.
- **Slang's WGSL:** the shader rules above come from five failures; more will appear as the node library grows.
  The coverage network catches some at build time.
- **WARP on CI** is unchecked until step 7.
- **Times measured on WARP do not predict times on a hardware GPU.** I set the time limits from the run on the local GPU.

## Pressure test
One run by a fresh agent with the draft, the code and the downloaded packages. It built probes in its scratch
directory: a Dawn probe (WARP, compute, render, validation, timing), a Slang probe (API to WGSL, reflection,
timing), an addon loaded from Node, and a float-against-double check.

### Survived
- The packages: Dawn is static, MSVC-built and release-CRT; the Debug package is `/MDd`; GitHub's digests.
- lld-link links Dawn's library (machine x64, no link-time code generation), quickly and in modest memory.
- The headers compile with forgedcc's flags.
- Compute and render on WARP, exact readback.
- Slang's API path to WGSL; the PBR shader with three parameter blocks passes Dawn.
- Reflection gives working layouts, with the offset rule.
- Node finds an addon's DLLs in its directory.
- The CI cache sizes.

### Broke, and what changed
- **`forceFallbackAdapter` gives no WARP, and hardware on Vulkan when the SDK is installed.** → WARP by LUID, with
  the adapter's identity checked.
- **The Dawn package has no HLSL compiler, and Dawn doesn't search System32 for one.** → We pin a DXC version and ship
  it in the same directory as Dawn's module.
- **Dawn needs `dxguid` and `onecore_apiset`.** → Linked into `forgedcc_dawn.dll`.
- **The Debug package: 1.47 GB, no debug information.** → Dawn in its own release-CRT DLL, used by both
  configurations.
- **`slang.dll` forwards eagerly to `slang-compiler.dll`; a missing DLL fails the addon or loads another Slang.** →
  `slang-compiler.dll` loaded by full path, version checked.
- **The tester found that Slang runs without its module directory.** → We don't ship that directory.
- **Five WGSL failures** (comparison sampling, `bool`, `half`, read-write storage textures, uniformity). → Shader
  rules, and a network with a conditional sample.
- **Library modules emit nothing alone.** → Checked through entry points and a coverage network.
- **Reflection's field offset is one off inside blocks with uniform data.** → The rule is written down.
- **Filtering isn't in reflection.** → A policy.
- **Infinite waits need `TimedWaitAny`; layout errors appear only at pipeline creation; Dawn writes to stderr.** →
  Instance setup.
- **The numeric check passed only because uniform inputs miss the specular peak.** → A near-peak stratum, checked
  against a float implementation; float against double reported.
- **A cleared shadow map would pass the image check.** → A real shadow pass, and shadowed pixels in the check.
- **Timing measured cache hits:** repeated sources, and module creation without the backend compile. → Nonces, and
  pipelines timed apart.
- **The old time limits were too loose to catch a slowdown** (they were 20 and 6 times the measured times). → We lowered the limits to 100 ms and 500 ms.
- **SYSTEM include directories would hide warnings in headers that compile cleanly.** → Not SYSTEM.

### Unverified
- WARP for D3D12 on GitHub's runner (step 7).
- That `depth32float` can't be uploaded (the WebGPU spec says so; it isn't tested, and the plan renders it instead).
- That a `.def`-exported release-CRT DLL builds inside a Debug configuration of Ninja Multi-Config (step 2).

## Outcome (2026-12-01)
**S2 passes.** Slang generated WGSL for the PBR shader and for generated shading networks, and Dawn ran that WGSL. I finished steps 1 to 7 and step 9; step 8 (the same WGSL on NW.js's own WebGPU) is not.

### What was built
- `tools/install-gpu-deps.mjs` and `tools/gpu-deps.json`: Dawn `0f88ff9`, DXC `v1.9.2609`, Slang `v2026.23`,
  hash-checked; CI caches the archives.
- `forgedcc_dawn.dll`: Dawn behind webgpu.h's 279 functions, release CRT in every configuration. It works from a
  Debug build (debug CRT) with no trouble, so Dawn's Debug package isn't needed and step 2's fallback wasn't used.
- `source/forgedcc/gpu/`: the DLLs loaded by full path before their delay-loaded imports; a device on WARP (by
  LUID, checked) or the high-performance D3D12 adapter; Slang to WGSL with bindings from reflection; layouts per
  pipeline from those bindings.
- `spikes/s2/`: the shaders, the network generator (C4's stand-in), the probe (ctests `s2_wgsl`, `s2_dawn`,
  `s2_timing`, required by `s3.mjs`) and `forgedcc::gpuProbe` in `forgedcc.node`.

### Results (this machine: WARP, and an RTX 5050 laptop GPU; CI: WARP on `windows-2025-vs2026`)
- **Compiled and accepted:** 17 programs, every pipeline, on WARP and the GPU; GitHub's runner has WARP for D3D12.
- **Reflection agrees with the WGSL** in every program: position, kind, and which stages use each binding.
- **The rule for generated networks is needed and works:** the branching network is rejected
  (`'textureSample' must only be called from uniform control flow`); the 14 that follow the rule pass.
- **Numbers:** WARP matches C++ float bit for bit; the GPU within 4.7e-7. The stable GGX `D` is within 3.7e-7 of
  double near the specular peak, where draft 1's form is off by 52%.
- **Picture:** five pixels, two in the shadow, match C++'s shading within 1.7e-4 (half precision) on both adapters.
- **In the image:** `forgedcc.node` (10.6 MB, from 10.1) runs the probe under plain Node, Debug and RelWithDebInfo,
  clang-cl and MSVC.
- **Times** (median of 10, fresh sources):
  - an edited network ready to draw: **84 ms on the GPU** (Slang 51 ms, module 3 ms, pipeline with DXC 31 ms),
    87 ms on WARP;
  - a cold start: **110 ms** (the DLL load 7 ms, the global session 103 ms);
  - pbr_main in a new session: 63 ms.
  - Both are under the proposed limits (100 ms and 500 ms). The owner accepted them, 2026-12-01.

### Findings
1. **Slang's reflection gives the binding number of a parameter block field as the field's offset, with nothing added.** The pressure test concluded that this number was one too low; the WGSL says
   otherwise for Slang 2026.23. The probe now checks reflection against the WGSL text, so a Slang upgrade that
   changes this fails a test.
2. **Slang drops resources no entry point uses from the WGSL.** Their bindings stay in the reflection with no stage,
   and layouts leave them out.
3. **Layouts are per pipeline.** A layout of the whole program would make the shadow pass bind the shadow map it
   renders into, which WebGPU rejects. `gpu::ProgramLayout` takes the pipeline's entry points.
4. **Generated code must not return early** before a texture sample: an early return makes the rest non-uniform.
   The generator chooses with `select` at the end.
5. The shader must use **the numerically stable form of GGX**, which computes `1 - NoH²` as `|n × h|²`. Without that form, the error near the peak is 52%.
6. **Dawn finds DXC only beside its own module**, so the DLLs travel together; `PATH` has two other Slangs on this
   machine (the Vulkan SDK's, and the owner's 2026.14), which loading by full path keeps out.

### Verdict on strategy §9
**Slang and Dawn from the renderer's first day: recommended yes** (open decision 2). The node library and the PBR
shader are Slang modules; networks compile by generating a module that imports them, on the stable features only.

### What changes in the strategy (sent to forge-planner)
- §9: S2 passed, with the times above; the shader rules of this plan ("Shader rules") are the WGSL target's limits
  in practice.
- §5: third-party code comes in as DLLs with C interfaces: `forgedcc_dawn.dll` (release CRT, so Debug builds need no
  Debug Dawn) and Slang's compiler, with DXC beside them, all loaded by full path. The one-image rule is about C++
  interfaces; these are C.
- §14: S2 is answered. C2 needs no more spikes; S4's recommendation (webgpu.h as the interface) is consistent with
  what S2 built.
- §15: "Slang's WGSL" is now concrete: five failure kinds, all avoided by rules; and Dawn's nightly binaries are
  unofficial.
- Still unverified: the same WGSL on the page's WebGPU (step 8).
