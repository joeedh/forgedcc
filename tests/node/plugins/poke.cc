/* The plugin of plugin.test.ts, which writes a copy of this file with another VERSION for each of its cases. It puts a corner
 * over the middle of each face it is given and makes the face a fan of triangles, as the example in UberTopo's docs/plugins.md:
 *   1  the first version;
 *   2  another object size, a new input `scale`, the corner on the other side, and no command mytools.area;
 *   3  as 1, and it adds a column to the faces;
 *   4  as 1, with an error. */
#define VERSION 1

#include "coredcc/plugin/plugin.h"
#include "renderkit/renderkit.h"
#include "ubertopo/dcc/complex_ops.h"

#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

namespace COREDCC_PLUGIN_NAMESPACE {

using namespace ubertopo;
using coredcc::PropertyDef;
using topo::EditCode;

/* Tells the test whose code ran: its process sees the variable change. */
void note(const char *what)
{
  const char *before = std::getenv("FORGEDCC_POKE_CALLS");
  const std::string calls = std::string(before ? before : "") + what + std::to_string(VERSION) + " ";
  _putenv_s("FORGEDCC_POKE_CALLS", calls.c_str());
}

struct Poke : dcc::EditCommand<double, Poke> {
  static constexpr const char *kLabel = "mytools.poke";
#if VERSION == 2
  double more[64] = {};
#endif

  coredcc::Result<coredcc::BlockHandle> target(coredcc::Context &ctx) const
  {
    return block_input(ctx);
  }
  void undo(coredcc::Context &ctx)
  {
    note("undo");
    EditCommand::undo(ctx);
  }
  coredcc::Status redo(coredcc::Context &ctx)
  {
    note("redo");
    return EditCommand::redo(ctx);
  }

  coredcc::Status edit(dcc::EditSession<double> &s, coredcc::Context &ctx)
  {
    const coredcc::PropertyBag &in = *ctx.inputs();
    const auto &block = *dcc::complex_block<double>(*ctx.library(), *target(ctx));
    const auto faces = dcc::read_elements<double>(kLabel, in, block, topo::Grp::Faces);
    if (!faces.ok()) {
      return faces.status();
    }
    double height = in.get("height")->asFloat();
#if VERSION == 2
    height *= -in.get("scale")->asFloat();
#elif VERSION == 3
    using Mark = litestl::attr::Column<float>;
    if (const EditCode c = s.editor().ensure_column<Mark>(topo::Grp::Faces, "mytools.mark"); c != EditCode::Ok) {
      return s.refusal(c);
    }
    s.adopt(s.editor().top_id());
#elif VERSION == 4
    height = nothing;
#endif
    s.on_commit();
    const coredcc::Status done = s.txn("poke", [&](topo::Editor<double> &ed) {
      if (height == 0) {
        return EditCode::Ok; // nothing to do
      }
      for (const uint32_t f : *faces) {
        if (const EditCode c = poke(ed, topo::FaceRef(f), height); c != EditCode::Ok) {
          return c;
        }
      }
      return EditCode::Ok;
    });
    const coredcc::Status rebuilt = done.ok() && s.complex().regions_dirty ? s.rebuild_regions() : done;
    ctx.setChangedNothing(s.changed_nothing());
    return rebuilt;
  }

  static EditCode poke(topo::Editor<double> &ed, topo::FaceRef f, double height)
  {
    const topo::Complex<double> &k = ed.complex();
    std::vector<topo::VertRef> corners;
    k.for_each_loop(f, [&](topo::LoopRef l) {
      k.for_each_coedge(l, [&](topo::CoedgeRef c) { corners.push_back(k.start_vert(c)); });
    });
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

/* Links to a kit of forgedcc's: the area of a light that is width by height. */
struct Area {
  coredcc::Status canRun(coredcc::Context &) const
  {
    return coredcc::Status();
  }
  coredcc::Status exec(coredcc::Context &ctx)
  {
    renderkit::Light light;
    light.kind = int32_t(renderkit::LightKind::Area);
    light.width = float(ctx.inputs()->get("width")->asFloat());
    light.height = float(ctx.inputs()->get("height")->asFloat());
    return ctx.outputs()->set("area", coredcc::PropValue::ofFloat(renderkit::lightArea(light)));
  }
  void undo(coredcc::Context &) {}
  uint64_t byteSize() const
  {
    return sizeof(*this);
  }
  void discard() {}
  static coredcc::lbt::Struct<Area> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<Area>("mytools::Area", sizeof(Area));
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
  coredcc::CommandDef def("mytools.poke");
  def.uiName("Poke").description("Makes each face a fan of triangles round a corner over its middle.");
  def.input(PropertyDef::pointerProp("block", coredcc::StructId()).access(coredcc::PropAccess::NotRemembered));
  dcc::add_element_inputs(def);
  def.input(PropertyDef::floatProp("height").defaultValue(coredcc::PropValue::ofFloat(0.5)));
#if VERSION == 2
  def.input(PropertyDef::floatProp("scale").defaultValue(coredcc::PropValue::ofFloat(1)));
  return p.command<Poke>(std::move(def));
#else
  coredcc::CommandDef area("mytools.area");
  area.uiName("Area of a Panel").description("The area of a rectangular light.");
  area.input(PropertyDef::floatProp("width")).input(PropertyDef::floatProp("height")).output(PropertyDef::floatProp("area"));
  p.command<Area>(std::move(area)).ignore(); /* PluginSetup keeps the error */
  return p.command<Poke>(std::move(def));
#endif
}

} // namespace COREDCC_PLUGIN_NAMESPACE

COREDCC_PLUGIN("mytools", setup)
