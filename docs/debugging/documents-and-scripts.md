# Debugging: Documents, scripts and the headless mode

Part of the [debugging guide](../debugging.md), which says how an entry is written.

### Headless: "What info did is lost. No document is open." after a worker was killed
- **Symptom:** `forgedcc_headless` fails now and then, in `restarts.ts`, "without a document a restart changes nothing for the client":
  `restarted` is that text, not `undefined` (CI run 52420907484, about 1 run in 3).
- **Cause:** the supervisor gives the client its answer before the worker's checkpoint (`kept`) arrives. A worker killed between
  the two left the request marked as lost, even with no document open and a request that can't make one.
- **Fix:** `Supervisor.keep` marks a request lost without a document only for `document.new` and `document.open`. `restarts.ts`
  tests both cases deterministically, by ending the worker after the answer and before the checkpoint (`diesOnceAfter`).
- **How to spot it next time:** watch for a restart notice that names a request which changes nothing. Look at where the kill lands
  relative to the `kept` message, not at the request.

### A new block made by a command has the previous call's values
- **Symptom:** in C3 step 3, `render.material.new(name='Steel' metallic=1.0)` right after
  `render.material.new(name='Red' baseColor=(0.8, 0.05, 0.05))` made a red metal; the picture showed a dark red box
  where a grey metal was expected.
- **Cause:** coredcc's `invoke` fills inputs the call didn't give from the command's last-used values
  (`LastUsedStore`), and only then from their defaults. Every input of a top-level command is remembered unless
  its def has `PropAccess::NotRemembered` (or is a Pointer or a Collection).
- **Fix:** mark the inputs that describe a new block as `NotRemembered`. An input that a call leaves out then takes
  its default (`kits/renderkit/src/material.cc`). Remembering is right for an operator's settings (an extrude's distance), not
  for the values of a new thing.
- **How to spot it next time:** a value that depends on what ran before. Run the same call in a fresh document; or
  read `commandDefaults["<command>"]` on the root, which shows what the next call would take.

### A scene test fails once on CI with a wrong or unwritable file, and passes on the next run
- **Symptom:** one of a pair such as `scene_hdr` and `scene_hdr_hw` fails and the other passes. Seen as "can't write
  the .hdr file scene_sky.hdr" (`scene_transparent`, run 50719437727) and as a sheet's file with another picture's size
  (`scene_hdr`, `tiles.width == 2 * kWidth`, run 50721647708). The same code passes in other runs.
- **Cause:** ctest runs a case on WARP and on the hardware adapter at the same time. Both ran in one folder and wrote
  the same relative file names, so one could read or lock the other's file.
- **Fix:** `forgedcc_add_test` (`cmake/ForgedccTestPolicy.cmake`) runs each test in a folder of its own,
  `<build>/test-folders/<name>`.
- **How to spot it next time:** two tests that started together and use the same path. Files written to a fixed name in
  the temporary folder can still collide; add the process id to the name, or a `RESOURCE_LOCK`.
