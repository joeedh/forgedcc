# A faster first picture

**State:** draft 1 (2026-12-23), approved by the owner in outline ("Do the 6 to 8 startup fix"), being pressure-tested.

## Goal
The first picture of a process takes 6 to 8 s, and the ones after it 0.1 to 0.25 s. Every test, script and headless session pays that again.

Measured with timers around each part (one box, headless `render`, RelWithDebInfo):

| Part | WARP | RTX 5050 |
|---|---|---|
| Slang turns 17 shader programs into WGSL (`mesh` alone 1.3 s) | 2.6 s | 2.6 s |
| Slang's global session | 0.25 s | 0.25 s |
| Dawn makes the pipelines (Tint, then DXC) | 2.4 s | 2.4 s |
| The environment's prefiltered cube, 1,024 samples a texel | 1.75 s | 0.01 s |
| Dawn's device | 0.07 s | 0.7 s |
| The rest: DLLs, shader modules, lookup table, the frame itself | about 0.4 s | about 0.2 s |
| **First picture** | **7.6 s** | **6.1 s** |

The first four rows give the same result every time. **So keep the results on disk.** A rough test of Dawn's part: the pipelines took 0.08 s in the second process.

**What must hold:**
- From the second process on, the first picture takes at most 1.5 s on both adapters.
- The very first one is at most 5% slower than today.
- Every output is the same, byte for byte, without the cache, when it is being filled, and when it is full.
- A damaged, missing, full or read-only cache never makes a render fail or changes a picture.

## Design

### The store: `gpu/disk_cache.h`
- `DiskCache` maps a key (bytes) to a value (bytes), a file each. It knows nothing about shaders. Safe to call from any thread, since Dawn does.
- **File name:** the 128-bit SipHash of the kind and the key (`litestl/util/hash128.h`).
- **File:** a magic number with the format's version, the key, the value's size, the value, and the hash of all that. Loading compares the whole key and the hash. Anything
  wrong counts as a miss, and the next store replaces the file.
- **Writing:** to a temporary name in the same folder, then renamed over the old one. So a reader sees a whole file or none, and a killed process leaves only a
  temporary file.
- **Every failure is silent** and means "not cached": the cache is never a reason for a render to fail.
- **Size:** when a process opens the cache and it is over 256 MB, the files used longest ago go until 192 MB are left, and temporary files older than a day. A load
  marks a file as used, at most once a day.

### Where, and who uses it
- `%LOCALAPPDATA%\forgedcc\render-cache`. `FORGEDCC_RENDER_CACHE` names another folder, or is `off`. (`FORGEDCC_CACHE_DIR` is already the build's cache.)
- The host opens it for the process's renderer and gives it to `gpu::Device`. The C++ tests make their devices without one, so they keep compiling everything.

### What goes in
1. **Compiled programs** (`gpu/shader_compiler.cc`): `CompiledProgram`, that is, the WGSL, entry points and bindings, with the diagnostics.
   - Key: Slang's build tag, the options of the session, the names and contents of all the session's embedded files, the module's name or its source text, and the entry points.
   - Only sessions made from embedded files. A session with search paths reads files that can change, so it isn't cached.
   - Shading networks go through the same code, so a model's materials are kept as well.
   - Failures aren't stored.
   - **Slang starts only on a miss:** the global session and the sessions are made when something has to be compiled.
   - The checks against the layout and the WGSL run on what comes out of the cache too.
2. **Dawn's blobs** (`gpu/device.cc`): through `WGPUDawnCacheDeviceDescriptor`, with its load and store callbacks. Dawn's keys name the shader, the pipeline's state, the adapter and Dawn's
   version. The isolation key adds the driver's version and the pinned revision of Dawn.
3. **The prefiltered cube** (`render/ibl.cc`): the levels as they are in the texture, about 1 MB for 128².
   - Key: the environment (its kind, color or image, whole), both sizes, the samples, the WGSL of the shaders that make it, and the adapter with its driver.
   - On a miss it is computed as today, read back once, and stored. On a hit it is uploaded.
   - The environment cube itself is one sample a texel, so it is still computed.

## Stages, one PR
1. `DiskCache` and its tests, without a GPU: round trips, a wrong key under the same name, files cut short or changed at every byte, a folder that can't be made or written, two threads
   and two processes writing one key, the size limit.
2. Compiled programs, and Slang only on a miss.
3. Dawn's blobs.
4. The prefiltered cube.
5. Tests of the whole: the same frames without a cache, filling it, and from it, on both adapters, in separate processes, all outputs compared; then the same with every file damaged.
   A test that a second process compiles nothing: a counter of Slang compilations and of cache hits.
6. Times here and in `docs/headless.md`; `docs/rendering.md` says where the cache is and how to turn it off.

## Left out
- **Compiling the shaders when forgedcc is built.** It would save the very first process 2.8 s, and the C++ tests as well. But shading networks still need Slang at run time, and
  Dawn's blobs depend on the driver, so the cache is needed either way.
- **Fewer samples for the mirror-like level of the cube.** Its 1,024 samples nearly all point the same way, and it is three quarters of the work. It would speed up new environments on WARP, but
  it changes pictures.
- **The 0.7 s for a hardware device.** It is spent in the driver.

## Claims to test
1. Dawn's keys cover all that a blob depends on, and a blob from another driver or Dawn version is refused or never found.
2. Slang's result depends only on what the key has: not on the order of compilations in a session, or on modules loaded before.
3. Reading a prefiltered cube back and uploading it gives the same bits.
4. Nothing needs Slang's sessions to exist when all programs come from the cache.
5. Storing doesn't slow the first process by more than 5%.
6. Dawn calls the callbacks from several threads, and only while the device lives.
7. A 128-bit hash with a check of the whole key is enough, and rename over an open file on Windows fails harmlessly.
8. After this, no part over 0.3 s is left except the hardware device.
