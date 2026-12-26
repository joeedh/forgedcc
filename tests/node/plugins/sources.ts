/** Sources of small C++ plugins for the tests of the headless mode and the MCP server, which compile fast. */

/** Code that ends the process, as a wrong pointer does. */
export const crash = '*(volatile int *)nullptr = 0;'

/** A path as a text in C++. */
export const quoted = (path: string) => JSON.stringify(path.replaceAll('\\', '/'))

export interface SmallOptions {
  /** Runs in the command, which has `x`. */
  exec?: string
  /** Runs when the plugin is loaded. */
  setup?: string
  /** Stands before the command's class. */
  before?: string
}

/** A plugin with the command `<id>.twice`, which gives `y`, twice the input `x`. */
export const small = (id: string, {exec = '', setup = '', before = ''}: SmallOptions = {}) => `#include "coredcc/plugin/plugin.h"

#include <cstdio>
#include <cstdlib>

namespace COREDCC_PLUGIN_NAMESPACE {

using namespace coredcc;

inline bool exists(const char *path)
{
  std::FILE *file = std::fopen(path, "rb");
  return file && std::fclose(file) == 0;
}
${before}
struct Twice {
  Status canRun(Context &) const { return Status(); }
  Status exec(Context &ctx)
  {
    const double x = ctx.inputs()->get("x")->asFloat();
    ${exec}
    return ctx.outputs()->set("y", PropValue::ofFloat(2 * x));
  }
  void undo(Context &) {}
  uint64_t byteSize() const { return sizeof(*this); }
  void discard() {}
  static lbt::Struct<Twice> *defineBindings()
  {
    auto *st = new lbt::Struct<Twice>("Twice", sizeof(Twice));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

Status setup(PluginSetup &p)
{
  ${setup}
  return p.command<Twice>(CommandDef("${id}.twice").uiName("Twice")
                              .input(PropertyDef::floatProp("x").defaultValue(PropValue::ofFloat(1)))
                              .output(PropertyDef::floatProp("y")));
}

} // namespace COREDCC_PLUGIN_NAMESPACE

COREDCC_PLUGIN("${id}", setup)
`

/**
 * What takes the compiler a while: @p parts times about 0.25 s on a fast machine. The compiler works it out itself, so
 * nothing else has to be waited for, and it ends even if a test forgets it.
 */
export const slow = (parts: number) => `
template <int N> struct Slow {
  static constexpr unsigned part()
  {
    unsigned x = N;
    for (int i = 0; i < 250000; i++) {
      x = x * 1664525u + 1013904223u;
    }
    return x;
  }
  static constexpr unsigned value = part() ^ Slow<N - 1>::value;
};
template <> struct Slow<0> {
  static constexpr unsigned value = 0;
};
static_assert(Slow<${parts}>::value != 1);
`
