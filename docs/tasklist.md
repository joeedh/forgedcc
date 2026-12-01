# Task list

The plans of Tracks C and D (strategy §14) and their state. `docs/index.md` lists all documentation.

States: `todo`, `planning`, `pressure-tested`, `in progress`, `done`, `reviewed`.

## Plans

| # | Plan | Strategy | Depends on | State |
|---|---|---|---|---|
| S3 | [One native image as a `.node`](plans/2026-12-01-s3-one-native-image.md) | §5, §14 C1 | — | done locally (UberTopo gitlink and CI wait on its push) |
| S2 | Slang to WGSL through Dawn | §9 | S3 | todo (after S3's report) |
| S4 | What of sculptcore's `gpu/` interface to keep | §8 | — | todo (after S3's report) |
| C2 | Backend interface, Dawn backend, offscreen PBR | §8 | S2, S4 | todo |
| C3 | Neutral material, light and camera blocks | §4, §6 | A1 | todo |
| C4 | Shading networks | §8 | A6 | todo |
| D1 | path.ux: model hook, drag signals, unit text | §12 | — | todo |

## Pins
What forgedcc builds against. Updated whenever a submodule's gitlink moves.

| Repository | Commit | Branch | Why |
|---|---|---|---|
| coredcc | `860deee` | PR #5 `ubertopo/collection-find` (on PR #3); the PR has since been rebased to `a749120` | UberTopo's `UBERTOPO_COREDCC_TAG`; configure refuses any other |
| UberTopo | `bbaca1c` | `delegated-undo` | the dcc adapter. **Not committed yet:** not pushed; fetched from the local `C:\dev\UberTopo` for the local runs |
| litestl | `4343bc1` | master | UberTopo's gitlink (`extern/UberTopo/source/litestl`), the image's one litestl |
| node-api-headers | 1.5.0 | — | litestl's pin (`tools/node-api.json`) |

## Process
- Plans go in `docs/plans/`, are committed, and are pressure-tested by a fresh agent before work starts.
- Requests to another repository are written in the plan under a heading naming that session, and the
  session is messaged with a pointer.
- Work is on master until parallel worktrees start; after that, every change is a branch and a PR.
