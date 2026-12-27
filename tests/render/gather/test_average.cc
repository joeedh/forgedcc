/* What a shading network's base color and emission are on average, for bounced light: from a document's network, through
 * the extractor, to the surface that a ray meets (render/network/average.cc, render/gather/material.h). No GPU. */
#include "forgedcc/host/host.h"
#include "forgedcc/render/extract/extract.h"
#include "forgedcc/render/gather/material.h"
#include "forgedcc/render/images/decode.h"

#include "renderkit/renderkit.h"

#include "coredcc/api/resolve.h"
#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"
#include "coredcc/graph/def.h"
#include "coredcc/graph/provider.h"
#include "coredcc/scene/commands.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

using namespace forgedcc;
using coredcc::BlockHandle;
using coredcc::NodeId;
using coredcc::PropValue;
using coredcc::Status;

namespace {

int failures = 0;

void check(bool ok, const char *what, int line)
{
  if (!ok) {
    printf("FAILED (line %d): %s\n", line, what);
    failures++;
  }
}
#define CHECK(expr) check((expr), #expr, __LINE__)
#define CHECK_OK(expr) check((expr).ok(), #expr, __LINE__)

BlockHandle named(Host &h, const char *type, const char *name)
{
  BlockHandle found;
  h.context().library()->forEach([&](BlockHandle b, const coredcc::Datablock &d) {
    if (d.type() == coredcc::TypeId::of(type) && strcmp(d.name().c_str(), name) == 0) {
      found = b;
    }
  });
  return found;
}

Status runWith(Host &h, const char *id, std::initializer_list<std::pair<const char *, BlockHandle>> pointers)
{
  coredcc::Context &ctx = h.context();
  const coredcc::CommandDef *def = ctx.runtime().ext<coredcc::CommandRegistry>().find(id);
  coredcc::PropertyBag in = def->newInputs();
  for (const auto &[name, b] : pointers) {
    CHECK_OK(in.set(name, coredcc::detail::pointerTo(*ctx.library(), b)));
  }
  return ctx.executor()->run(ctx, *def, std::move(in)).status();
}

bool near(const render::float3 &a, double r, double g, double b)
{
  return std::fabs(double(a[0]) - r) < 1e-6 && std::fabs(double(a[1]) - g) < 1e-6 && std::fabs(double(a[2]) - b) < 1e-6;
}

/* The surface of the document's one object, whose images are all `pixels`; and the program's text and values. */
struct Seen {
  render::gather::Surface surface;
  litestl::util::string source;
  float exposure = 0.0f;
  int values = 0;
};
Seen seen(Host &h, render::extract::Extractor &x, const render::images::DecodedImage *pixels)
{
  render::RenderWorld world;
  render::extract::ExtractCounts counts;
  Seen s;
  CHECK_OK(x.extract(h.context(), &world, &counts));
  CHECK(world.objects.size() == 1 && world.shaders.size() == 1);
  if (world.objects.size() != 1 || world.shaders.size() != 1) {
    return s;
  }
  for (render::RenderImage &i : world.shaders[0].images) {
    i.pixels = pixels;
  }
  s.surface = render::gather::surfaceOf(world, render::gather::NetworkColors(world),
                                        render::gather::materialOfTriangle(world, world.objects[0].material,
                                                                           world.objects[0].partMaterials, world.meshes[0], 0));
  s.exposure = world.shading.exposure;
  s.source = world.shaders[0].source;
  s.values = int(world.shaders[0].values.size());
  return s;
}

} // namespace

int main()
{
  Host h;
  render::extract::Extractor x;
  CHECK_OK(addBoxAt(h, "a", 1.0, 0.0, 0.0, 0.0));
  CHECK_OK(coredcc::invoke(h.context(), "render.material.new(name='Red' baseColor=(1.0, 0.0, 0.0))").status());
  CHECK_OK(coredcc::invoke(h.context(), "render.image.open(path='bricks.png' name='Bricks' colorSpace='srgb')").status());
  const BlockHandle material = named(h, renderkit::kMaterialType, "Red");
  CHECK_OK(runWith(h, renderkit::kAssignMaterialCommand,
                   {{"target", named(h, coredcc::kObjectType, "a")}, {"material", material}}));
  CHECK_OK(runWith(h, renderkit::kNewNetworkCommand, {{"material", material}}));
  const coredcc::Library &lib = *h.context().library();
  coredcc::GraphDef *net = coredcc::graphDefOf(lib, renderkit::materialNetwork(lib, material));
  CHECK(net != nullptr);
  if (net == nullptr) {
    return 1;
  }
  NodeId principled, output;
  net->forEachNode([&](const coredcc::GraphNode &n) {
    principled = strcmp(n.typeName().c_str(), renderkit::kShaderPrincipledNode) == 0 ? n.id() : principled;
    output = strcmp(n.typeName().c_str(), renderkit::kShaderOutputNode) == 0 ? n.id() : output;
  });
  const auto added = [&](const char *type) {
    const coredcc::Result<NodeId> n = net->addNode(type);
    CHECK_OK(n.status());
    return *n;
  };

  /* Constants, also changed ones: the program stays, and the averages follow. The material's own color stays red. */
  const Seen first = seen(h, x, nullptr);
  CHECK(near(first.surface.reflects, 1.0, 0.0, 0.0) && first.surface.glow == 0.0f);
  CHECK_OK(net->setLiteral(principled, "baseColor", PropValue::ofVec3(0.2, 0.4, 1.5)));
  CHECK_OK(net->setLiteral(principled, "emission", PropValue::ofVec3(0.5, 2.0, 0.0)));
  CHECK_OK(net->setLiteral(principled, "emissionStrength", PropValue::ofFloat(10.0)));
  Seen s = seen(h, x, nullptr);
  CHECK(near(s.surface.reflects, 0.2, 0.4, 1.0) && s.source == first.source && s.values == first.values);
  const double e = double(s.exposure);
  CHECK(near(s.surface.glows, 5.0 * e, 10.0 * e, 0.0));

  /* An RGB node, then an image: its mean, undone from sRGB. Without pixels it is magenta. */
  const NodeId rgb = added(renderkit::kShaderRgbNode);
  CHECK_OK(net->setParam(rgb, "color", PropValue::ofVec3(0.1, 0.6, 0.3)));
  CHECK_OK(net->link({rgb, "color"}, {principled, "baseColor"}).status());
  CHECK(near(seen(h, x, nullptr).surface.reflects, 0.1, 0.6, 0.3));
  const NodeId image = added(renderkit::kShaderImageTextureNode);
  CHECK_OK(net->link({image, "color"}, {principled, "baseColor"}).status());
  CHECK(near(seen(h, x, nullptr).surface.reflects, 1.0, 0.0, 1.0));
  CHECK_OK(net->setParam(image, "image", coredcc::detail::pointerTo(lib, named(h, renderkit::kImageType, "Bricks"))));
  render::images::DecodedImage pixels;
  pixels.width = 512;
  pixels.height = 512;
  pixels.format = render::images::PixelFormat::Rgba8Srgb;
  for (int i = 0; i < 512 * 512; i++) {
    /* Stripes 8 pixels wide: half of them white, half with 128 in green. */
    const bool white = (i & 8) != 0;
    for (const int v : {white ? 255 : 0, white ? 255 : 128, 0, 255}) {
      pixels.pixels.append(uint8_t(v));
    }
  }
  const double grey = std::pow((128.0 / 255.0 + 0.055) / 1.055, 2.4);
  s = seen(h, x, &pixels);
  printf("stripes: %.5f %.5f %.5f, not 0.5 %.5f 0\n", double(s.surface.reflects[0]), double(s.surface.reflects[1]),
         double(s.surface.reflects[2]), 0.5 + 0.5 * grey);
  CHECK(std::fabs(double(s.surface.reflects[0]) - 0.5) < 0.002 &&
        std::fabs(double(s.surface.reflects[1]) - (0.5 + 0.5 * grey)) < 0.002 && s.surface.reflects[2] == 0.0f);
  CHECK(near(seen(h, x, nullptr).surface.reflects, 1.0, 0.0, 1.0));

  /* Half floats multiplied by alpha: 0.25, 0.5 and 1 at half cover are 0.5, 1 and 2, and 2 is limited to 1. */
  render::images::DecodedImage halves;
  halves.width = 2;
  halves.height = 1;
  halves.format = render::images::PixelFormat::Rgba16Float;
  halves.premultiplied = true;
  for (const int half : {0x3400, 0x3800, 0x3C00, 0x3800, 0, 0, 0, 0}) {
    halves.pixels.append(uint8_t(half & 255));
    halves.pixels.append(uint8_t(half >> 8));
  }
  CHECK(near(seen(h, x, &halves).surface.reflects, 0.5, 1.0, 1.0));

  /* Anything else is unknown: the material's own red, and its own emission of none. */
  const NodeId noise = added(renderkit::kShaderNoiseNode);
  CHECK_OK(net->link({noise, "color"}, {principled, "baseColor"}).status());
  CHECK_OK(net->link({noise, "factor"}, {principled, "emissionStrength"}).status());
  s = seen(h, x, nullptr);
  CHECK(near(s.surface.reflects, 1.0, 0.0, 0.0) && s.surface.glow == 0.0f);
  const NodeId mix = added(renderkit::kShaderMixNode);
  CHECK_OK(net->link({principled, "bsdf"}, {mix, "a"}).status());
  CHECK_OK(net->link({mix, "shader"}, {output, "surface"}).status());
  CHECK(near(seen(h, x, nullptr).surface.reflects, 1.0, 0.0, 0.0));

  printf("%s\n", failures == 0 ? "passed" : "FAILED");
  return failures == 0 ? 0 : 1;
}
