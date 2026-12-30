# Debugging guide

Running notes on how to diagnose problems in this project. Add an entry whenever a bug
took real effort to find, or when you learn a diagnostic technique worth reusing.

## Entry format

- **Symptom:** what you saw
- **Cause:** what was actually wrong
- **Fix:** what changed (commit hash if useful)
- **How to spot it next time:** the check, log, or tool that reveals it

## Entries

The entries are in [`docs/debugging/`](debugging/), one file for each area. Add a new one to the file it belongs to, newest first.

### [Builds, CI and the test harness](debugging/build-and-ci.md)
- Tests overflow the stack (0xC00000FD) only since a compiler flag changed
- Every GPU test runs twice on CI, and each takes half a minute
- A test crashes or fails only since it shares an executable with other test files
- MSVC: fatal error C1128 in one of UberTopo's tests or benchmarks
- A subproject ignores a variable the root set (CMP0126)
- `ctest -R 'a|b'` runs nothing through devshell.cmd
- S3 tests fail with "does not contain a CMakeLists.txt" in coredcc's extern/litestl
- A deliberate break is still in the binary after the file was restored
- CI's MSVC job fails on a warning the local build never shows
- `forgedcc_smoke` times out at 300 s in CI, with nothing after "== suite" (open)
- `render_extract_face_paths` fails its 20 ms budget on CI's MSVC job
- A test still fails after the source was restored from a copy
- forgedcc_smoke times out in esbuild on CI
- The node tests crash at once under MSVC, but pass under clang
- `spike_napi` is Skipped, so coredcc's TS suites never ran
- A test reads another worktree's files, or can't find its data although the files are there

### [Documents, scripts and the headless mode](debugging/documents-and-scripts.md)
- Headless: "What info did is lost. No document is open." after a worker was killed
- A new block made by a command has the previous call's values
- A scene test fails once on CI with a wrong or unwritable file, and passes on the next run

### [The renderer, the cut view and bounced light](debugging/rendering.md)
- A depth output is off by up to 5e-5 relative, on WARP and hardware alike
- A background pixel fails once MSAA is on, though one sample passed
- A generated program fails with "'@interpolate' can only be used with '@location'"
- AO is darker than it should be on an open plane
- A new pipeline fails with "Entry point "X" doesn't exist in the shader module"
- compareRenders reports changes after an edit that keeps the surface (another triangulation)
- A shadow test calls lit points wrong where nothing is wrong
- An accumulated edge misses 0.03 at one pixel with 64 samples
- `area_light` finds the diffuse light 8% off at grazing angles on a smooth floor, and only there
- Shadows from the environment leave light under a block's walls, on a wide floor only
- An object with a negative scale is drawn inside out, almost black
- A cut shows an object's old shape after it was hidden, edited and shown again
- A cut fails with "two meshes have the id 9223372036854775809", and the next one gives area 0
- A material's own vertex shader: "'@location(0)' appears multiple times", or UVs from the wrong set
- An accumulated frame's scattering is a few percent short near shadow edges, and more samples don't fix it
- Gathered light seems a few percent too bright in all, but only in some rooms
- A test for light through walls passes although the test for walls is switched off
- A test that reads values from a picture's colors is slightly off, and more so on one adapter
- Black tiles past pixel 2048, in other places each run
- A cut face stays open though the mesh is closed
- A GPU case fails only after another one, and passes when run alone
