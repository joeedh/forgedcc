/* Materials by name (docs/plans/2026-12-24-object-materials.md, sections 2 and 3): render.MaterialSlot, in a bare
 * Runtime with only the kit `render`.
 *
 *   forgedcc_material_names_tests write_slots <file>
 *
 * wrote tests/data/renderkit_slots_v1.coredcc, once, before a slot held names. */
#include "bare.h"

#include "renderkit/renderkit.h"

using namespace coredcc;
using namespace renderkitTests;

namespace {

/* What the kept document says of its slots, in the text beside it. */
const char *const kSlotsV1 =
    "renderkit_slots_v1.coredcc: written by forgedcc_material_names_tests write_slots on 2026-12-24, before "
    "render.MaterialSlot held names (payload version 1), in a bare Runtime with only the kit `render`.\n\n"
    "Materials: Red, Blue\n"
    "Own: an object whose own slot has Red; its data, the light Own, has a slot with Blue\n"
    "Shared: an object without a slot; its data, the light Shared, has a slot with Blue\n"
    "Emptied: an object whose slot was emptied; its light has no slot\n"
    "Plain: an object and a light without slots\n";

int writeSlots(const char *path)
{
  Bare b;
  for (const char *call : {"render.material.new(name='Red' baseColor=(1.0, 0.0, 0.0))",
                           "render.material.new(name='Blue' baseColor=(0.0, 0.0, 1.0))",
                           "render.light.newObject(name='Own')", "render.light.newObject(name='Shared')",
                           "render.light.newObject(name='Emptied')", "render.light.newObject(name='Plain')"})
  {
    checkOk(invoke(b.ctx, call).status(), call);
  }
  const BlockHandle red = b.named(renderkit::kMaterialType, "Red"), blue = b.named(renderkit::kMaterialType, "Blue");
  auto assign = [&](const char *type, const char *name, BlockHandle material) {
    checkOk(b.run(renderkit::kAssignMaterialCommand, {{"target", b.named(type, name)}, {"material", material}}), name);
  };
  assign(kObjectType, "Own", red);
  assign(renderkit::kLightType, "Own", blue);
  assign(renderkit::kLightType, "Shared", blue);
  assign(kObjectType, "Emptied", red);
  assign(kObjectType, "Emptied", BlockHandle());
  const litestl::util::Vector<uint8_t> bytes = saved(b);
  auto put = [](const std::string &to, const void *data, size_t size) {
    FILE *f = fopen(to.c_str(), "wb");
    const bool ok = f != nullptr && fwrite(data, 1, size, f) == size;
    if (f != nullptr) {
      fclose(f);
    }
    return ok;
  };
  CHECK(put(path, bytes.data(), size_t(bytes.size())));
  CHECK(put(std::string(path) + ".txt", kSlotsV1, strlen(kSlotsV1)));
  CHECK(loaded(std::span<const uint8_t>(bytes.data(), size_t(bytes.size())), "read back") != nullptr);
  return failures == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char **argv)
{
  if (argc > 2 && strcmp(argv[1], "write_slots") == 0) {
    return writeSlots(argv[2]);
  }
  printf("usage: forgedcc_material_names_tests write_slots <file>\n");
  return 1;
}
