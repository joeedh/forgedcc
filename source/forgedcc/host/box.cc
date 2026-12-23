/* forgedcc::addBox and addSolid (host.h): a complex and its object through UberTopo's `ubertopo.complex.make`.
 * Spike and test code for S3, C2 and C5. They keep the ids they always derived, so the rows, edge directions and
 * pictures of the tests that use them don't change (docs/plans/2026-12-22-script-geometry.md §3.7). */
#include "forgedcc/host/host.h"

#include "coredcc/bind/foreign_command.h"
#include "coredcc/command/executor.h"

#include "ubertopo/dcc/complex_api.h"
#include "ubertopo/ident/id.h"

#include <array>
#include <span>
#include <string>
#include <vector>

namespace forgedcc {

using namespace coredcc;
namespace ident = ubertopo::ident;
namespace dcc = ubertopo::dcc;

Status addBox(Host &h, const litestl::util::string &name, double size)
{
  return addBoxAt(h, name, size, 0.0, 0.0, 0.0);
}

namespace {

template <class T> Result<PropValue> bytesOf(std::span<const T> v)
{
  return PropValue::makeBytes(std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(v.data()), v.size_bytes()));
}

Result<PropValue> idsOf(const std::vector<ident::PersistentId> &ids)
{
  std::vector<uint8_t> b(ids.size() * 16);
  for (size_t i = 0; i < ids.size(); i++) {
    dcc::views_detail::put_id(b.data() + 16 * i, ids[i]);
  }
  return bytesOf(std::span<const uint8_t>(b));
}

/* `ubertopo.complex.make` with explicit ids, framed at (x, y, z), as one undoable step (a sub-command inside an exec). */
Status make(Host &h, std::string_view nm, std::span<const double> xyz, std::span<const uint32_t> loops,
            std::span<const uint32_t> sizes, const std::vector<ident::PersistentId> &vertIds,
            const std::vector<ident::PersistentId> &faceIds, double x, double y, double z)
{
  Context &ctx = h.context();
  const CommandDef *def = ctx.runtime().ext<CommandRegistry>().find(dcc::kComplexMakeCommand);
  if (def == nullptr) {
    return Status::error(StatusCode::FailedPrecondition, "ubertopo.complex.make isn't registered");
  }
  PropertyBag in = def->newInputs();
  const std::pair<const char *, Result<PropValue>> arrays[] = {
      {"positions", bytesOf(xyz)},  {"loops", bytesOf(loops)},  {"loopSizes", bytesOf(sizes)},
      {"vertIds", idsOf(vertIds)},  {"faceIds", idsOf(faceIds)},
  };
  for (const auto &[input, value] : arrays) {
    CDCC_TRY(value.status());
    CDCC_TRY(in.set(input, *value));
  }
  CDCC_TRY(in.set("name", PropValue::ofString(nm)));
  CDCC_TRY(in.set("origin", PropValue::ofVec3(x, y, z)));
  return ctx.executor()->runUndoable(ctx, *def, Owned<Command>(), 0, std::move(in)).status();
}

} // namespace

Status addBoxAt(Host &h, const litestl::util::string &name, double size, double x, double y, double z)
{
  CDCC_TRY(script::hostGate(h.context(), "forgedcc::addBox", script::HostGate::Write));
  if (!(size > 0)) {
    return Status::error(StatusCode::InvalidArgument, "a box's size must be positive");
  }
  const std::string_view nm(name.c_str());
  const ident::PersistentId root = ident::derive(ident::tag::GeneratorEmit, std::string_view("forgedcc.box"), nm);

  std::vector<double> xyz;
  std::vector<ident::PersistentId> vertIds, faceIds;
  for (int i = 0; i < 8; i++) {
    const int cx = i & 1, cy = (i >> 1) & 1, cz = (i >> 2) & 1;
    vertIds.push_back(ident::derive_generator(root, "v", cx, cy, cz));
    xyz.insert(xyz.end(), {cx * size, cy * size, cz * size});
  }
  /* Corner index bits are x | y << 1 | z << 2; each loop is counter-clockwise from outside. */
  const std::array<uint32_t, 24> loops = {
      0, 2, 3, 1, /* -z */
      4, 5, 7, 6, /* +z */
      0, 1, 5, 4, /* -y */
      2, 6, 7, 3, /* +y */
      0, 4, 6, 2, /* -x */
      1, 3, 7, 5, /* +x */
  };
  const std::array<uint32_t, 6> sizes = {4, 4, 4, 4, 4, 4};
  for (int f = 0; f < 6; f++) {
    faceIds.push_back(ident::derive_generator(root, "f", f));
  }
  return make(h, nm, xyz, loops, sizes, vertIds, faceIds, x, y, z);
}

Status addSolid(Host &h, const litestl::util::string &name, const litestl::util::Vector<double> &xyz,
                const litestl::util::Vector<uint32_t> &loops, const litestl::util::Vector<uint32_t> &sizes, double x,
                double y, double z)
{
  CDCC_TRY(script::hostGate(h.context(), "forgedcc::addSolid", script::HostGate::Write));
  const std::string_view nm(name.c_str());
  const ident::PersistentId root = ident::derive(ident::tag::GeneratorEmit, std::string_view("forgedcc.solid"), nm);
  std::vector<ident::PersistentId> vertIds, faceIds;
  /* the index is an int, as it always was: other integer types hash differently */
  for (int i = 0; i + 2 < int(xyz.size()); i += 3) {
    vertIds.push_back(ident::derive_generator(root, "v", i / 3));
  }
  for (int f = 0; f < int(sizes.size()); f++) {
    faceIds.push_back(ident::derive_generator(root, "f", f));
  }
  return make(h, nm, std::span<const double>(xyz.data(), xyz.size()), std::span<const uint32_t>(loops.data(), loops.size()),
              std::span<const uint32_t>(sizes.data(), sizes.size()), vertIds, faceIds, x, y, z);
}

} // namespace forgedcc
