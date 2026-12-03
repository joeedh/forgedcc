# forgedcc documentation

## Guides
- [Building and testing](building.md): prerequisites, presets, the S3 run, the build cache, CI.

## State
- [Task list](tasklist.md): the plans, their state, and the pins forgedcc builds against.
- [Debugging](debugging.md): problems that took effort to find, and techniques worth reusing.

## Strategy
- The shared map is coredcc's
  [DCC host integration strategy](https://github.com/joeedh/coredcc/blob/master/docs/plans/2026-12-01-dcc-host-integration-strategy.md)
  (`C:\dev\coredcc\docs\plans\2026-12-01-dcc-host-integration-strategy.md`). forgedcc owns its Tracks C and D.

## Plans
Each is pressure-tested by a fresh agent before it is implemented, and records what survived and what broke.
- [S3: one native image as a `.node`](plans/2026-12-01-s3-one-native-image.md): coredcc, UberTopo and one litestl in `forgedcc.node`, loaded under plain Node.
- [S2: Slang to WGSL through Dawn](plans/2026-12-01-s2-slang-wgsl-dawn.md): the shader language and the native WebGPU, and how both come into the image.
- [S4: what of sculptcore's `gpu/` to keep](plans/2026-12-01-s4-sculptcore-gpu.md): ideas kept, code dropped; webgpu.h is the interface, Dawn natively, a recording layer for the page later.
- [C2: the offscreen PBR renderer](plans/2026-12-01-c2-offscreen-pbr.md): a render world, an extractor and a renderer on webgpu.h; PBR with a shadowed sun and IBL; depth, normal and id outputs; `forgedcc::render` from scripts.

- [Interaction behaviour model](plans/2026-12-03-interaction-behaviour-model.md): draft runtime metadata for selection, modes and tool slots, tool lifecycle and last-operation policy, and invocation routes. Partly superseded by the next entry.
- [UX model language](plans/2026-12-03-ux-model-language.md): draft of a checkable language describing a running UX (roles, state, anchor families, rules, machines, protocols), and how the UX code emits it. Not pressure-tested; nothing decided.

## Research
- [S4 survey: sculptcore's GPU layer](research/2026-12-01-s4-sculptcore-gpu-survey.md): what exists, with file and line.
- [Survey: DCC and CAD interaction standards](research/2026-12-03-dcc-interaction-standards-survey.md): selection, modes and tool slots, last-operation recall, menus, overlays and window management in Blender, Maya, Unreal, Fusion and Onshape; each claim tagged by evidence. No forgedcc recommendations.
