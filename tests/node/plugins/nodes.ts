/** Sources of C++ plugins with nodes for procedural graphs. The first is the example in UberTopo's plugin_nodes.h, by its text. */
import assert from 'node:assert/strict'
import {readFileSync} from 'node:fs'
import {join} from 'node:path'

import {crash, small} from './sources.ts'

const header = join(process.env.FORGEDCC_ROOT as string, 'extern/UberTopo/source/ubertopo/dcc/plugin_nodes.h')

/** The whole plugin in the first comment of the header: from its first include to COREDCC_PLUGIN. */
function example(): string {
  const lines = readFileSync(header, 'utf8').split(/\r?\n/)
  const code = lines.map((line) => /^ \*(?:     (.*))?$/.exec(line)?.[1] ?? '')
  const [first, last] = ['#include "coredcc/plugin/plugin.h"', 'COREDCC_PLUGIN('].map((start) => code.findIndex((line) => line.startsWith(start)))
  assert.ok(first > 0 && last > first, 'the header has a whole plugin')
  return code.slice(first, last + 1).join('\n') + '\n'
}

/** The plugin `mytools` with the node `mytools.fin`: an upright triangle, by default 4 m wide, 2.5 m high and 0.3 m thick. */
export const fin = example()

function changed(text: string, ...changes: [from: string, to: string][]): string {
  for (const [from, to] of changes) {
    assert.equal(text.split(from).length, 2, `the example has this once: ${from}`)
    text = text.replace(from, () => to)
  }
  return text
}

const sizes = 'const double span = call.number(kSpan), height = call.number(kHeight), width = call.number(kWidth);'

/** The same sockets and another shape: it is twice as high. One that is more than 900 m wide ends the process. */
export const highFin = changed(fin, [
  sizes,
  `const double span = call.number(kSpan), height = 2 * call.number(kHeight), width = call.number(kWidth);
  if (span > 900) { ${crash} }`,
])

/** Other sockets: `span` is as it was, `height` is gone, `width` is a parameter now, and there is a new input. */
export const otherFin = changed(
  fin,
  ['enum Input { kSpan, kHeight, kWidth };', 'enum Input { kSpan, kRise };'],
  ['enum Param { kMaterial };', 'enum Param { kMaterial, kWidth };'],
  [sizes, 'const double span = call.number(kSpan), height = call.number(kRise), width = call.param(kWidth).f[0];'],
  ['for (const int i : {kSpan, kHeight, kWidth})', 'for (const int i : {kSpan, kRise})'],
  ['.input("height", "float", 2.5)', '.input("rise", "float", 1)'],
  ['.input("width", "float", 0.3)', ''],
  ['.param("material", "string", "concrete")', '.param("material", "string", "concrete").param("width", "float", 0.5)']
)

/** The plugin `levels` with the node `levels.rise`, which gives twice its input `x`. It has a socket of every sort. */
export const levels = `#include "coredcc/plugin/plugin.h"
#include "ubertopo/dcc/plugin_nodes.h"

namespace COREDCC_PLUGIN_NAMESPACE {

using namespace ubertopo;

void rise(proc::OpCall &call)
{
  call.give_number(0, 2 * call.number(0));
}

coredcc::Status setup(coredcc::PluginSetup &p)
{
  return dcc::plugin_node(p, dcc::PluginNode("levels.rise", rise)
                                 .input("x", "float", 1.25)
                                 .input("kind", "roof_kind", "hip")
                                 .optional_input("outline", "shape")
                                 .param("rows", "text_number")
                                 .structural_param("name", "string", "level")
                                 .output("value", "float"));
}

} // namespace COREDCC_PLUGIN_NAMESPACE
COREDCC_PLUGIN("levels", setup)
`

/**
 * A plugin whose checks find nothing wrong, and that fails when it is put in place. coredcc then has no version of it. It
 * takes a kind of part that no library has, since those of UberTopo find every mistake before.
 */
export const failsLate = (id: string) =>
  small(id, {
    before: `} // namespace COREDCC_PLUGIN_NAMESPACE
namespace late {
class Part : public coredcc::PluginPart {
public:
  static constexpr const char *kPartName = "late.parts";
  std::vector<std::string> items() const override { return {"late"}; }
  coredcc::Status checkApply(const coredcc::PluginPartContext &, const coredcc::PluginPart *) override { return coredcc::Status(); }
  coredcc::Status apply(const coredcc::PluginPartContext &, const coredcc::PluginPart *) override
  {
    return coredcc::Status::error(coredcc::StatusCode::Internal, "this part never works");
  }
  bool isThere(const coredcc::PluginPartContext &) const override { return false; }
  coredcc::Status checkRemove(const coredcc::PluginPartContext &) const override { return coredcc::Status(); }
  void remove(const coredcc::PluginPartContext &) override {}
};
} // namespace late
namespace COREDCC_PLUGIN_NAMESPACE {`,
    setup: 'CDCC_TRY(p.part<late::Part>().status());',
  })

/** Makes the object and the block "Fin", which show what the node `mytools.fin` makes. Returns the path of that node. */
export const MAKE_FIN = `
  cdcc.run(ctx, 'ubertopo.generated.new', {name: 'Fin'})
  const path = 'graphs["Fin"]'
  const fin = cdcc.addGraphNode(ctx, path, 'proc.plugin.mytools.fin')
  const body = cdcc.addGraphNode(ctx, path, 'proc.body.finish')
  cdcc.addGraphLink(ctx, path, fin, 'shape', body, 'shape')
  const output = cdcc.addGraphNode(ctx, path, 'graph.output')
  cdcc.addGraphLink(ctx, path, body, 'body', output, '#' + cdcc.addGraphInterface(ctx, path, 'output', 'fin', 'proc.body'))
  cdcc.set(ctx, 'generated["Fin"].output', 'fin')
  return path + '.nodes[#' + fin + ']'`
