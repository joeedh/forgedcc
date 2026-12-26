# C++ plugins in forgedcc

A plugin is a few C++ functions that are compiled and loaded as commands while forgedcc runs, for an operation that no command offers.

- **Writing one:** [coredcc's guide](https://github.com/joeedh/coredcc/blob/master/docs/plugins.md) says what every plugin needs, what not
  to do, and what building, loading and replacing one do. [UberTopo's guide](https://github.com/joeedh/UberTopo/blob/master/docs/plugins.md)
  has a whole example that edits a complex.
- **This page** has only what forgedcc adds.
- **Not there yet:** the headless mode and the MCP server have no methods for plugins. That is stage 5 of
  [the plan](https://github.com/joeedh/coredcc/blob/master/docs/plans/2026-12-26-cpp-plugins.md).

## Building and loading one
```ts
import {loadPlugin, plugins, removePlugin, run} from 'coredcc-script'
import {buildPlugin} from 'forgedcc-script/plugin_build.ts'

const build = await buildPlugin(addon, {path: 'mytools.cc'}) // addon: the path of forgedcc.node
if (build.ok) loadPlugin(ctx, build.dll)
else for (const d of build.diagnostics) console.log(d.file, d.line, d.column, d.severity, d.text)
```

- **`forgedcc-script/plugin_build.ts` is an entry point of its own.** It needs Node, but not forgedcc's bindings, so another process than the
  one that loads forgedcc can compile. `tools/bundle-ts.mjs` resolves the name.
- **`buildPlugin` is coredcc's** with forgedcc's settings: the image's build description, UberTopo's build handler, and the folder for kept
  builds. Its options are `path`, `id`, `optimize` and `signal`.
- **`loadPlugin`, `removePlugin` and `plugins`** are coredcc's, unchanged. They throw `Busy` inside an `undoGroup`.
- **A plugin can call** coredcc, litestl, UberTopo, the kit `render` (`renderkit/renderkit.h`) and what forgedcc's document has
  (`forgedcc/host/`). It can't use the renderer: Dawn's, Slang's and the renderer's own symbols aren't exported.

## Which builds have plugins
- **`native-clang` in RelWithDebInfo.** Any other build works as before: `plugins(ctx)` gives `supported: false` with the reason, and
  `buildPlugin` throws because there is no build description.
- **A build of forgedcc makes older plugins unusable,** also when nothing changed but the link. `loadPlugin` refuses them, and `buildPlugin`
  compiles them again.
- **Build forgedcc again after a change to its headers,** or `buildPlugin` refuses with "this header changed after forgedcc was built".
- **The file has to be called `forgedcc.node`.** Plugins are linked to that name, so a renamed copy can't load any.

## What the headless mode will need (stage 5)
- **The client's process can compile:** `plugin_build.ts` needs no bindings, only the path of `forgedcc.node`. The worker can go on meanwhile, and a
  cancelled request can end the compiler through `signal`.
- **Loading needs a method of its own in the worker.** `script.run` runs a script as one undo group, where `loadPlugin` is `Busy`, and it can't wait
  for a promise, which `buildPlugin` returns.
- **A worker that starts after a crash has no plugins.** They have to be loaded again, from the same files, before the client's next command. If
  forgedcc was built again in between, the files are refused and the plugins have to be compiled again from their sources.

## Files beside the image
In `build/native-clang/source/forgedcc/RelWithDebInfo/`:

| File | What it is |
|---|---|
| `forgedcc.lib` | the import library that plugins are linked with |
| `forgedcc.plugin-host.json` | the build description: compiler, flags, include folders and hashes of the headers. It has paths of this machine, so don't commit or copy it |
| `forgedcc.plugin-builds/` | the kept builds. coredcc deletes old ones there, so put nothing else in it. Deleting the folder is safe while no plugin is loaded |

## Times
Measured on 2026-12-26 with an Intel Core Ultra 9 386H, 16 to 60% of it busy with other work. The plugin is `tests/node/plugins/poke.cc`, one file
that edits a complex.

| | Time |
|---|---|
| The first plugin after a build of forgedcc, with the precompiled header | 9.4 s |
| A changed plugin | 1.8 to 2.2 s |
| A changed plugin with `optimize` | 5.7 s, and the first one 13.5 s |
| An unchanged plugin | 14 to 27 ms |
| Loading it | 2 to 6 ms, and about 0.3 MB of memory each time |

- **The exports** (25,358) don't make forgedcc start slower: 139.5 ms for a process that makes a document, and 139.3 ms without them (medians of 40 runs
  each, taking turns). `forgedcc.node` grew from 21.4 to 27.5 MB.
- **Each link of `forgedcc.node` takes about 11 s longer:** 0.7 s for the exports, and the rest for coredcc's script that writes the build description.

## How forgedcc.node exports its symbols
`forgedcc_plugin_host` in `cmake/ForgedccPlugins.cmake` does this, called at the end of `source/forgedcc/CMakeLists.txt`.
- **A `.node` file is a CMake MODULE,** which `WINDOWS_EXPORT_ALL_SYMBOLS` doesn't work for. So the function does the same by hand: before each
  link, `cmake -E __create_def` lists the symbols of the object files in a `.def` file, and the link takes that and writes the import library.
- **The object files** are those of `forgedcc_host` and every static library that it links. A new library is included without a change here.
- **`LEAVE_OUT`** names the libraries whose symbols no plugin can use. A new library for the renderer belongs there.
- **An image can have 65,535 exports.** The build stops above 50,000.
