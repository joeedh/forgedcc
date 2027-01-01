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

/** A plugin with the command `leaves.add`, which adds two cards that cross to a complex, allowed to with `crossing`. */
export const leaves = `#include "coredcc/plugin/plugin.h"
#include "ubertopo/dcc/complex_ops.h"

namespace COREDCC_PLUGIN_NAMESPACE {

using namespace ubertopo;
using topo::EditCode;

struct Leaves : dcc::EditCommand<double, Leaves> {
  static constexpr const char *kLabel = "leaves.add";

  coredcc::Result<coredcc::BlockHandle> target(coredcc::Context &ctx) const { return block_input(ctx); }

  coredcc::Status edit(dcc::EditSession<double> &s, coredcc::Context &ctx)
  {
    const bool crossing = ctx.inputs()->get("crossing")->asBool();
    s.on_commit();
    const coredcc::Status done = s.txn("leaves", [&](topo::Editor<double> &ed) {
      const ident::PersistentId from = ed.complex().face_id(topo::FaceRef(0));
      topo::FaceRef faces[2];
      for (int i = 0; i < 2; i++) {
        topo::VertRef v[4];
        for (int j = 0; j < 4; j++) {
          const double side = j == 0 || j == 3 ? -1 : 1;
          const topo::Editor<double>::Point at{5 + (i == 0 ? side : 0), i == 0 ? 0 : side, j < 2 ? 0.0 : 2.0};
          if (EditCode e = ed.make_vertex(at, ident::derive_generator(from, "leaves.corner", uint64_t(4 * i + j)), &v[j]); e != EditCode::Ok) {
            return e;
          }
        }
        for (int j = 0; j < 4; j++) {
          if (EditCode e = ed.make_edge(v[j], v[(j + 1) % 4]); e != EditCode::Ok) {
            return e;
          }
        }
        const uint32_t four = 4;
        const ident::PersistentId id = ident::derive_generator(from, "leaves.face", uint64_t(i));
        if (EditCode e = ed.make_face(v, {&four, 1}, id, 0, ident::kNoId, ident::kNoId, &faces[i]); e != EditCode::Ok) {
          return e;
        }
      }
      return crossing ? ed.set_may_cross(faces, true) : EditCode::Ok;
    });
    return done.ok() && s.complex().regions_dirty ? s.rebuild_regions() : done;
  }

  static coredcc::lbt::Struct<Leaves> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<Leaves>("Leaves", sizeof(Leaves));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }
};

coredcc::Status setup(coredcc::PluginSetup &p)
{
  using coredcc::PropertyDef;
  return p.command<Leaves>(coredcc::CommandDef("leaves.add")
                               .uiName("Leaves")
                               .input(PropertyDef::pointerProp("block", coredcc::StructId()).access(coredcc::PropAccess::NotRemembered))
                               .input(PropertyDef::boolProp("crossing")));
}

} // namespace COREDCC_PLUGIN_NAMESPACE

COREDCC_PLUGIN("leaves", setup)
`

/**
 * C++ that takes about 0.25 s to compile per part in @p parts, on a fast machine. The delay comes from compile-time
 * evaluation, so a test waits on nothing but the compiler, and the compile finishes even if the test forgets it.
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
