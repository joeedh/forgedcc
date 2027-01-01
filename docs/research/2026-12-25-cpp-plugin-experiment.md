# C++ plugins: an experiment

Can forgedcc compile a UberTopo operator, load it while it runs, replace it, and still undo what the old one did? Yes.
This was input for the plan of the plugin system (coredcc's
[plan](https://github.com/joeedh/coredcc/blob/master/docs/plans/2026-12-26-cpp-plugins.md)). The owner asked for the experiment on 2026-12-25.

- **It is built since** ([C++ plugins](../plugins.md)), and the test `forgedcc_plugins` has the cases below, but for unloading, which coredcc never
  does. So the experiment's code, `spikes/plugins/`, was removed on 2026-12-26 (it is in the history, at `b902c64`).
- It changed nothing in coredcc, UberTopo or forgedcc's own image.
- Measured with UberTopo `8a77da1`, coredcc `172d291` and clang-cl on Windows.

## Decided by the owner (2026-12-25)
- **Models don't ask for permission to use C++ plugins.** So the headless mode and the MCP server get no approval step.
  A client (Claude Code, for example) may still have a prompt of its own.

## How it works
- **`forgedcc.node` exports the symbols** of coredcc, UberTopo, litestl and forgedcc's host, with the generator that
  coredcc's and UberTopo's test DLLs already use (`cmake -E __create_def`).
- **A plugin is a DLL linked to that image's import library,** compiled with the flags of one of the host's own files. It
  has one exported function, which registers commands with the `Runtime` it is given.
- A plugin shares the host's copy of coredcc's and litestl's state, so no second copy exists. litestl's `typeKey` already gives a type the same
  address in every DLL.
- **The plugin tried** is `spike.poke`, an `EditCommand` that adds a corner over a face and makes the face a fan of
  triangles. No existing command adds a vertex, so scripts can't do this.

## What happened
Each case ran in its own process.

| Case | Result |
|---|---|
| Load, run, undo, redo | Works |
| Replace the command by one with another object size, then undo and redo steps of both | Works. Each step's undo ran the code of the image that made it |
| The same, with the C++ types renamed | Works |
| Replace by one with a new input | **coredcc stopped the process** (an assertion). Works with the change below |
| Load 100 copies, none unloaded | 2.4 ms and about 220 KB of resident memory each |
| Unload the old image while the history has a step of it, then undo | **Crashes** (0xC0000005) |
| Clear the history, unload the old image, go on and close | Works |
| The same, with a `Column<float>` added to the complex by the old image | Works |

- **The assertion:** `LastUsedStore` keeps a bag in the shape of the old definition, and `put` indexes it with a name
  that the bag lacks (`command/last_used.cc:186` to `189`). The spike writes the store as text before the
  replacement and reads it after, so values carry over by name.
- **The crash:** a record's command object has its functions in the image that made it.

## Sizes and times
| | |
|---|---|
| Exported symbols | 25,308 (a DLL holds 65,535) |
| `forgedcc.node` | 21.2 MB, 27.4 MB with exports |
| Import library | 31 MB |
| A plugin | 0.64 MB |
| Loading and registering | 2 to 5 ms |
| Linking a plugin | 0.2 to 1 s |
| Compiling it, optimized | 11.6 s (the best of 3) |
| with a precompiled header | 10.0 s (the best of 3), and 8 to 27 s once to make a header of 52 MB |
| without optimization | 6.5 s (the best of 3) |

- Most of the time goes into compiling, and a precompiled header saves little of that time. While other builds ran, it took 29 to 45 s.
- **A likely cause, not checked:** the plugin compiles UberTopo's templates (`Editor<double>`, `EditCommand`) again,
  though the image has them.

## Recommendations for the plan
- **Never take an image out of the process.** "Unload" removes the commands and leaves the code, so undo keeps working.
  220 KB a load is a small price. A restarted worker starts clean.
- **Give each load a file name of its own,** since Windows locks a DLL that is loaded.
- **Refuse a plugin built against another image.** A changed struct would load without an error and corrupt memory. A
  build id, exported by the image and compiled into the plugin, would catch it. The spike has no such check.
- **Validate the complex after a plugin's command.** `EditSession` validates at its commit, but a plugin can write around it.

## For forge-planner
What the spike had to work around, and what the plan has to settle in coredcc:
- **Replacing and removing a command.** `CommandRegistry` can only add, and records keep a `const CommandDef *`. The
  spike overwrites the definition in place through a `const_cast`. After that an old record shows the new definition.
- **The implementation's name** (`<id>#impl`) can't be registered twice. The spike adds the load's number to it.
- **Last-used values** when a definition's inputs change (above).
- **What else is made from a definition** and would keep its old shape, such as the struct `coredcc.CommandDefaults:<id>`.
- **Kits:** the spike opens the kit's scope again for each load. A kit has no way to give up what it registered.
- **Block, attachment, node and tool types** from a plugin. They are harder than commands, because documents hold their
  data. A first version could allow commands only.
- **Where the exports, the import library, the headers and the flags come from** in a host that isn't built on the spot.

## Not tried
- MSVC, Debug builds (they have the write guard, so another layout), and other systems.
- A machine without Visual Studio, or with another version of the compiler.
- A plugin's own block, node, tool or column types, and interactive commands.
- Loading through the headless mode or the MCP server, and loading again after a crash.
- UberTopo's data after the image that wrote it is gone, beyond the one column.
