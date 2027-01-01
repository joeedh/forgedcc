# C++ plugins

A plugin is C++ code that is compiled and loaded while forgedcc runs. It adds commands, nodes for procedural graphs, or both.

- **This page** has everything about commands, and what holds for every plugin. [Nodes for graphs](plugins/graph-nodes.md) have a page of their own.
- **The first part** is for a client of the [headless mode](headless.md) or the [MCP server](mcp.md). It assumes no knowledge of this repository.
- **[Plugins from a script of your own](#plugins-from-a-script-of-your-own)** and what follows it are for forgedcc's developers.
- **More about C++ plugins** is in [coredcc's guide](https://github.com/joeedh/coredcc/blob/master/docs/plugins.md) and
  [UberTopo's](https://github.com/joeedh/UberTopo/blob/master/docs/plugins.md).

## When to write one
- **Look for a command first,** with `catalog`, and then for a function that a script can call. A script can also make a whole mesh from numbers.
- **Write a command** for an operation on a mesh that neither offers, such as a new way to split faces, or for work on so many elements that a
  script is too slow.
- **Write a node** for a shape that a procedural graph makes again whenever one of its values changes.
- **It needs no permission step,** and it can do anything that forgedcc's process can. There is no sandbox.
- **Some builds of forgedcc can't load plugins.** `plugin.info` reports whether your build can load them, and which folders hold the headers.

## A whole plugin
`mytools.poke` puts a corner over the middle of each face that it is given, and makes the face a fan of triangles.

```cpp
#include "coredcc/plugin/plugin.h"
#include "ubertopo/dcc/complex_ops.h"

#include <cmath>
#include <vector>

namespace COREDCC_PLUGIN_NAMESPACE {

using namespace ubertopo;
using topo::EditCode;

struct Poke : dcc::EditCommand<double, Poke> {
  static constexpr const char *kLabel = "mytools.poke"; // names the command in errors

  coredcc::Result<coredcc::BlockHandle> target(coredcc::Context &ctx) const { return block_input(ctx); }

  coredcc::Status edit(dcc::EditSession<double> &s, coredcc::Context &ctx)
  {
    const coredcc::PropertyBag &in = *ctx.inputs();
    const auto &block = *dcc::complex_block<double>(*ctx.library(), *target(ctx));
    const auto faces = dcc::read_elements<double>(kLabel, in, block, topo::Grp::Faces);
    if (!faces.ok()) {
      return faces.status();
    }
    const double height = in.get("height")->asFloat();
    s.on_commit(); // check the complex once, at the end
    const coredcc::Status done = s.txn("poke", [&](topo::Editor<double> &ed) {
      for (const uint32_t f : *faces) {
        if (const EditCode c = poke(ed, topo::FaceRef(f), height); c != EditCode::Ok) {
          return c;
        }
      }
      return EditCode::Ok;
    });
    return done.ok() && s.complex().regions_dirty ? s.rebuild_regions() : done;
  }

  static EditCode poke(topo::Editor<double> &ed, topo::FaceRef f, double height)
  {
    const topo::Complex<double> &k = ed.complex();
    std::vector<topo::VertRef> corners;
    int loops = 0;
    k.for_each_loop(f, [&](topo::LoopRef l) {
      loops++;
      k.for_each_coedge(l, [&](topo::CoedgeRef c) { corners.push_back(k.start_vert(c)); });
    });
    if (loops != 1) {
      return EditCode::BadArgument; // a face with a hole
    }
    const size_t n = corners.size();
    topo::Editor<double>::Point top{}, normal{};
    for (size_t i = 0; i < n; i++) {
      const auto a = k.pos(corners[i]), b = k.pos(corners[(i + 1) % n]);
      for (int c = 0; c < 3; c++) {
        top[c] += a[c] / double(n);
        normal[c] += a[(c + 1) % 3] * b[(c + 2) % 3] - a[(c + 2) % 3] * b[(c + 1) % 3];
      }
    }
    const double length = std::sqrt(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
    for (int c = 0; c < 3; c++) {
      top[c] += normal[c] / length * height;
    }

    const ident::PersistentId was = k.face_id(f);
    topo::VertRef tip;
    EditCode e = ed.kill_face(f);
    e = e == EditCode::Ok ? ed.make_vertex(top, ident::derive_generator(was, "mytools.poke.tip"), &tip) : e;
    for (size_t i = 0; e == EditCode::Ok && i < n; i++) {
      e = ed.make_edge(corners[i], tip);
    }
    const uint32_t three = 3;
    for (size_t i = 0; e == EditCode::Ok && i < n; i++) {
      const topo::VertRef side[3] = {corners[i], corners[(i + 1) % n], tip};
      e = ed.make_face(side, {&three, 1}, ident::derive_generator(was, "mytools.poke.side", uint64_t(i)));
    }
    return e;
  }

  static coredcc::lbt::Struct<Poke> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<Poke>("mytools::Poke", sizeof(Poke));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }
};

coredcc::Status setup(coredcc::PluginSetup &p)
{
  using coredcc::PropertyDef;
  coredcc::CommandDef def("mytools.poke");
  def.uiName("Poke").description("Makes each face a fan of triangles round a corner over its middle.");
  def.input(PropertyDef::pointerProp("block", coredcc::StructId()).access(coredcc::PropAccess::NotRemembered));
  dcc::add_element_inputs(def); // keys or ids
  def.input(PropertyDef::floatProp("height").defaultValue(coredcc::PropValue::ofFloat(0.5)));
  return p.command<Poke>(std::move(def));
}

} // namespace COREDCC_PLUGIN_NAMESPACE

COREDCC_PLUGIN("mytools", setup)
```

- **`COREDCC_PLUGIN("id", setup)`** comes once, outside every namespace. Loading a plugin with an id that is loaded replaces it.
- **Everything of your own goes into `COREDCC_PLUGIN_NAMESPACE`,** in every file and header of the plugin.
- **`setup`** describes the commands. An input is a `PropertyDef`: `boolProp`, `intProp`, `floatProp`, `stringProp`, `vecProp(name, 3)`. Without a
  `defaultValue` its default is zero or empty.
- **In a command,** `in.get("height")` is an input's value, read with `asFloat`, `asInt` or `asBool`.
- **Values are doubles and meters,** and a mesh is a *complex*: `topo::Complex<double>`.
- **The new faces have no values,** such as UVs or a column of your own. [Values on elements](#values-on-elements) says how to keep them.

## Loading, running and replacing
- **`plugin.load`** (`path` or `code`, `id?`, `optimize?`) compiles a plugin and loads it.
  - `path` is a `.cc` file, or a folder whose `.cc` files are one plugin. `code` is the text itself, which is kept in a file until nobody
    has used it for 30 days.
  - The result has the `id`, the source's `path`, the `commands` with their inputs, the `nodes` with their inputs, outputs and parameters, and the
    compiler's `warnings`. `loads` counts the versions in this session, and `compiled` is false if a kept build was used.
  - `optimize` is for heavy work. The code is then faster, and compiling takes longer.
- **Its commands are ordinary ones.** `catalog` lists them, and `command.run` and scripts run them:
  `{"id": "mytools.poke", "inputs": {"block": {"path": "complexes[\"Box\"]"}, "keys": ["<a face's key>"], "height": 0.2}}`.
- **Load a corrected version the same way.** The document and its undo history stay, and each old step is undone and redone by the code that made it.
- **`plugin.remove`** (`id`) removes the commands and the nodes. What the commands did stays, and can still be undone.
- **`plugin.list`** lists the plugins that are loaded, with the names of their commands and nodes.
- **Plugins belong to the session, not to the document.** They stay when another document is opened. A saved document never contains a
  plugin. If its graphs have nodes of a plugin, it needs that plugin: see [Documents and plugins](plugins/graph-nodes.md#documents-and-plugins).
- **After you build forgedcc, the first plugin compile takes a few seconds.** Later compiles mostly take less than a second. That depends on the machine and its
  load. An unchanged plugin isn't compiled again. The time limit for a request doesn't count the compiler, which has 5 minutes of its own.

## Reading the compiler's errors
- **A plugin that doesn't compile is refused** with the status `CompileFailed`. What was loaded before stays loaded.
- **The message has the first error** with its file, line and column. `diagnostics` in the error's data has all of them, each with its
  `severity` and the `source` line. Long lists are cut, and `omitted` says how many are missing.
- **Correct the first error first.** The others often follow from it.
- **An error in a header of forgedcc** usually comes from how the plugin used it. The notes after it name the plugin's line.
- **"There is no such member":** look in the header, in the folders that `plugin.info` gives. Don't guess a second time.
- **Without a tool that reads files,** a script can read a header: `process.getBuiltinModule('fs').readFileSync(path, 'utf8')`. Return only the lines
  that you need.
- **An error at a helper of your own** can be a clash with a private member of `EditCommand`: `refuse`, `refused`, `check`, `data`, `held`, `lost`, `measure`
  or `notify`. Give it another name.
- **`ComplexBlock::ed` is private.** A command edits through the `EditSession` that `edit` gets.
- **"This header changed after forgedcc was built":** the user has to build forgedcc again.

## What a plugin must not do
- **No exceptions, `dynamic_cast` or `typeid`.** `throw` and `try` don't compile. The other two only give a warning, and don't work. Errors are a
  `coredcc::Status` or an `EditCode`.
- **No command id that is taken,** or that starts with `core.`.
- **No pointers, `FaceRef`s or the like kept between runs.** The rows of a complex change. Keys and ids don't.
- **No threads or timers that go on after the command,** and no data in global variables for the next version.
- **Nothing registered but commands and nodes for procedural graphs,** and only in `setup`. A plugin can't add block types, interfaces or nodes of other graphs.
- **No writing to a complex past its `Editor`.** It wouldn't be checked, and it clears the complex's undo history. The command itself can't be undone
  either: undo stops there and says why. If the command then fails, that write stays all the same.

## When a plugin crashes
- **A bad pointer ends forgedcc's process, and so does an endless loop** at the time limit. It is then started again. The document is as it was
  after the last successful request, and its undo history is gone. The error says so.
- **The plugins are loaded again** from their kept builds, and the error names them. A plugin that ends the process while it is loaded again is left
  out, and the error or the next request's notice names it.
- **forgedcc doesn't load a plugin that crashes during loading.** It restores the previous version of the plugin, if there was one.
- **If you rebuild forgedcc,** load your plugins again with `plugin.load`. A notice tells you to.
- **A node that crashes** does so in every request that shows the document: see
  [When a node crashes](plugins/graph-nodes.md#when-a-node-crashes).
- **Don't run the same command again unchanged.** Correct the plugin first. Save the document before you try a new operator on something that matters.

## Editing a complex
- **`edit` does the work,** and `EditCommand` makes undo and redo from it. Make all changes in `s.txn`, through its `Editor`. If the function returns
  anything but `EditCode::Ok`, all of it is taken back.
- **Elements** are vertices, edges and faces: `VertRef`, `EdgeRef` and `FaceRef`. A face has loops, the first is its outline and the others are
  holes. A loop has a coedge for each of its edges, in order.
- **Reading,** from `const topo::Complex<double> &k = ed.complex()`:

  | Call | Gives |
  |---|---|
  | `k.pos(v)` | the position, with `[0]`, `[1]`, `[2]` |
  | `k.for_each_loop(f, fn)`, `k.for_each_coedge(loop, fn)` | a face's loops, and a loop's coedges in order |
  | `k.start_vert(c)`, `k.end_vert(c)`, `k.edge_of(c)`, `k.face_of(c)` | what a coedge runs between and belongs to |
  | `k.for_each_edge_at(v, fn)`, `k.edge_verts(e)` | a vertex's edges, and an edge's two vertices |
  | `k.for_each_radial(e, fn)` | an edge's coedges, one for each face there |
  | `k.faces.for_each_live(fn)`, also `verts` and `edges` | the row of each element: `topo::FaceRef(row)` |
  | `k.vert_id(v)`, `k.edge_id(e)`, `k.face_id(f)` | the id, which stays the same while the element lives |

- **Changing,** each call giving an `EditCode`:

  | Call | Does |
  |---|---|
  | `ed.make_vertex(point, id, &v)`, `ed.kill_vertex(v)` | adds a vertex, or removes one without edges |
  | `ed.make_edge(a, b)`, `ed.kill_edge(e)` | adds an edge, or removes one without faces |
  | `ed.make_face(verts, loop_sizes, id)`, `ed.kill_face(f)` | adds a face over edges that exist, or removes one and leaves its edges |
  | `ed.set_position(v, point)`, `ed.set_positions(verts, points)` | moves vertices |
  | `ed.split_edge(e, point, &v)`, `ed.join_edge(v)` | puts a vertex into an edge, or takes it out |
  | `ed.split_edges(cuts, &made)` | puts vertices into many edges, at fractions of their length |
  | `ed.split_face(f, a, b)`, `ed.join_faces(e)` | cuts a face from corner to corner, or joins the two at an edge |
  | `ed.flip_face(f)` | turns a face over |
  | `ed.set_may_cross(faces, true)` | lets [open sheets cross](scripting-geometry.md#sheets-that-cross), in the `txn` that makes them |
  | `ed.set_attr(group, row, column, bytes)` | writes a value, see [below](#values-on-elements) |

- **`split_edge` refuses a point that isn't *exactly* on the edge,** with the error `NotOnEdge`. Rounding makes that rare on a slanted edge.
  `split_edges` takes fractions instead and works on every straight edge: `const topo::EdgeCut cut[] = {{e, 0.5}};` is the middle.
- **Both parts get new ids** from `split_edge` and `split_face`. To keep an element's id, remove it and make it again with the id that it had.
- **`make_face`** refuses flags with projection bits (`ReservedFaceFlags`). To copy the flags of a face, clear them:
  `uint8_t(k.face_flags(f) & ~topo::face_flags::ProjAxisMask)`.

- **The headers say more:** `ubertopo/topo/edit/editor.h` and `ubertopo/topo/complex.h`. The commands in `ubertopo/dcc/complex_ops.h` are more examples.

### Refusing with your own words
Return a `Status` from `edit`. Check everything that you can before the first `txn`, so that nothing has to be taken back:

```cpp
return coredcc::Status::error(coredcc::StatusCode::InvalidArgument, "mytools.poke: the height must be more than 0");
```

The text is a `const char *`, so a `std::string` needs `.c_str()`, and `Status::message()` gives a `const char *` too.

### Flat faces
- **Every face has to be flat,** or the edit is refused with `NonPlanarFace`. Rounding is allowed: a millionth of the face's narrow side, at most 0.000025.
- **You can move the corners of a triangle without bending it.** For other faces, `ops::set_positions_split` moves vertices and splits the faces that would bend. See [Bending in a plugin](#bending-in-a-plugin).

### Values on elements
UVs and other values are columns of the groups `k.verts`, `k.edges`, `k.coedges` (a face's corners, where UVs are) and `k.faces`. An element that a
plugin makes has the defaults. This copies all values of one element to another of the same group:

```cpp
struct Values {
  std::vector<std::pair<uint32_t, std::vector<uint8_t>>> columns; // a column and its bytes

  template <typename Group> Values(const Group &group, uint32_t row)
  {
    using litestl::attr::ColumnFlags;
    for (uint32_t i = 0; i < group.column_count(); i++) {
      const auto &column = group.column(i);
      if (has_flag(column.flags(), ColumnFlags::Topo) || has_flag(column.flags(), ColumnFlags::Derived) ||
          has_flag(column.flags(), ColumnFlags::Temp) || group.name(i) == "pos") {
        continue; // what the editor writes itself
      }
      columns.emplace_back(i, std::vector<uint8_t>(column.elem_size()));
      column.get_bytes(row, columns.back().second.data());
    }
  }
  topo::EditCode write(topo::Editor<double> &ed, topo::Grp group, uint32_t row) const
  {
    for (const auto &[column, bytes] : columns) {
      if (const topo::EditCode c = ed.set_attr(group, row, column, bytes); c != topo::EditCode::Ok) {
        return c;
      }
    }
    return topo::EditCode::Ok;
  }
};
```

- **Read before you remove the element:** `const Values old(k.faces.group(), f.i);`. Then `old.write(ed, topo::Grp::Faces, made.i)`, where `made` is the
  `FaceRef` that `make_face` gives through its last argument, after `flags` and two hints: `(verts, sizes, id, 0, ident::kNoId, ident::kNoId, &made)`.
- **A corner's row** is its coedge's: `Values(k.coedges.group(), c.i)` and `topo::Grp::Coedges`. Walk the new face's loop to find its coedges.
- **To blend values,** such as UVs between two corners: `column.type().key` starts with `f32` for floats and `f64` for doubles.

### Ids and undo
- **Every new vertex and face needs an id.** Derive it from what the element was made of:
  `ident::derive_generator(k.face_id(f), "mytools.poke.side", uint64_t(i))`. The text names the place in your code, and the number tells several
  elements apart. Read the id before you remove the element.
- **Don't use random numbers or a counter.** Running it again after an undo then gives other keys.
- **You get the error `DuplicateId`** if two calls derive an id from the same things, because a live element already has that id.

### Checking the result
- **UberTopo checks the elements around everything that a `txn` touched.** It refuses and undoes an invalid change, and the error names an element.
  After `s.on_commit()` that happens once at the end, so the steps on the way needn't be valid.
- **Rebuild the regions at the end** if `regions_dirty` is set, as the example does. They say what is inside.
- **An open mesh is valid,** so a face that you forgot isn't refused. After the first tries, run `ubertopo.complex.validate`:
  `openEdgeCount` counts the edges with only one face, 0 for a closed solid, and `valid` and `issues` say whether the rest is sound.
- **Look at it** with `render`, and run `undo` and `redo` once.

## Bending in a plugin
Three functions of UberTopo cut and move a mesh as the script functions do. Call them in `s.txn`, with its `ed`. The pieces keep the values of their face. Each function gives an
`EditCode`, and changes nothing if that isn't `Ok`.

| Call | Does | Header |
|---|---|---|
| `ops::cut_bands<double>(ed, faces, cuts, bands)` | cuts faces into bands, so that there are corners where the shape should bend | `ubertopo/ops/bands.h` |
| `ops::set_positions_split<double>(ed, verts, points, split)` | moves vertices, and splits the faces that would bend, and only those | `ubertopo/ops/triangulate.h` |
| `ops::triangulate<double>(ed, faces, split)` | splits faces into triangles without moving anything | `ubertopo/ops/triangulate.h` |

- `faces`, `verts` and `points` are vectors of `topo::FaceRef`, `topo::VertRef` and `topo::Editor<double>::Point`.
- `cuts` is an `ops::BandCuts`: `along`, and `count` with `from` and `to`, or `at`. They mean the same as in
  [a script](scripting-geometry.md#bending-twisting-and-smoothing), but each place is a distance.
- `bands` is an `ops::CutBandsResult`. After a refusal its `message` says what is wrong, if it isn't empty.
- `split` is an `ops::TriangulateResult`: `face_ids` are the new faces, and `source_ids` the face that each came from. `bands.pieces` is one too.
- **Move all vertices in one call,** after the cuts, and collect them after the cuts too.
- Don't create your mesh with `projectable`, because you can't choose how such a mesh folds a bent face. A thin plate can also get much too thick. It can't
  be turned on later, and a plugin must not write it.

## A command that changes nothing
It isn't an `EditCommand`, so it has the five functions of every command itself. `measure.length` adds up the lengths of a complex's edges, and gives
the sum as an output.

- Set the flag `NoUndo` on every command that changes nothing, as the command above does.
- **A command that edits, but finds nothing to do in this run,** calls `ctx.setChangedNothing(true)` in its `exec` instead. The run succeeds, adds no
  undo step, and what could be redone still can be. Say it only when it is true: a change made all the same can't be undone.
  - In an `EditCommand`, let the session decide: `ctx.setChangedNothing(s.changed_nothing());` at the end of `edit`, after its last change.

```cpp
#include "coredcc/plugin/plugin.h"
#include "ubertopo/dcc/complex_ops.h"

#include <cmath>

namespace COREDCC_PLUGIN_NAMESPACE {

using namespace ubertopo;

struct Length {
  static constexpr const char *kLabel = "measure.length";

  coredcc::Status canRun(coredcc::Context &) const { return coredcc::Status(); }
  coredcc::Status exec(coredcc::Context &ctx)
  {
    const auto handle = dcc::EditCommand<double, Length>::block_input(ctx);
    if (!handle.ok()) {
      return handle.status();
    }
    const auto *block = dcc::complex_block<double>(*ctx.library(), *handle);
    if (!block) {
      return coredcc::Status::error(coredcc::StatusCode::InvalidArgument, "measure.length: the block is not a complex");
    }
    const topo::Complex<double> &k = block->complex();
    double sum = 0;
    k.edges.for_each_live([&](uint32_t e) {
      const auto ends = k.edge_verts(topo::EdgeRef(e));
      const auto a = k.pos(ends[0]), b = k.pos(ends[1]);
      sum += std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
    });
    return ctx.outputs()->set("length", coredcc::PropValue::ofFloat(sum));
  }
  void undo(coredcc::Context &) {}
  uint64_t byteSize() const { return sizeof(*this); }
  void discard() {}

  static coredcc::lbt::Struct<Length> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<Length>("measure::Length", sizeof(Length));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

coredcc::Status setup(coredcc::PluginSetup &p)
{
  using coredcc::PropertyDef;
  coredcc::CommandDef def("measure.length");
  def.uiName("Length of the Edges").description("Adds up the lengths of a complex's edges.");
  def.flags(coredcc::CommandFlags::NoUndo); // it changes nothing
  def.input(PropertyDef::pointerProp("block", coredcc::StructId()).access(coredcc::PropAccess::NotRemembered));
  def.output(PropertyDef::floatProp("length"));
  return p.command<Length>(std::move(def));
}

} // namespace COREDCC_PLUGIN_NAMESPACE

COREDCC_PLUGIN("measure", setup)
```

- **To change something other than a complex,** use `coredcc::getValue(ctx, path)` and `coredcc::setValue(ctx, path, value)` in `exec`. Keep the old
  value in the struct, write it back in `undo`, and leave out `NoUndo`.

## Plugins from a script of your own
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
- **`loadPlugin`, `removePlugin` and `plugins`** are coredcc's, unchanged. They throw `Busy` inside an `undoGroup`, and so in `script.run`, which is one.
- **A plugin can call** coredcc, litestl, UberTopo, the kit `render` (`renderkit/renderkit.h`) and what forgedcc's document has
  (`forgedcc/host/`). It can't use the renderer: Dawn's, Slang's and the renderer's own symbols aren't exported.

## Which builds have plugins
- **`native-clang` in RelWithDebInfo.** Any other build works as before: `plugins(ctx)` gives `supported: false` with the reason, and
  `buildPlugin` throws because there is no build description.
- **A build of forgedcc makes older plugins unusable,** also when nothing changed but the link. `loadPlugin` refuses them, and `buildPlugin`
  compiles them again.
- **Build forgedcc again after a change to its headers,** or `buildPlugin` refuses with "this header changed after forgedcc was built".
- **The file has to be called `forgedcc.node`.** Plugins are linked to that name, so a renamed copy can't load any.

## In the headless mode and the MCP server
- **The process that the client talks to compiles** (`source/forgedcc/ts/headless/plugins/compiler.ts`), and only then sends the worker the finished
  DLL. So the worker's time limit doesn't count the compiler, and cancelling a request can end it.
- **The text of `code`** is kept in `forgedcc.plugin-code/<hash of the text>/plugin.cc` beside the image. The same text always has the same file, so its
  build is found again. Texts that nobody used for 30 days are deleted.
- **The supervisor keeps the list of plugins** (`supervisor.ts`). A new worker loads them one by one before it opens the document. If it ends while it
  loads one, another is started without that one.
- **Kept builds of an older forgedcc aren't compiled again by themselves.** The source may have been edited since, so the client would silently get
  another version, and an unrelated request would wait for the new precompiled header. A notice asks for `plugin.load` instead.
- **While no document is open,** the worker holds the plugins in an empty one, since a plugin is loaded into a Runtime and each document has its own.

## Files beside the image
In `build/native-clang/source/forgedcc/RelWithDebInfo/`:

| File | What it is |
|---|---|
| `forgedcc.lib` | the import library that plugins are linked with |
| `forgedcc.plugin-host.json` | the build description: compiler, flags, include folders and hashes of the headers. It has paths of this machine, so don't commit or copy it |
| `forgedcc.plugin-code/` | the texts that clients gave as `code`. Deleting it is safe |
| `forgedcc.plugin-builds/` | the kept builds. coredcc deletes old ones there, so put nothing else in it. Deleting the folder is safe while no plugin is loaded |

## Times
All times here are from one machine, with an Intel Core Ultra 9 386H. They depend on the machine and on what else it does, so take them as a rough guide.

The plugin with the node [`mytools.fin`](plugins/graph-nodes.md#a-plugin-with-a-node), through the headless mode on 2026-12-31:

| | Time |
|---|---|
| The first plugin after a build of forgedcc | 3.9 s |
| A changed plugin | 0.4 to 0.8 s |
| A changed plugin with `optimize` | 0.6 s |

`tests/node/plugins/poke.cc`, one file with a command that edits a complex, on 2026-12-26 with 16 to 60% of the machine busy:

| | Time |
|---|---|
| The first plugin after a build of forgedcc, with the precompiled header | 9.4 s |
| A changed plugin | 1.8 to 2.2 s |
| A changed plugin with `optimize` | 5.7 s, and the first one 13.5 s |
| An unchanged plugin | 14 to 27 ms |
| Loading it | 2 to 6 ms, and about 0.3 MB of memory each time |

Through the headless mode, on the same day with 30 to 100% of the machine busy, as medians:

| | Time | Limit |
|---|---|---|
| `plugin.load` of an unchanged plugin (20 times) | 26 ms, at most 32 | 50 ms |
| `plugin.load` of a changed one (8 times) | 2.1 s, at most 2.3 | 6 s |
| A request that ends the worker, with the restart and two plugins (14 times) | 0.55 to 0.65 s | |
| The same without plugins | 0.49 to 0.55 s | |

- **The exports** (25,358 then, and 28,126 on 2026-12-31) don't make forgedcc start slower: 139.5 ms for a process that makes a document, and 139.3 ms without them (medians of 40 runs
  each, taking turns). `forgedcc.node` grew from 21.4 to 27.5 MB.
- **Each link of `forgedcc.node` takes about 1 s longer:** 0.7 s for the exports, and 0.5 s for coredcc's script that writes the build description.
  After CMake has written the build files again, the first link's script takes about 3 s.

## How forgedcc.node exports its symbols
`forgedcc_plugin_host` in `cmake/ForgedccPlugins.cmake` does this, called at the end of `source/forgedcc/CMakeLists.txt`.
- **A `.node` file is a CMake MODULE,** which `WINDOWS_EXPORT_ALL_SYMBOLS` doesn't work for. So the function does the same by hand: before each
  link, `cmake -E __create_def` lists the symbols of the object files in a `.def` file, and the link takes that and writes the import library.
- **The object files** are those of `forgedcc_host` and every static library that it links. A new library is included without a change here.
- **`LEAVE_OUT`** names the libraries whose symbols no plugin can use. A new library for the renderer belongs there.
- **An image can have 65,535 exports.** The build stops above 50,000.
