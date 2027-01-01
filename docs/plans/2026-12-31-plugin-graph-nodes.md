# Nodes of procedural graphs from C++ plugins

- **Status:** draft 2, 2026-12-31: changed after [a pressure test](#pressure-test). Stages 1 to 4 are merged, stage 5 is built, and the trial of stage 6 is done ([the stages](#stages)).
  How to use it: [the guide](../plugins/graph-nodes.md).
- **Goal:** a C++ plugin can add nodes to UberTopo's procedural graphs while forgedcc runs, replace them with a corrected
  version, and take them away again. Today a plugin can only have commands.
- **All repositories may be changed for it** (the owner, 2026-12-31), so coredcc gets real replacement and removal of node types.
- Read at coredcc `75f90cf`, UberTopo `5dfa5b89`, forgedcc `7d325f9`.
- It builds on [C++ plugins](../plugins.md) and coredcc's plan `docs/plans/2026-12-26-cpp-plugins.md`.

## Decided by the owner (2026-12-31)
- **A saved document may need a plugin.** Until now none did; the owner had approved that on 2026-12-26 for plugins with only commands.
  - Without the plugin the document still opens and saves without losing anything, but the object shows an error instead of its shape.
  - The error names the node type, `proc.plugin.mytools.fin`, and says that the plugin which has it isn't loaded.
  - The plugin's source isn't stored in the document. Opening a file would then compile and run native code from it.
  - So whoever writes a plugin has to keep its source. A plugin that was sent as text is kept only in the build folder, and is deleted after 30 days without use.
    `plugin.load` and the guide have to say this.
- **How the work is done:** in worktrees, with PRs. Only the tests that a change needs are run locally, and nothing in WSL.
  `forgedcc-ci-monitor` deals with failures on CI.

## What it looks like
```cpp
#include "ubertopo/dcc/plugin_nodes.h"

namespace COREDCC_PLUGIN_NAMESPACE {

void fin(ubertopo::proc::OpCall &call) { /* as any op of UberTopo */ }

coredcc::Status setup(coredcc::PluginSetup &p)
{
  ubertopo::dcc::PluginNode node("mytools.fin", fin);
  node.input("height", "float", 2.0).input("outline", "profile").output("shape", "shape");
  return ubertopo::dcc::plugin_node(p, std::move(node));
}

} // namespace COREDCC_PLUGIN_NAMESPACE
COREDCC_PLUGIN("mytools", setup)
```
The type names here are only examples; the real ones are those of the op table.

## Rules
- **A plugin writes `mytools.fin`, and the op is `plugin.mytools.fin`** (the node type `proc.plugin.mytools.fin`). UberTopo reserves names that start
  with `plugin.`, so no op of the product can ever have such a name.
  - The name has to start with the plugin's id and a dot.
  - Two plugins `my` and `my.tools` could both want `my.tools.fin`. The second one is refused, and the error names the first.
- **Sockets and parameters use types that exist.** A plugin can't add types, enums or lists in this version. An unknown type name is refused, with suggestions.
- **A plugin's node has no version number of its own.** The version of such a node is always 1, and the node has no migration steps. After a change, values and links are matched by name:

  | What changed | What happens |
  |---|---|
  | An input or parameter stays as it was | It keeps its value and its link |
  | An input is gone | Its link is ignored, with a warning, as coredcc does today |
  | An input's type changed, or it became a parameter, or the reverse | Its stored value isn't used. **New:** a warning says so. Today nothing does |
  | An input changed between a text and an enum, or between two enums | The stored text is taken as the new input's value |
  | A parameter became one that points to a block | **New:** a warning. Today only grids give an error |
  | A link's types no longer convert | An error at the node, as today |
  | An output that something reads is gone | A warning, and an error if the input behind it is required |
  | A parameter's type changed and the value doesn't fit | An error that names the parameter |
  | An enum parameter gets another enum | The value goes by the item's name, and an unknown name is an error |

- **Redo of some steps needs the plugin.** Commands without a redo of their own, such as `core.list.insert`, run again. Without the node's type that is refused,
  and the step stays until the plugin is back.
- **Undo works across loading, replacing and removing,** also of values that the present version has no place for: undo puts them back into the node, where they
  wait. Loading, replacing and removing are not undo steps themselves, as for commands.
- As with commands, **loading a plugin is atomic:** if any node or command of the plugin is wrong, the load changes nothing.

## Part 1: coredcc

### Replacing and removing node types
New: `NodeTypeRegistry::replace(NodeTypeDef)`, `remove(name)` and `checkReplaceType(def)`.
- **Only for types of compiled kinds** such as `ubertopo.procedural`. For evaluated types they give FailedPrecondition: instances keep state
  for each kernel, and `replaceKernel` already covers what is needed there.
- **The old `NodeType` is kept as retired,** with a stable address, like a replaced `CommandDef`. The new one is another object.
- coredcc allows this replacement only to **the kit that owns the node type.** The kit must make the call inside its own scope, while no graph is evaluating.
- **Each graph is told** through the list of defs that `store()` goes through now. New `GraphDef::typeRemoved(old)`:
  - It copies the old type's sockets into the node, because the file keeps the sockets of a node without a type.
  - It turns enum parameters, also those in lists, from numbers into the names of their items (`storedValue`). A number means nothing without the type.
  - It sets `type_` to null and counts the node as untyped.
  - It moves `refsVersion_` and tells the Library, as `typeAdded` does.
  - Values, links and references stay in the node.
- **Replacing is `typeRemoved` and then `typeAdded`,** so a replaced type goes the way of a type that is registered after its graph was loaded, which works today.
- **`stamp_` (through `rt_.touch()`) and the ChangeBus epoch move,** so topologies are built again.
- **Retired types and structs have lists of their own.** `validate` and the listings (`size()`, `at(i)`) see only those of today.
- The Runtime **frees the memory of retired types only when the Runtime itself is destroyed.** The memory this costs is acceptable when a person corrects plugins by hand, and `docs/plugins.md` documents the behavior.
- **References of a removed parameter stay** in the node and keep their block alive, as they do for an unknown node. Loading the old version shows them again.
- **A removed name can be registered again,** also by the same kit. `KitRegistry::releaseOwner` is there already.

### Replacing and removing API structs
Each node type has three structs (`addNodeStructs`), and `ApiRegistry` can only add.
- New: `ApiRegistry::replace(ApiStruct)` and `remove(StructId)`. The old struct is kept as retired.
- `remove` is refused if another registered struct has this one as its parent.
- Pointers to structs and members are kept only in the results of resolving a path. A test replaces a type while a layout and a tool use its parameter.

### Undo of values that were set by path
- **Today** `setValueUndo` on `nodes[#1].params.x` records a `core.property.set`, whose undo resolves the path again. Without the type, or without that parameter,
  the answer is NotFound, which counts as HistoryLost: undo then drops the step **and everything older**.
- **So writes to `params` and `inputs` of a node get an undo handler** (`ApiMember::undoHandler`), whose record restores by the node's id and the member's name, as
  `GraphEditRecord` does for the graph commands. That needs no type. Drags still fold into one step.
- Enum values are kept by name in all undo records, also in those of deleted nodes (`GraphDef::stateOf`, and `named()` in `graph/ops.cc`).
- **The check before an undo or redo doesn't ask whether the node, its type or the member is there.** A step of the same group may bring the node back.
  By reading, this goes wrong today without any plugin: a script that sets a parameter by path and then removes the node loses the history at undo. Stage 1 tests it.
- The functions that restore (`restoreNode`, `insertLink`, `restoreValues`, `restoreRef`) get no checks of types: `GraphEditRecord::undo` stops at the first error and
  doesn't put back what it had already taken back.
- If that turns out not to work, a path into an untyped node gives FailedPrecondition instead of NotFound: undo is then refused until the plugin is there, and nothing is lost.
  A typed node that has a stored value of that name but no such member needs the same answer.

### Parts of a plugin
coredcc can't know UberTopo, so `PluginSetup` gets a general way to carry something else:
```cpp
class PluginPart {
public:
  virtual ~PluginPart();
  virtual const char *name() const = 0;                 // "ubertopo.nodes"
  virtual std::vector<std::string> items() const = 0;   // what plugin.list shows
  /** Everything that could fail. `before` is the part of the loaded version, or null. */
  virtual Status check(Runtime &rt, const Kit *kit, const PluginPart *before) = 0;
  virtual Status apply(Runtime &rt, const PluginPart *before) = 0;
  virtual void remove(Runtime &rt) = 0;
};
```
- `PluginSetup::part(name, make)` gives the setup's part of that name and makes it at the first call. `PluginSetup::id()` gives the plugin's id.
- `PluginRegistry` keeps the parts of the loaded version. Loading checks all commands and all parts first, and then applies them. A part that the new
  version no longer has is removed.
- A plugin needs at least one command or one part.
- `PluginRegistry::add` leaves a version alone that is loaded already. That check has to include the parts.
- `Plugin` gets `parts`: a name and its items for each. The bindings give it to scripts.
- The class of a part belongs to the library that offers it, not to the plugin, so its virtual functions are the host's.

## Part 2: UberTopo

### The kit's table
- **`ProcOps` gets `revision`,** a number that goes up with each change of the plugins' nodes. A plugin with only commands doesn't move it, or every
  generated block would run again.
- **`OpTable` stays append-only.** After a change the kit makes a new table: a copy of the product's, then the ops of every loaded plugin. The type ids
  of the product stay the same, since plugins add no types. The table before is kept, in case something points into it.
- `kit_ops(rt)` keeps its address. Its contract changes: the table can change while no graph runs, and `revision` says so.
- **`Generators` drops all its `ProcBridge`s when `revision` has changed,** since they keep op indices and socket types.
- **Changing the nodes is Busy during `Generators::update`.** coredcc's `checkIdle` doesn't know of a procedural run, and a watcher that hears of a new shape could load
  a plugin between two blocks.
- **`check` tries the new ops on the product's ops and those of the other plugins,** without this plugin's old ones.

### A corrected node must not show old results
- **`OpDef::build`,** 0 for ops of the product. For a plugin's op it is the address of its function. Code of a plugin is never unloaded, so each
  build has another address, also when only a helper function changed.
- It goes into the key of a node's results and into `OpCall::kept_key`, only if it isn't 0. So no hash of the product changes.
- **`GeneratedOutput` keeps `revision`.** `generated_state()` says Stale if it differs, and `Generators::make` doesn't count the texts as the same then.
  Results that didn't change come from the cache, and a block whose content is the same keeps its version.
- **Ids of faces must not depend on `build`,** or every correction would lose what refers to faces.

### `dcc/plugin_nodes.h`
- `PluginNode` is a builder with names of types, since a setup function has no table. It has inputs (also optional), outputs, value and structural
  parameters, the tier, and `copy_rows_input`. `plugin_node(p, node)` puts it in the part `ubertopo.nodes`.
- `check` finds the types, makes the `OpDef`s, tries them on a copy of the table (`add_op` says what is wrong), and asks coredcc about the node types.
- Without the kit `ubertopo.procedural` the plugin is refused, and the error names the kit.
- `kind.cc` has the code that makes a `NodeTypeDef` from an `OpDef`. It is shared, not copied.
- Socket types that no op of the product has as a socket are registered when a plugin's node needs them. They stay after a removal,
  and belong to the kit `ubertopo.procedural`, not to the plugin. Registering them can't be undone, so `check` has to find everything that could fail.
- **Migrations:** `Migrations` keeps the first table that has an op and never changes it. It gets the plugins' ops of today and forgets removed ones.
- The kind stays registered with the same upgrade function. It leaves nodes alone whose op it doesn't know.
- **A limit:** items of enums and fields of lists that UberTopo renamed are only brought up to date when a graph is read. So a node that was read without its plugin keeps the
  old names, and gives an error that names the item.

### Missing nodes
The message for a type that isn't registered gets a second sentence: if a plugin has the node, load that plugin.

## Part 3: forgedcc
- **`plugin.load`, `plugin.list` and `plugin.remove`** give `nodes` besides `commands`: names, and for `load` also inputs, outputs and parameters. The records
  between the two processes, the messages after a restart and the descriptions of the tools have them too.
- **`plugin.load` and `plugin.remove` mark the open document as touched** if nodes changed, because its saved bytes have the sockets of each node. Otherwise the
  next script that fails would load the older copy and lose the undo history. The document doesn't count as unsaved.
- **`rowsOf` keeps the lists of the node types for each document** (`ts/rows.ts`). It has to read them again when the nodes changed.
- **A new document** gets the plugins before it is opened, as today, so their nodes are there when graphs are read. If one can't be loaded, the notice says
  which nodes will be missing (`plugins/loaded.ts` relies on "a document never needs a plugin" today).
- To speed up **compiling,** add a precompiled header for the op headers if measurements show that the gain justifies it.
- **Guide:** `docs/plugins.md` gets a section with a whole example that a test compiles, and loses "nothing registered but commands". The MCP server's
  topic `plugins` and `docs/scripting/procedural-graphs.md` point to it.

- **`document.open` lists missing node types** as it lists missing block types (`missingTypes`). That runs no graph.
- **If a new version fails after its checks passed, the loaded version is gone too** (coredcc removes the plugin then). The answer to `plugin.load` says so plainly, and the
  records of the two processes don't list the plugin any more. (From forge-planner's review of coredcc#35.)

### Crashes
- A command that crashes runs once. A node that crashes runs again each time the document is shown, and the plugin is loaded again after a restart.
- **So the way out must not run a graph:** opening the checkpoint, `plugin.load` and `plugin.remove`. A corrected plugin, or none, ends it.
  These three run none today.
- The answer after a crash says so when a plugin with nodes is loaded.
- **Three crashes without a successful request between them end the session** today. That stays, and the guide says it.
- **The viewer** reads the list of objects by itself after each change, which runs the graphs, so one edit would crash twice. After a crash it waits until a plugin
  was loaded or removed, or the user asks.
- A plugin's nodes are not switched off automatically. That could come later if models get stuck.
- A node that never returns is handled as a script that never returns is today.

## Not in this version
- Types, enums and lists from plugins. A cached value may know its type by its index in the table, so that needs more than this plan.
- Nodes of evaluated graphs (drives) and of shading networks.
- Migration steps for plugins' nodes.
- Other platforms and compilers: plugins need clang-cl RelWithDebInfo on Windows.

## Stages
| Stage | Repository | Done when |
|---|---|---|
| 1 | coredcc | `replace` and `remove` of node types and API structs, and undo of values set by path. Tests: changed sockets and parameters, enums, references, undo and redo across a replacement and a removal, save (the same bytes) and open without the type and then register it again, undo groups with a node that comes or goes, a layout and a tool in use |
| 2 | coredcc | Parts of a plugin, with a part that only the tests have |
| 3 | UberTopo | `build`, `revision`, the new table. Tests without a plugin file: an op is replaced and the block shows the new shape; the ids of faces stay |
| 4 | UberTopo | `plugin_nodes.h`, its messages, the migrations |
| 5 | forgedcc | Pins, methods, guide, tests that compile a plugin, and a crash and its correction through the headless mode |
| 6 | forgedcc | A trial: a fresh session writes a node from the guide alone |

- Stages 1 and 2 are one PR, 3 and 4 another. UberTopo's `UBERTOPO_COREDCC_TAG` has to move to coredcc's merge first.
- New tests go into existing test programs, since there is a limit of 200.
- **State, 2026-12-31:**
  - Stages 1 and 2 are merged, [coredcc#35](https://github.com/joeedh/coredcc/pull/35).
  - Stages 3 and 4 are merged, [UberTopo#101](https://github.com/joeedh/UberTopo/pull/101).
  - Stage 5 is built on forgedcc's branch `plugin-graph-nodes`. It pins UberTopo `ddbbc9a5` and coredcc `c7ca7f4`, which have the other stages.
  - Stage 6 is done, with corrections in the same PR as stage 5.
- **Outcome of stage 5:**
  - The guide is a page of its own, [`docs/plugins/graph-nodes.md`](../plugins/graph-nodes.md), since `docs/plugins.md` was already 28 KB. The MCP server's `guide`
    has it as the topics `cpp_nodes`, `cpp_node_values` and `cpp_node_changes`. The topic `plugins` had become too long, so `cpp_errors` was split from it.
  - A test compiles the guide's two plugins, runs its script, and checks that the first plugin is the example of `plugin_nodes.h` word for word.
  - No precompiled header: the first plugin after a build takes 3.9 s, and a changed one 0.4 to 0.8 s, on the machine that `docs/plugins.md` names.
  - The viewer waits after any crash while plugins with nodes are loaded, since it can't tell whether a node was the cause. Only Reload or opening a file count
    as asking: moving the camera draws a picture many times a second.
  - The viewer hears of a crash only after it, so the edit that makes a node crash still costs one crash, in the viewer's own request. If the viewer had
    already requested a picture before it heard of the crash, that request can cause a second crash.
  - A script could list the types of nodes, but not see the inputs of one that no graph has yet. Stage 6 showed that this matters: `forgedcc.nodeTypeInfo` gives them.
- **Outcome of stage 6** (Sonnet, with the MCP server and its guide only, 2026-12-31): a spiral staircase with five inputs, then a sixth for its thickness.
  - No version failed to compile, and the node worked at the first try. Changed values, refused values, the changed node with its values kept, and a
    document opened without its plugin all behaved as the guide says.
  - **It couldn't make the staircase solid:** the cut view showed it hollow. `body.finish` has the input `inside` for this, but the guide's script didn't set it, so its fin was
    hollow too, and the trial had no way to see that node's inputs. The script sets it now, the guide says what it does, a test cuts the fin, and
    `forgedcc.nodeTypeInfo` is new.
  - Also added to the guide: `name` is a face's class, points at one place, points on a shared edge, holes, and how an error's last part is meant.
  - Left: no command checks a generated body beyond what `body.finish` checks, or gives its volume. The topic `scripts` doesn't say that `cdcc.undo` can't be called inside a script.
- The first test that compiles a plugin containing a part comes in **stage 5.** That test loads the plugin, then loads a corrected build of the plugin (a different DLL), and then loads a second plugin that also has nodes. All
  must reach the same class of part: `typeKey<T>` only matches if that class stays in a `.cc` file of the host.

## For forge-planner
- Part 1 changes coredcc: node types and API structs that can be replaced and removed, and parts of a plugin.
- `docs/plugins.md`, `base/kit.h` ("only commands can be removed") and `graph/node_type.h` ("Types can't be removed") are corrected in the same PR. coredcc's plan of
  2026-12-26 gets a note that its rule on saved documents is replaced.
- The strategy's §10 is forge-planner's to change, once the PR is merged (agreed 2026-12-31).
- The PR is reviewed by forge-planner and merged by the owner.

## For ubertopo
- Part 2 changes the contract of `kit_ops`, the key of cached results for ops of plugins, and `Migrations`.
- UberTopo reserves names of ops that start with `plugin.`.

## Pressure test
2026-12-31, by a fresh agent that read the code of all three repositories. It built and ran nothing, apart from a look at the symbols in `forgedcc.lib`. Two of its
scenarios came from forge-planner.

**What broke, and what changed**
- *Undo of earlier edits still works:* not for values set by path. One undo after a removal would have dropped the whole history. Now part 1 has its own undo for them.
- *Values stay in the node:* a removed type left an enum parameter as a bare number, which could later mean another item. Now it is stored by name.
- *A value that no longer fits gives an error:* only for parameters. An input's value was ignored without a word. Now there is a warning.
- *A name with the plugin's id can't collide:* a plugin `terrain` could have taken a name that UberTopo uses later. Now there is the reserved `plugin.`.
- *The table can't change during a run:* nothing prevented it. Now it is Busy.
- *Only coredcc keeps metadata:* `rowsOf` caches it too, and the headless mode's copy of the document would have been stale after `plugin.load`.
- *Enum values are kept by name in undo records:* draft 2 said so only for writes by path. Deleted nodes kept numbers.
- *The new undo record can check first, as `core.property.set` does:* not in a group that also adds or removes the node.
- *The way out after a crash runs no graph:* true, but the viewer runs one by itself.

**What held**
- Nodes without a type keep links, values, references and extras, are saved, opened and pasted, and get their type when it is registered later.
- A removed name can be registered again with the same id.
- A function's address identifies a build: code is never unloaded, and plugins are linked without incremental thunks.
- Ids of faces don't depend on an op's name, version or build. The product's hashes don't change.
- Only `Generators` makes bridges in the product, so dropping them is enough.
- Saving with the plugin, opening and saving without it, and loading it afterwards loses nothing.
- UberTopo's upgrade function leaves unknown nodes alone, also when it migrates their neighbours, and counts version 1 as present.
- `forgedcc.lib` exports what a node's function calls.
- After a crash the plugins are loaded before the checkpoint is opened.

**Open until tests show it**
- Whether something keeps a resolved path between calls (stage 1, with a layout and a tool).
- Whether applying can fail after the check when a plugin's node is the first to use a socket type (stage 4).
