# A faster first picture

**State:** built (2026-12-23) and merged (2026-12-24, [forgedcc#76](https://github.com/joeedh/forgedcc/pull/76)). Asked for by the owner ("Do the 6 to 8 startup fix"). Draft 2: pressure-tested, see the end, with the times it reached.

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
| Total until the first picture | 7.6 s | 6.1 s |

The first four rows give the same result every time. **So keep the results on disk.** A rough test of Dawn's part: the pipelines took 0.08 s in the second process.

**What must hold:**
- From the second process on, the first picture of a scene like one drawn before takes at most 1.5 s on both adapters. A new environment on WARP still
  needs its cube, and a new material or setting its pipelines.
- The very first one is at most 5% slower than today.
- Every output is the same, byte for byte, without the cache, when it is being filled, and when it is full.
- A damaged, missing, full or read-only cache never makes a render fail or changes a picture.

## Design

### The store: `gpu/disk_cache.h`
- `DiskCache` maps a key (bytes) to a value (bytes), a file each. It knows nothing about shaders. Safe to call from any thread, since Dawn does.
- **File name:** the 128-bit SipHash of the kind and the key (`litestl/util/hash128.h`), with an ending of its own, `.fcache`. Only files with that ending or the temporary
  files' are ever deleted, since the folder may have other things in it.
- **File:** a magic number with the format's version, the key, the value's size, the value, and the hash of all that. Loading compares the whole key and the hash. Anything
  wrong counts as a miss, and the next store replaces the file.
- **Writing:** to a temporary name in the same folder, then renamed over the old one. So a reader sees a whole file or none, and a killed process leaves only a
  temporary file. Renaming over a file that another process reads fails; the old file then stays and the temporary one is deleted.
- The cache treats **every failure** as "not cached" and reports nothing, so a cache failure never makes a render fail.
- **Size:** when a process opens the cache, and again after every 32 MB it stores, temporary files older than a day go; and if the rest is over 256 MB, the files used longest ago
  go until 192 MB are left. A load marks a file as used, at most once a day.
- **Every key names the code that makes the value,** as a hash of its sources, and `tools/gpu-deps.json`, the pinned Dawn, DXC and Slang. All checkouts and builds share the folder, so
  a changed shader or compiler setting must not find an old value. No version has to be raised by hand.

### Where, and who uses it
- `%LOCALAPPDATA%\forgedcc\render-cache`. `FORGEDCC_RENDER_CACHE` names another folder, or is `off`. (`FORGEDCC_CACHE_DIR` is already the build's cache.)
- The host opens it for the process's renderer and gives it to `gpu::Device`. The C++ tests of the renderer make their devices without one, so they keep compiling everything.
- Tests that draw through `forgedcc::render` use the process's renderer, so `forgedcc_add_test` gives them a folder in the build.

### What goes in
1. The cache stores **compiled programs** (`gpu/shader_compiler.cc`). A `CompiledProgram` holds the WGSL, the entry points, the bindings and the compiler warnings.
   - Key: the pins, our compiler code (which has the options of the session), the names and contents of all the session's embedded files, the module's name or its source text, and the entry points. Not the
     name of a module made from text: networks' modules are numbered.
   - Only sessions made from embedded files. A session with search paths reads files that can change, so it isn't cached.
   - Shading networks go through the same code, so a model's materials are kept as well.
   - Failures aren't stored.
   - **Slang starts only on a miss:** the global session and the sessions are made when something has to be compiled.
   - The checks against the layout and the WGSL run on what comes out of the cache too.
2. **Dawn's blobs** (`gpu/device.cc`): through `WGPUDawnCacheDeviceDescriptor`, with its load and store callbacks. Dawn's keys name the shader, the pipeline's state, the adapter, its driver and Dawn's
   version. The isolation key adds the pins, for DXC's version. It is short, because Dawn writes it into shader names.
3. **The prefiltered cube** (`render/ibl.cc`): the levels as they are in the texture, about 1 MB for 128². Only on a CPU adapter: a graphics card makes it in 0.01 s, and
   many environments would fill the disk.
   - Key: a hash of the prepared pixels (an image can have 400 MB), both sizes, the levels and samples, the sources that make it, and the adapter with its driver.
   - On a miss it is computed as today, read back once, and stored. On a hit it is uploaded.
   - The environment cube itself is one sample a texel, so it is still computed.

## Stages, one PR
1. `DiskCache` and its tests, without a GPU: round trips, a wrong key under the same name, files cut short or changed at every byte, a folder that can't be made or written, two threads
   and two processes writing one key, the size limit.
2. Compiled programs, and Slang only on a miss.
3. Dawn's blobs.
4. The prefiltered cube.
5. Tests of the whole (`render_cached_frames`): the same frames without a cache, filling it, from it, and with every file damaged, each with a device of its own, on both
   adapters, all outputs compared. With the cache full, nothing is compiled or stored.
6. Times here and in `docs/headless.md`; `docs/rendering.md` says where the cache is and how to turn it off.

## Left out
- This plan does not include **compiling the shaders when forgedcc is built**. Doing so would save 2.8 s in the very first process, and would save time in the C++ tests too. But shading networks still need Slang at run time, and
  Dawn's blobs depend on the driver, so the cache is needed either way.
- The plan could have given **fewer samples to the mirror-like level of the cube**. The 1,024 samples of that level nearly all point the same way, yet computing the level takes three quarters of the time for the cube. It would speed up new environments on WARP, but
  it changes pictures.
- The driver takes 0.7 s to make a hardware device, and this plan does not try to reduce that.

## Times reached
One box, headless `render`, RelWithDebInfo, the first picture of a process, runs with and without the cache in turn:

| | WARP | RTX 5050 |
|---|---|---|
| Without the cache | 7.3 to 7.4 s | 6.2 to 6.4 s |
| Filling it (the very first process) | 7.6 to 7.7 s | 6.3 to 6.5 s, once 7.1 s |
| Loading from a full cache | 0.56 to 0.58 s | 1.1 s, of which the device takes 0.7 s |

- The very first picture is 1 to 5% slower, except for one run of seven.
- After these runs the folder had 104 files, 1.3 MB.
- Three processes started at once, two of them filling the same folder, drew without errors, and the next process had its picture in 0.57 s.
- `forgedcc_render_dump`: its 104 files are the same bytes without the cache, filling it and from it, on both adapters.

## Pressure test (2026-12-23)
A fresh agent built a prototype of draft 1 and tried to break it. The design held; keys, trimming and tests changed.

**Broke, and what changed:**
- *The cube's key has the whole image:* it can be 403 MB. Now a hash of the prepared pixels.
- *The keys name everything a value depends on:* not our own code, and all checkouts share the folder. Now a hash of the sources and pins.
- *Dawn's keys cover all that a blob depends on:* all but DXC's version. Now in the isolation key.
- *Looking at the size when the cache is opened is enough:* a long session with many sky colors stores a cube for each. Now also after every 32 MB stored, and no cubes on graphics cards.
- *The C++ tests don't use the cache:* the many that go through `forgedcc::render` do. Now they have a folder in the build.
- *1.5 s from the second process on:* a new environment on WARP takes 3.3 s (1.8 the cube, 1.2 new pipelines). The goal now says "like one drawn before".
- *Slang's build tag in the key:* asking for it starts Slang. Now the pins.
- *A killed process leaves only a temporary file:* a failed rename left one too. Now deleted, and old ones go whenever the cache is opened.

**Held:**
- A blob from another driver isn't used: Dawn's key has the driver's version. Damaged blobs gave the same pictures.
- Slang's WGSL and bindings don't depend on the session or the order. The warnings do: a file's come once a session, with the first program that reads it.
- A cube read back and uploaded has the same bits, on both adapters.
- Nothing needs Slang's sessions when all programs come from the cache.
- Dawn calls from three threads, and destroying the device waits for them.
- Nothing else takes over 0.3 s but the hardware device.

**Found in review (2026-12-24):**
- A program from the cache had lost its warnings. They are now kept with it. (forgedcc shows them only when a compile fails, and a failure isn't kept.)
- A module made from text could be imported by a later one, but not when it came from the cache; and the later one's key didn't have its text. Nothing did this.
  Now it always fails: such a module has a name that no `import` can say. Files of the session can be imported as before.
- Cache files that may be read but not written were never found, because loading asked for the right to change their time. Now they are read, and only their time stays old.

**Not checked:** a real driver update, a full disk, a process killed while writing.
