#pragma once

/* What the UV tests share (C4b stage 4a, docs/plans/2026-12-20-c4b-image-textures.md §6): UV layouts written to a
 * document's complex in C++, through UberTopo's test access, as no command makes one yet. Include directories: UberTopo's
 * tests/ and litestl's tests/. */

#include "forgedcc/host/host.h"

#include "dcc/dcc_test_access.h"
#include "ubertopo/uv/layout.h"

#include "coredcc/lib/library.h"

#include <cstring>
#include <functional>
#include <vector>

namespace uvtest {

namespace dcc = ubertopo::dcc;
namespace topo = ubertopo::topo;
namespace uv = ubertopo::uv;
using litestl::math::float2;
using Block = dcc::ComplexBlock<double>;

/** The complex block named @p name; null for none. Its const is the library's: writes go through mutable_editor. */
inline Block *blockNamed(forgedcc::Host &h, const char *name)
{
  Block *found = nullptr;
  h.context().library()->forEach([&](coredcc::BlockHandle, const coredcc::Datablock &d) {
    if (d.type() == dcc::complex_type<double>() && strcmp(d.name().c_str(), name) == 0) {
      found = const_cast<Block *>(static_cast<const Block *>(d.clientData()));
    }
  });
  return found;
}

/** The UV a layout gets at a coedge, whose start vertex is the corner. */
using UvOf = std::function<float2(const topo::Complex<double> &k, topo::CoedgeRef c)>;

/** Writes layout @p name at every coedge, made first if missing, as one more undo step. */
inline bool writeLayout(Block &b, const char *name, const UvOf &at)
{
  auto ed = dcc::test_access::mutable_editor(b);
  if (uv::create_layout(*ed, name) != topo::EditCode::Ok) {
    return false;
  }
  const topo::Complex<double> &k = b.complex();
  std::vector<uint32_t> rows;
  std::vector<float2> values;
  k.coedges.for_each_live([&](uint32_t c) {
    rows.push_back(c);
    values.push_back(at(k, topo::CoedgeRef(c)));
  });
  const auto column = uv::UvFamily::column_name<"coord">(name);
  const int at_column = k.coedges.group().index_of(std::string_view(column.c_str(), column.size()));
  return at_column >= 0 &&
         ed->set_attr_bulk(topo::Grp::Coedges, uint32_t(at_column), rows,
                           std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(values.data()),
                                                    values.size() * sizeof(float2))) == topo::EditCode::Ok;
}

/** An UvOf of the corner's place in the complex's own frame. */
inline UvOf byPosition(std::function<float2(double, double, double)> f)
{
  return [f](const topo::Complex<double> &k, topo::CoedgeRef c) {
    const auto p = ubertopo::geom::to_double3<double>(k.pos(k.start_vert(c)));
    return f(p[0], p[1], p[2]);
  };
}

} // namespace uvtest
