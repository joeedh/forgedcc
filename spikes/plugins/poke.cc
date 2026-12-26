/** \file
 * The spike's plugin: `spike.poke` puts a corner over the middle of each face given and makes the face a fan of triangles.
 * Scripts can't do this: no command adds a vertex. POKE_VERSION makes three plugins of it:
 *   1  the first;
 *   2  the same types with another layout, the corner on the other side, and one more input;
 *   3  as 2, in a namespace of its own;
 *   4  as 1, in a namespace of its own, and it adds a column to the faces. */
#include "plugin.h"

#include "ubertopo/dcc/complex_ops.h"

#include <vector>

#if POKE_VERSION == 3
#  define POKE_NS poke3
#elif POKE_VERSION == 4
#  define POKE_NS poke4
#else
#  define POKE_NS poke
#endif
#define POKE_NEW (POKE_VERSION == 2 || POKE_VERSION == 3)

namespace POKE_NS {

using namespace ubertopo;
using topo::EditCode;

template <geom::CoordType C> struct Poke : dcc::EditCommand<C, Poke<C>> {
  using Base = dcc::EditCommand<C, Poke<C>>;
  using Point = typename topo::Editor<C>::Point;
  static constexpr const char *kLabel = "spike.poke";
#if POKE_NEW
  double pad[64] = {}; /* another size than version 1 */
#endif

  coredcc::Result<coredcc::BlockHandle> target(coredcc::Context &ctx) const
  {
    return Base::block_input(ctx);
  }

  void undo(coredcc::Context &ctx)
  {
    forgedcc::spike::undos++;
    Base::undo(ctx);
  }

  coredcc::Status edit(dcc::EditSession<C> &s, coredcc::Context &ctx)
  {
    const coredcc::PropertyBag &in = *ctx.inputs();
    const dcc::ComplexBlock<C> &b = *dcc::complex_block<C>(*ctx.library(), *target(ctx));
    const coredcc::Result<std::vector<uint32_t>> rows = dcc::read_elements<C>(kLabel, in, b, topo::Grp::Faces);
    CDCC_TRY(rows.status());
    double height = in.get("height")->asFloat();
#if POKE_NEW
    height = -height * in.get("scale")->asFloat();
#endif
#if POKE_VERSION == 4
    if (EditCode c = s.editor().template ensure_column<litestl::attr::Column<float>>(topo::Grp::Faces, "spike.mark"); c != EditCode::Ok) {
      return s.refusal(c);
    }
    s.adopt(s.editor().top_id());
#endif
    const ops::OpIssue none;
    CDCC_TRY(dcc::ops_detail::run_op(s, kLabel, "poke", none, [&](topo::Editor<C> &ed) {
      for (const uint32_t f : *rows) {
        if (const EditCode c = poke(ed, topo::FaceRef(f), height); c != EditCode::Ok) {
          return c;
        }
      }
      return EditCode::Ok;
    }));
    return ctx.outputs()->set("version", coredcc::PropValue::ofInt(int64_t(s.complex().version())));
  }

  static coredcc::lbt::Struct<Poke> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<Poke>("spike::Poke", sizeof(Poke));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }

private:
  static EditCode poke(topo::Editor<C> &ed, topo::FaceRef f, double height)
  {
    const topo::Complex<C> &k = ed.complex();
    std::vector<topo::VertRef> vs;
    k.for_each_loop(f, [&](topo::LoopRef l) {
      k.for_each_coedge(l, [&](topo::CoedgeRef c) { vs.push_back(k.start_vert(c)); });
    });
    Point mid{}, normal{};
    for (size_t i = 0; i < vs.size(); i++) {
      const Point a = k.pos(vs[i]), b = k.pos(vs[(i + 1) % vs.size()]);
      for (int c = 0; c < 3; c++) {
        mid[c] += a[c] / double(vs.size());
        normal[c] += a[(c + 1) % 3] * b[(c + 2) % 3] - a[(c + 2) % 3] * b[(c + 1) % 3];
      }
    }
    const double len = std::sqrt(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
    for (int c = 0; c < 3; c++) {
      mid[c] += normal[c] / len * height;
    }
    const ident::PersistentId was = k.face_id(f);
    topo::VertRef top;
    if (const EditCode c = ed.kill_face(f); c != EditCode::Ok) {
      return c;
    }
    if (const EditCode c = ed.make_vertex(mid, ident::derive_generator(was, "spike.poke.top"), &top); c != EditCode::Ok) {
      return c;
    }
    for (const topo::VertRef v : vs) {
      if (const EditCode c = ed.make_edge(v, top); c != EditCode::Ok) {
        return c;
      }
    }
    const uint32_t three = 3;
    for (size_t i = 0; i < vs.size(); i++) {
      const topo::VertRef t[3] = {vs[i], vs[(i + 1) % vs.size()], top};
      const ident::PersistentId id = ident::derive_generator(was, "spike.poke.side", uint64_t(i));
      if (const EditCode c = ed.make_face(t, std::span<const uint32_t>(&three, 1), id); c != EditCode::Ok) {
        return c;
      }
    }
    return EditCode::Ok;
  }
};

coredcc::Status add(coredcc::Runtime &rt, int load)
{
  using coredcc::PropAccess;
  using coredcc::PropertyDef;
  coredcc::CommandDef d("spike.poke");
  d.uiName("Poke").description("Makes each face a fan of triangles round a corner over its middle.");
  d.input(PropertyDef::pointerProp("block", coredcc::StructId()).access(PropAccess::NotRemembered));
  dcc::add_element_inputs(d);
  d.input(PropertyDef::floatProp("height").defaultValue(coredcc::PropValue::ofFloat(0.5)));
#if POKE_NEW
  d.input(PropertyDef::floatProp("scale").defaultValue(coredcc::PropValue::ofFloat(1)));
#endif
  d.output(PropertyDef::intProp("version"));
  return forgedcc::spike::putCommand<Poke<double>>(rt, load, std::move(d));
}

} // namespace POKE_NS

FORGEDCC_PLUGIN(POKE_NS::add)
