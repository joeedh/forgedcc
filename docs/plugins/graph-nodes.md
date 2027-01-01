# Nodes for procedural graphs in C++ plugins

A C++ plugin can have nodes for [procedural graphs](../scripting/procedural-graphs.md), with or without commands. A graph uses them like the nodes that
forgedcc has. Read [C++ plugins](../plugins.md) first: how to load a plugin, read the compiler's errors, and what no plugin may do.

## When to write a node
- **Look at the nodes that exist first.** `cdcc.nodeTypes(ctx, 'ubertopo.procedural')` lists them in a script, and
  `forgedcc.nodeTypeInfo(ctx, 'proc.extrude')` gives the inputs, outputs and parameters of one. Often a few of them together make the shape.
- **Write a node** for a shape or a calculation that they don't offer, if it should be made again when a value of the graph changes. Other nodes can use what it
  makes, and its faces have keys like all others.
- **Write a [command](../plugins.md#a-whole-plugin) instead** to change a mesh once. A command works on a mesh, and what it did stays in the document without
  the plugin.
- To show a document that uses the node, forgedcc needs the plugin. Without the plugin the document still opens, but the graph shows nothing. See [Documents and plugins](#documents-and-plugins).

## A plugin with a node
`mytools.fin` makes an upright triangular fin from three sizes and a material.

```cpp
#include "coredcc/plugin/plugin.h"
#include "ubertopo/dcc/plugin_nodes.h"
#include "ubertopo/shape/faces/shape_maker.h"
#include "ubertopo/shape/units.h"

namespace COREDCC_PLUGIN_NAMESPACE {

using namespace ubertopo;

// Numbers of the inputs, the parameters and the outputs, each in the order in which setup() adds them.
enum Input { kSpan, kHeight, kWidth };
enum Param { kMaterial };
enum Output { kShape };

// An upright fin: a triangle in the plane x, z that is kWidth thick.
void fin(proc::OpCall &call)
{
  const double span = call.number(kSpan), height = call.number(kHeight), width = call.number(kWidth);
  for (const int i : {kSpan, kHeight, kWidth}) {
    if (!(call.number(i) >= 0.01 && call.number(i) <= 1000)) {
      return call.fail("the sizes of a fin have to be from 0.01 to 1000 m", i);
    }
  }
  shape::ShapeMaker maker;
  const proc::PersistentId inside = call.make_id("inside");
  maker.add_space(inside, {}, {.name = "fin"});

  // two triangles: points 0 to 2 at y = 0, and 3 to 5 at y = width
  const double corners[3][2] = {{0, 0}, {span, 0}, {0, height}};
  for (int i = 0; i < 6; i++) {
    const auto steps = [](double metres) { return int32_t(shape::to_steps(metres)); };
    maker.point(call.make_id("point", i),
                {steps(corners[i % 3][0]), steps(i < 3 ? 0 : width), steps(corners[i % 3][1])});
  }
  // counter-clockwise when seen from outside
  const litestl::util::Vector<int> faces[] = {{0, 1, 2}, {3, 5, 4}, {0, 3, 4, 1}, {1, 4, 5, 2}, {2, 5, 3, 0}};
  const char *const names[] = {"side", "side", "bottom", "slope", "back"};
  for (int i = 0; i < 5; i++) {
    shape::FaceValues values;
    values.name = names[i];
    values.material = call.param(kMaterial).s;
    values.side[1] = inside; // side[0], the front, stays outside
    maker.add_face(call.make_id("face", i), {}, values, shape::one_loop(faces[i]));
  }
  proc::string why;
  proc::ObjectPtr made = maker.finish(why);
  if (!made) {
    return call.fail(why);
  }
  call.give(kShape, std::move(made));
}

coredcc::Status setup(coredcc::PluginSetup &p)
{
  return dcc::plugin_node(p, dcc::PluginNode("mytools.fin", fin)
                                 .input("span", "float", 4)
                                 .input("height", "float", 2.5)
                                 .input("width", "float", 0.3)
                                 .param("material", "string", "concrete")
                                 .output("shape", "shape"));
}

} // namespace COREDCC_PLUGIN_NAMESPACE
COREDCC_PLUGIN("mytools", setup)
```

- **The name** starts with the plugin's id and a dot: `mytools.fin`. The node's type in a graph is `proc.plugin.mytools.fin`.
- **`plugin_node`** adds one node. For several, write `CDCC_TRY(dcc::plugin_node(p, ...));` for each before the last `return`. A plugin can also have commands.
- The function refers to inputs, parameters and outputs by number. Each of the three counts from 0, in the order in which `setup` adds them.
  - `call.number(kSpan)` is the first input. If you move a line in `setup`, move the name in the `enum` too.
- **A link or a value gives an input.** A parameter has only a value. Prefer an input for whatever a graph could work out.
- **Inputs and parameters share their names,** so a node can't have both an input and a parameter `width`. The names `length` and `active` are taken.
- **A face's `name`** is what graphs and clicks call its `class`, such as `wall` or `roof`. The material is the name of one in the document.
- **The node `body.finish`** makes a closed body of the shape. If the faces leave a gap, its error names one of them.

## Using the node in a graph
Load the plugin with `plugin.load`. The result's `nodes` has each node's `type`, `inputs`, `outputs` and `params`. This script then makes an object that shows
the fin:

```ts
cdcc.run(ctx, 'ubertopo.generated.new', {name: 'Fin'}) // an object, its block and an empty graph
const graph = 'graphs["Fin"]'
const fin = cdcc.addGraphNode(ctx, graph, 'proc.plugin.mytools.fin')
const body = cdcc.addGraphNode(ctx, graph, 'proc.body.finish')
const output = cdcc.addGraphNode(ctx, graph, 'graph.output')
const socket = cdcc.addGraphInterface(ctx, graph, 'output', 'fin', 'proc.body')
cdcc.addGraphLink(ctx, graph, fin, 'shape', body, 'shape')
cdcc.addGraphLink(ctx, graph, body, 'body', output, '#' + socket)
cdcc.set(ctx, graph + '.nodes[#' + body + '].inputs.inside', 'solid') // or its spaces are rooms
cdcc.set(ctx, 'generated["Fin"].output', 'fin') // which output the object shows

const node = graph + '.nodes[#' + fin + ']'
cdcc.set(ctx, node + '.inputs.span', 5)
cdcc.set(ctx, node + '.params.material', 'brick')
forgedcc.updateGenerated(ctx) // run the graph
return {node, state: cdcc.get(ctx, 'generated["Fin"].state'), error: cdcc.get(ctx, 'generated["Fin"].error')}
```

- If all went well, the result has `state` set to `Ready` and an empty `error`. Then look at the object with `render`.
- **Set `inside` of `body.finish` to `solid`** for a thing that is filled with its material, such as a fin, a stair or a beam. The value it starts with, `empty`,
  makes every space a room: the cut view then shows the thing hollow, without a warning, and its underside isn't drawn. The plugin can't choose this.
- **The fin is grey, with a warning,** until the document has a material called `brick`. The node only gives the name.
- **The error of a failed node** is in `error`, with the node's name and the text that the function gave to `fail`.

## What the function may do
- **Give every output, or call `fail` and return.** `fail` doesn't return by itself. `call.fail("the text", kSpan)` also says which input is to blame.
  - The error then ends with the place that the value is from. `input span isn't linked to a node` means that the value was typed in, and is no second error.
- **Check the inputs first.** A graph can send any number, and an endless loop or a bad pointer ends forgedcc's process.
- **Equal inputs have to give equal outputs.** forgedcc keeps results and doesn't call the function again for the same values. So don't read files, the clock or
  global variables, and don't write global variables either. For random numbers, add an input `seed`.
- **Every point, face, space and row needs an id from `call.make_id`,** or one that came with an input. Any other id is an error.
  - Give it what tells the element apart: a word for the place in your code, and a number, as in `call.make_id("face", i)`.
  - The ids say which face is which after a change. So keep the words and numbers when you correct the function.
- **Points of a shape are whole steps** of 1/8192 m, about 0.12 mm. `shape::to_steps` turns metres into steps. A coordinate can be up to 8,192 m.
- List a face's corners counter-clockwise as seen from the face's front. Set `side[0]` for the space in front of the face, and `side[1]` for the space behind it. Leave a
  side unset if the outside is there.
- **Faces that meet along an edge need the same points on it.** If another face ends in the middle of the edge, both list that point too.
- If you call `maker.point` twice for one place, the second call returns the point that the first call made. So faces can ask for their corners by place.
- **A face with holes** gets a list of loops in place of `one_loop`: the outer one first, then the holes, which run clockwise.
- **A result that isn't finite,** such as NaN, is an error.

## Values that a node reads
Name the type of an input, a parameter or an output by a text. An unknown name is refused, and the error suggests others or lists all that fit.

| Type | Read it with |
|---|---|
| `float` | `call.number(input)`, `call.param(param).f[0]` |
| `int` | `call.input(input).value().i`, `call.param(param).i` |
| `bool` | `call.input(input).value().b`, `call.param(param).b` |
| `string` | `call.input(input).value().s`, `call.param(param).s`. Compare it as `proc::view(text) == "brick"` |
| `vec2`, `vec3`, `vec4` | `.f[0]`, `.f[1]` and so on, of the same two |
| an enum, such as `roof_kind` | `.i`, the place of the item: `gable` is 0, `hip` 1, `shed` 2. Its default is a name: `"hip"` |
| `profile`, `shape`, `coll` and the like | `call.object<shape::Profile>(input)`, with the class from the table below |
| a list in a parameter, such as `corner` | `const proc::Records rows = call.records(param);`, see below |

- **A list has `rows.size()` rows.** `rows.list->number(row, field)` reads a number, `whole` an int and `text` a text. Fields count from 0, in the order in which
  the result of `plugin.load` lists them. Return if `!rows`: `records` has then called `fail`. For the ids of what a row makes, use `call.make_id(rows.names[row])`.
- **An input with values has a default:** what `setup` gives, or else 0, false, an empty text or the first item. An input such as `profile` has none and needs a
  link.
- **`optional_input(name, type)`** can stay empty. Ask `call.given(input)` before you read it.
- **`structural_param`** is for a parameter that seldom changes and says what the node does, such as the name of a column. If in doubt, use `param`.

## What a node can make

| Type | What it is | Header, class and how to make one |
|---|---|---|
| `shape` | faces that enclose rooms or solid parts | `ubertopo/shape/faces/shape_maker.h`: `shape::ShapeMaker`. `shape::Shape` in `shape.h` beside it reads one |
| `profile` | an outline with holes, in metres | `ubertopo/shape/profile/profile.h`: `shape::Profile`, made by `shape::make_profile` |
| `coll` | a table: rows with ids, and columns with names | `ubertopo/proc/nodes/columns/column_call.h`: `proc::Collection`, made of `proc::Rows` and `proc::CellsBuilder` |
| `body` | a finished mesh | `ubertopo/shape/body/body.h`: `shape::Body`. Make a shape and link it to `body.finish` instead. That is simpler, and its errors are better |
| a number | | nothing more: `call.give_number(output, value)` |

For another type, look for its class in the folder of `ubertopo` that `plugin.info` gives.

This plugin has two nodes. `yard.polygon` makes a profile, and a table with a post at each corner. `yard.fence` reads a profile and a table of gates, and works
out how long the fence is without the gates.

```cpp
#include "coredcc/plugin/plugin.h"
#include "ubertopo/dcc/plugin_nodes.h"
#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/profile/profile.h"

#include <cmath>
#include <numbers>
#include <string>

namespace COREDCC_PLUGIN_NAMESPACE {

using namespace ubertopo;

void polygon(proc::OpCall &call)
{
  const int64_t count = call.input(0).value().i;
  const double radius = call.number(1);
  if (count < 3 || count > 100) {
    return call.fail("count has to be from 3 to 100", 0);
  }
  litestl::util::Vector<shape::Corner> corners;
  proc::Rows rows;
  proc::CellsBuilder x(proc::CellType::Float, int(count)), y(proc::CellType::Float, int(count));
  for (int64_t i = 0; i < count; i++) {
    const double angle = 2 * std::numbers::pi * double(i) / double(count);
    shape::Corner corner;
    corner.key = std::to_string(i).c_str(); // each corner needs a key of its own
    corner.id = call.make_id("corner", i);
    corner.x = radius * std::cos(angle);
    corner.y = radius * std::sin(angle);
    x.add_float(corner.x);
    y.add_float(corner.y);
    corners.append(corner);
    rows.add(call.make_id("post", i), ident::derive(ident::tag::ProcDraw, "yard.post", i));
  }
  proc::string why;
  proc::ObjectPtr outline = shape::make_profile(corners, why); // null if the corners are no outline
  const proc::CellsPtr xs = x.finish(why), ys = y.finish(why);
  if (!outline || !xs || !ys) {
    return call.fail(why);
  }
  proc::Collection posts(std::move(rows));
  posts.set("x", xs);
  posts.set("y", ys);
  call.give(0, std::move(outline));
  call.give(1, proc::make_object(std::move(posts)));
}

void fence(proc::OpCall &call)
{
  const auto &outline = call.object<shape::Profile>(0);
  double sum = 0;
  for (int i = 0; i < outline.size(); i++) {
    const int next = outline.next(i); // the next corner of the same ring
    sum += std::hypot(outline.x(next) - outline.x(i), outline.y(next) - outline.y(i));
  }
  if (call.given(1)) {
    const proc::Cells *widths = proc::number_column(call, 1, proc::view(call.param(0).s));
    if (!widths) {
      return; // number_column has called fail()
    }
    for (int row = 0; row < widths->size(); row++) {
      sum -= widths->as_float(row);
    }
  }
  call.give_number(0, sum);
}

coredcc::Status setup(coredcc::PluginSetup &p)
{
  CDCC_TRY(dcc::plugin_node(p, dcc::PluginNode("yard.polygon", polygon)
                                   .input("count", "int", 6)
                                   .input("radius", "float", 5)
                                   .output("outline", "profile")
                                   .output("posts", "coll")));
  return dcc::plugin_node(p, dcc::PluginNode("yard.fence", fence)
                                 .input("outline", "profile")
                                 .optional_input("gates", "coll")
                                 .structural_param("column", "string", "width")
                                 .output("metres", "float"));
}

} // namespace COREDCC_PLUGIN_NAMESPACE
COREDCC_PLUGIN("yard", setup)
```

- Random nodes draw from the second value of each row. Make it with `ident::derive` from words and numbers, and not from an id of `make_id`.
- **`number_column`** gives null and calls `fail` itself if the table has no such column with numbers.

## Changing a node
Load the corrected plugin with `plugin.load`, as for commands. Graphs in the open document get the new node at once, and run the next time that something shows
the document.

- **Values and links go by the names** of the inputs, parameters and outputs. What has the same name and still fits stays.
- **A new name is a new input.** The value and the link of the old name don't move to it. The same holds for a node: under another name it is another node, and
  graphs with the old one give an error.
- **A value without a place is ignored but not lost.** The block's `warnings` name it, for example `the value of input span (5) is ignored: the node has no such
  input`. It counts again when a version of the node has that input.
  - `document.summary` has these `warnings` in its list `generated`, and a script reads `generated["Fin"].warnings`.
- If you change a default, every node where nobody has set the value takes the new default.
- **Loading a plugin is no undo step.** Undo works across it, also for values that the new version has no place for.
- **Results of the old function aren't used any more.** The faces keep their keys if the names in `make_id` are the same.

## Documents and plugins
- **A document has only the names of the nodes' types,** with their values and links. It doesn't have the plugin or its source. So keep the source file with the
  document, and give `plugin.load` its `path`.
- forgedcc keeps a source that you sent as `code` only for a limited time. forgedcc deletes it once nobody has used it for 30 days.
- **Load the plugin before or after you open the document.** `document.open` lists the types that are missing in `missingNodeTypes`, with the number of nodes and the
  names of up to 10 graphs.
- You lose no data if you open the document without the plugin. The graph has the error `the node type proc.plugin.mytools.fin isn't registered`, and its objects show nothing. The nodes
  keep their values and links, also when the document is saved. Load the plugin, and the objects are back.

## When a node crashes
A command that crashes runs once. A graph runs in every request that shows the document, such as `document.summary` or `render`. So a node that crashes ends
forgedcc's process each time.

- **First load a corrected plugin with `plugin.load`, or take it away with `plugin.remove`.** These two run no graph. The error after the crash names the nodes
  that come from plugins.
- **Setting a value with `path.set` runs no graph either.** It helps if only that value makes the node crash.
- **After a crash the document is as it was** after the last successful request, but its undo history is gone.
- **After three crashes without a successful request between them,** a session of the headless mode ends. The MCP server goes on instead: it starts
  forgedcc's process again with the same document and the same plugins. The node then still crashes, so correct it first.
- **A new version can fail while it is put in place,** after all checks. That is rare. The version that was loaded before is then gone too, and the error says
  so. Load a plugin that works.
- forgedcc stops an endless loop when the request reaches its time limit, and then treats it like a crash.

## What a plugin can't have
- **No types, enums or lists of its own.** Its nodes use those that forgedcc has.
- **No steps that bring old values up to date.** If you rename an input, set its value again in each graph.
- **No nodes for other graphs,** such as those that drive values or the shading networks of materials.
