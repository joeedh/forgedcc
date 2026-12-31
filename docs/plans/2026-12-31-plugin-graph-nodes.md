# Nodes of procedural graphs from C++ plugins

- **Status:** draft 1, 2026-12-31. Not pressure-tested yet, nothing built.
- **Goal:** a C++ plugin can add nodes to UberTopo's procedural graphs while forgedcc runs, replace them with a corrected
  version, and take them away again. Today a plugin can only have commands.
- **All repositories may be changed for it** (the owner, 2026-12-31), so coredcc gets real replacement and removal of node types.
- Read at coredcc `75f90cf`, UberTopo `5dfa5b89`, forgedcc `7d325f9`.
- It builds on [C++ plugins](../plugins.md) and coredcc's plan `docs/plans/2026-12-26-cpp-plugins.md`.

## Decided by the owner (2026-12-31)
- **A saved document may need a plugin.** Until now none did; the owner had approved that on 2026-12-26 for plugins with only commands.
  - Without the plugin the document still opens and saves without losing anything, but the object shows an error instead of its shape.
  - The error names the node type, and its name starts with the plugin's id: `mytools.fin` comes from the plugin `mytools`.
  - The plugin's source isn't stored in the document. Opening a file would then compile and run native code from it.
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
- **A node's name starts with the plugin's id and a dot.** It can't collide with an op that UberTopo gets later.
- **Sockets and parameters use types that exist.** A plugin can't add types, enums or lists in this version. An unknown type name is refused, with suggestions.
- **A plugin's node has no version of its own.** It is always 1, and there are no migration steps. After a change, values and links are matched by name:
  - An input or parameter that still exists keeps its value and its link.
  - A link to an input that is gone is ignored, with a warning, as coredcc does today.
  - A stored value that no longer fits gives an error that names the parameter.
- **All or nothing,** as for commands: if a node or a command of the plugin is wrong, nothing changes.
- **Loading, replacing and removing are not undo steps,** as for commands. Undo of edits made before still works.

## Part 1: coredcc

### Replacing and removing node types
New: `NodeTypeRegistry::replace(NodeTypeDef)`, `remove(name)` and `checkReplaceType(def)`.
- **Only for types of compiled kinds** such as `ubertopo.procedural`. For evaluated types they give FailedPrecondition: instances keep state
  for each kernel, and `replaceKernel` already covers what is needed there.
- **The old `NodeType` is kept as retired,** with a stable address, like a replaced `CommandDef`. The new one is another object.
- **Only the kit that owns the type may do it,** in its scope, and not while a graph evaluates.
- **Each graph is told** through the list of defs that `store()` goes through now. New `GraphDef::typeRemoved(old)`:
  - It copies the old type's sockets into the node, because the file keeps the sockets of a node without a type.
  - It sets `type_` to null and counts the node as untyped.
  - It moves `refsVersion_` and tells the Library, as `typeAdded` does.
  - Values, links and references stay in the node.
- **Replacing is `typeRemoved` and then `typeAdded`,** so a replaced type goes the way of a type that is registered after its graph was loaded, which works today.
- **`stamp_` and the ChangeBus epoch move,** so topologies are built again.
- **A removed name can be registered again,** also by the same kit. `KitRegistry::releaseOwner` is there already.

### Replacing and removing API structs
Each node type has three structs (`addNodeStructs`), and `ApiRegistry` can only add.
- New: `ApiRegistry::replace(ApiStruct)` and `remove(StructId)`. The old struct is kept as retired.
- `remove` is refused if another registered struct has this one as its parent.
- To check: who keeps an `ApiStruct *`, an `ApiMember *` or a list of structs between calls (`bind/catalog.cc`, `bind/meta.cc`, `api/static_resolve.cc`,
  `command/last_used.cc`, and the TypeScript side).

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
- `Plugin` gets `parts`: a name and its items for each. The bindings give it to scripts.
- The class of a part belongs to the library that offers it, not to the plugin, so its virtual functions are the host's.

## Part 2: UberTopo

### The kit's table
- **`ProcOps` gets `revision`,** a number that goes up with each change of the plugins' nodes.
- **`OpTable` stays append-only.** After a change the kit makes a new table: a copy of the product's, then the ops of every loaded plugin. The type ids
  of the product stay the same, since plugins add no types. The table before is kept, in case something points into it.
- `kit_ops(rt)` keeps its address. Its contract changes: the table can change while no graph runs, and `revision` says so.
- **`Generators` drops all its `ProcBridge`s when `revision` has changed,** since they keep op indices and socket types.

### A corrected node must not show old results
- **`OpDef::build`,** 0 for ops of the product. For a plugin's op it is the address of its function. Code of a plugin is never unloaded, so each
  build has another address, also when only a helper function changed.
- It goes into the key of a node's results and into `OpCall::kept_key`, only if it isn't 0. So no hash of the product changes.
- **`GeneratedOutput` keeps `revision`.** `generated_state()` says Stale if it differs, and `Generators::make` doesn't count the texts as the same then.
  Results that didn't change come from the cache, and a block whose content is the same keeps its version.
- **Ids of faces must not depend on `build`,** or every correction would lose what refers to faces.

### `dcc/plugin_nodes.h`
- `PluginNode` is a builder with names of types, since a setup function has no table. `plugin_node(p, node)` puts it in the part `ubertopo.nodes`.
- `check` finds the types, makes the `OpDef`s, tries them on a copy of the table (`add_op` says what is wrong), and asks coredcc about the node types.
- Without the kit `ubertopo.procedural` the plugin is refused, and the error names the kit.
- `kind.cc` has the code that makes a `NodeTypeDef` from an `OpDef`. It is shared, not copied.
- Socket types that no op of the product has as a socket are registered when a plugin's node needs them. They stay after a removal.
- **Migrations:** `Migrations` keeps the first table that has an op and never changes it. It gets the plugins' ops of today and forgets removed ones.
- The kind stays registered with the same upgrade function.

### Missing nodes
The message for a type that isn't registered gets a second sentence: if a plugin has the node, load that plugin.

## Part 3: forgedcc
- **`plugin.load`, `plugin.list` and `plugin.remove`** give `nodes` besides `commands`: names, and for `load` also inputs, outputs and parameters.
- **A new document** gets the plugins before it is opened, as today, so their nodes are there when graphs are read.
- **Compiling:** a precompiled header for op headers, if measuring shows that it is worth it.
- **Guide:** `docs/plugins.md` gets a section with a whole example that a test compiles, and loses "nothing registered but commands". The MCP server's
  topic `plugins` and `docs/scripting/procedural-graphs.md` point to it.

### Crashes
- A command that crashes runs once. A node that crashes runs again each time the document is shown, and the plugin is loaded again after a restart.
- **So the way out must not run a graph:** opening the checkpoint, `plugin.load` and `plugin.remove`. A corrected plugin, or none, ends it.
- The answer after a crash says so when a plugin with nodes is loaded.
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
| 1 | coredcc | `replace` and `remove` of node types and API structs. Tests: changed sockets and parameters, references, undo and redo across a replacement, saving without the type, registering again |
| 2 | coredcc | Parts of a plugin, with a part that only the tests have |
| 3 | UberTopo | `build`, `revision`, the new table. Tests without a plugin file: an op is replaced and the block shows the new shape; the ids of faces stay |
| 4 | UberTopo | `plugin_nodes.h`, its messages, the migrations |
| 5 | forgedcc | Pins, methods, guide, tests that compile a plugin, and a crash and its correction through the headless mode |
| 6 | forgedcc | A trial: a fresh session writes a node from the guide alone |

- Stages 1 and 2 are one PR, 3 and 4 another. UberTopo's `UBERTOPO_COREDCC_TAG` has to move to coredcc's merge first.
- New tests go into existing test programs, since there is a limit of 200.

## For forge-planner
- Part 1 changes coredcc: node types and API structs that can be replaced and removed, and parts of a plugin.
- `docs/plugins.md`, `base/kit.h` ("only commands can be removed") and `graph/node_type.h` ("Types can't be removed") have to be corrected with it.
- The strategy's §10 says what a plugin can register.

## For ubertopo
- Part 2 changes the contract of `kit_ops`, the key of cached results for ops of plugins, and `Migrations`.
