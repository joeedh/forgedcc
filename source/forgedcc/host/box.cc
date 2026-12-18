/* forgedcc::addBox and addSolid (host.h): a complex through UberTopo's public Builder, and its object in the scene.
 * Spike and test code for S3, C2 and C5; UberTopo's own primitives replace it (strategy §7). */
#include "forgedcc/host/host.h"

#include "coredcc/command/executor.h"
#include "coredcc/lib/library.h"
#include "coredcc/scene/commands.h"

#include "ubertopo/dcc/complex_api.h"
#include "ubertopo/ident/id.h"
#include "ubertopo/topo/builder.h"
#include "ubertopo/topo/regions.h"

#include <array>
#include <string>
#include <vector>

namespace forgedcc {

using namespace coredcc;
namespace topo = ubertopo::topo;
namespace ident = ubertopo::ident;
namespace dcc = ubertopo::dcc;

Status addBox(Host &h, const litestl::util::string &name, double size)
{
  return addBoxAt(h, name, size, 0.0, 0.0, 0.0);
}

namespace {

/* The complex @p b builds, framed at (x, y, z), as a block named @p name, and its object. */
Status addBuilt(Host &h, std::string_view nm, topo::Builder<double> &b, double x, double y, double z)
{
  topo::Complex<double> k;
  topo::BuildReport br;
  if (!b.build(k, br) || !br.ok()) {
    return Status::error(StatusCode::Internal, "the box's complex didn't build");
  }
  k.frame.origin = litestl::math::double3(x, y, z);
  topo::RegionReport rr;
  if (!topo::build_regions(k, rr)) {
    return Status::error(StatusCode::Internal, "the box's regions didn't build");
  }
  /* The column the datapath's `weight` reads; it must exist before the block is made. */
  k.faces.group().template ensure<litestl::attr::Column<float>>(dcc::kFaceWeightColumn, 0.0f);

  Library &lib = *h.context().library();
  Result<BlockHandle> blk = dcc::create_complex_block<double>(lib, nm, std::move(k));
  if (!blk.ok()) {
    return blk.status();
  }
  lib.setFlag(*blk, BlockFlags::Root, true);

  /* Its object, placed at the frame's origin by UberTopo's command (OQ-S3). */
  Context &ctx = h.context();
  const CommandDef *def = ctx.runtime().ext<CommandRegistry>().find(dcc::kComplexNewObjectCommand);
  if (def == nullptr) {
    return Status::error(StatusCode::FailedPrecondition, "ubertopo.complex.newObject isn't registered");
  }
  PropertyBag in = def->newInputs();
  CDCC_TRY(in.set("name", PropValue::ofString(nm)));
  CDCC_TRY(in.set("data", coredcc::detail::pointerTo(lib, *blk)));
  return ctx.executor()->run(ctx, *def, std::move(in)).status();
}

} // namespace

Status addBoxAt(Host &h, const litestl::util::string &name, double size, double x, double y, double z)
{
  if (!(size > 0)) {
    return Status::error(StatusCode::InvalidArgument, "a box's size must be positive");
  }
  const std::string_view nm(name.c_str());
  const ident::PersistentId root = ident::derive(ident::tag::GeneratorEmit, std::string_view("forgedcc.box"), nm);

  topo::Builder<double> b;
  std::array<uint32_t, 8> v{};
  for (int i = 0; i < 8; i++) {
    const int cx = i & 1, cy = (i >> 1) & 1, cz = (i >> 2) & 1;
    v[i] = b.vertex(ident::derive_generator(root, "v", cx, cy, cz), {cx * size, cy * size, cz * size});
  }
  /* Corner index bits are x | y << 1 | z << 2; each loop is counter-clockwise from outside. */
  const std::array<std::array<int, 4>, 6> faces = {{
      {0, 2, 3, 1}, /* -z */
      {4, 5, 7, 6}, /* +z */
      {0, 1, 5, 4}, /* -y */
      {2, 6, 7, 3}, /* +y */
      {0, 4, 6, 2}, /* -x */
      {1, 3, 7, 5}, /* +x */
  }};
  for (int f = 0; f < 6; f++) {
    const std::array<uint32_t, 4> keys = {v[faces[f][0]], v[faces[f][1]], v[faces[f][2]], v[faces[f][3]]};
    const uint32_t sizes[] = {4};
    b.face(ident::derive_generator(root, "f", f), keys, sizes);
  }
  return addBuilt(h, nm, b, x, y, z);
}

Status addSolid(Host &h, const litestl::util::string &name, const litestl::util::Vector<double> &xyz,
                const litestl::util::Vector<uint32_t> &loops, const litestl::util::Vector<uint32_t> &sizes, double x,
                double y, double z)
{
  const std::string_view nm(name.c_str());
  const ident::PersistentId root = ident::derive(ident::tag::GeneratorEmit, std::string_view("forgedcc.solid"), nm);
  topo::Builder<double> b;
  std::vector<uint32_t> v;
  for (int i = 0; i + 2 < int(xyz.size()); i += 3) {
    v.push_back(b.vertex(ident::derive_generator(root, "v", i / 3), {xyz[i], xyz[i + 1], xyz[i + 2]}));
  }
  uint32_t at = 0;
  for (int f = 0; f < int(sizes.size()); f++) {
    std::vector<uint32_t> keys;
    for (uint32_t i = 0; i < sizes[f]; i++) {
      if (at + i >= uint32_t(loops.size()) || loops[int(at + i)] >= uint32_t(v.size())) {
        return Status::error(StatusCode::InvalidArgument, "a solid's face names a vertex it doesn't have");
      }
      keys.push_back(v[loops[int(at + i)]]);
    }
    at += sizes[f];
    const uint32_t one[] = {sizes[f]};
    b.face(ident::derive_generator(root, "f", f), keys, one);
  }
  return addBuilt(h, nm, b, x, y, z);
}

} // namespace forgedcc
