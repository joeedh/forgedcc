# Known failures elsewhere

Tests of other repositories that fail now and then in forgedcc's builds, and what to send to whom.

- The text is as it was in the single task list. "Above", "below" and section names in quotes mean that list:
  "For the next UberTopo pin" is [here](pins/ubertopo-requests.md), "For the next coredcc pin" [here](pins/coredcc-changes.md),
  "Known failures elsewhere" [here](known-failures.md), and "Visual design" is in [the task list](../tasklist.md#visual-design).

## The failures
- Fixed in the `221a32e` pin (coredcc `0e5e51d`): coredcc's `test_layout_hostile` failed now and then on CI's
  clang-cl Debug at `c78209c`, on `test_bounds`' fixed 5 s limits (run 47434670337; a rerun got through).
- coredcc's `test_lib_library_hostile` segfaults about 1 run in 20 in clang-cl Debug, after its last printed check
  (CI run 46766542852 on coredcc `fa5278c`; 2 of 40 locally on `b905577`; none under lldb or in RelWithDebInfo).
  Reported to forge-planner 2026-12-01. A red `native-clang-debug` with only this test failing is this.
  forge-planner found it is an access violation when the machine is out of commit (about 180 MB peak in Debug);
  coredcc is adding a crash report to its test support. A different failure: an abort (exit 3, stderr
  "allocation error of size …") is the loader fault above, fixed in coredcc `c78209c`. Meanwhile forgedcc runs it with `RUN_SERIAL` (root
  `CMakeLists.txt`). From coredcc `4283674` a crash prints its cause on stderr; send that stderr to forge-planner.
- coredcc's `testapp_napi`, ta1's "a quit with an open document and script commands is not a crash": the app's exit
  code was null instead of 0 (local S3, clang-cl Debug, coredcc `3253206`, litestl `20b5e1d`, 2026-12-16). Reported
  to forge-planner: a hang at exit, older than the shared-library change. The harness (`apps/testapp/tests/harness.ts`,
  `close()`) kills NW.js when it hasn't exited after `quit`, and a killed child exits with code null. From coredcc
  `a9aea0f` it waits 15 s, prints "NW.js did not exit within 15 s of quit", writes `quit-timeout.txt` and keeps the
  artifacts (under `apps/testapp/test-artifacts/`) without failing the test. On that line or that failure, send
  forge-planner `quit-timeout.txt` and `app.log.stderr`. One of its hangs coincided with the machine running out of
  memory (2026-12-16, 17:10 UTC). **S3 retries `testapp_napi` with coredcc's own litestl, and a pass there hides a first failure:**
  read the line "without coredcc's own litestl: … fail" in every S3 log. The retry leaves that litestl initialized;
  deinitialize it after (`git -C extern/coredcc submodule deinit extern/litestl`).
- Fixed in the `b9d3b75` pin: coredcc's `testapp_napi`, ta0's "a renderer crash is detected and its artifacts are kept", failed in 3 of 30 CI
  runs with "the app exits after its renderer crashed" (2026-12-31), and passed on the retry. On Windows the app exits only once the
  crash dump is written, for up to 60 s, and the test waited 35 s. A failure at 95 s is a hang at exit, as above.
