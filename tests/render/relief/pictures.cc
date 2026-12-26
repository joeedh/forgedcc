/* Pictures of materials with and without their normal maps, for people (docs/building.md, "Renderer: pictures and times").
 * Run by hand:
 *
 *   forgedcc_relief_pictures <the texture sets' folder> <folder> <end of the names> [warp|hardware]
 *
 * It writes `brick`, `heavy_tree_bark` and `pebbles`, two slabs each, the right one with the map, and `cylinder`, one of 12
 * sides with smooth normals and UVs, whose directions change from side to side. */
#include "../instances/scenes.h"

#include "renderkit/renderkit.h"

#include "coredcc/api/resolve.h"
#include "coredcc/graph/def.h"
#include "coredcc/graph/provider.h"

#include <cmath>

using namespace instancescenes;
using coredcc::GraphDef;
using coredcc::NodeId;

namespace {

struct Gallery : Document {
  std::string sets;

  BlockHandle named(const char *type, const std::string &name)
  {
    BlockHandle found;
    host.context().library()->forEach([&](BlockHandle b, const coredcc::Datablock &d) {
      found = d.type() == coredcc::TypeId::of(type) && name == d.name().c_str() ? b : found;
    });
    return found;
  }
  PropValue pointer(BlockHandle b)
  {
    return coredcc::detail::pointerTo(*host.context().library(), b);
  }
  void runWith(const char *id, std::initializer_list<std::pair<const char *, BlockHandle>> pointers)
  {
    coredcc::Context &ctx = host.context();
    const coredcc::CommandDef *def = ctx.runtime().ext<coredcc::CommandRegistry>().find(id);
    coredcc::PropertyBag in = def->newInputs();
    for (const auto &[name, b] : pointers) {
      CHECK(in.set(name, pointer(b)).ok());
    }
    checkOk(ctx.executor()->run(ctx, *def, std::move(in)).status(), id);
  }

  /* A material of the set @p set. With @p uv, its images lie by that UV set, else by Box projection. */
  std::string material(const std::string &set, bool relief, const char *uv)
  {
    const std::string name = set + (relief ? "_relief" : "_flat");
    run("render.material.new(name='" + name + "')");
    const BlockHandle m = named(renderkit::kMaterialType, name);
    runWith(renderkit::kNewNetworkCommand, {{"material", m}});
    GraphDef *net = coredcc::graphDefOf(*host.context().library(), renderkit::materialNetwork(*host.context().library(), m));
    NodeId principled;
    net->forEachNode([&](const coredcc::GraphNode &n) {
      principled = strcmp(n.typeName().c_str(), renderkit::kShaderPrincipledNode) == 0 ? n.id() : principled;
    });
    const auto link = [&](NodeId from, const char *out, NodeId to, const char *in) {
      checkOk(net->link({from, out}, {to, in}).status(), in);
    };
    const auto image = [&](const char *map, const char *space) {
      const std::string block = name + "_" + map;
      run("render.image.open(path='" + sets + "/" + set + "/" + map + ".png' name='" + block + "' colorSpace='" + space + "')");
      const NodeId n = *net->addNode(renderkit::kShaderImageTextureNode);
      checkOk(net->setParam(n, "image", pointer(named(renderkit::kImageType, block))), "image");
      if (uv != nullptr) {
        const NodeId place = *net->addNode(renderkit::kShaderUvMapNode);
        checkOk(net->setParam(place, "set", PropValue::ofString(uv)), "set");
        checkOk(net->setParam(n, "projection", PropValue::ofEnum(1)), "projection");
        link(place, "uv", n, "vector");
      }
      return n;
    };
    link(image("albedo", "srgb"), "color", principled, "baseColor");
    link(image("roughness", "data"), "color", principled, "roughness");
    if (relief) {
      const NodeId map = *net->addNode(renderkit::kShaderNormalMapNode);
      link(image("normal", "data"), "color", map, "color");
      link(map, "normal", principled, "normal");
    }
    return name;
  }

  copiesblock::Shape &object(const char *name, const std::string &material, double x)
  {
    BlockHandle data;
    copiesblock::Copies *c = copiesblock::addCopies(host, copiesblock::kBoth, name, &data);
    c->ownNames = {material};
    place(name, x, 0.0);
    return c->own;
  }
};

void draw(Gallery &g, RenderSettings s, const std::string &path)
{
  s.lightsFrom = "settings";
  s.sunDirection = litestl::math::double3(0.85, 0.35, -0.35);
  s.sunIntensity = 9.0;
  s.environmentColor = litestl::math::double3(0.18, 0.2, 0.24);
  s.imageFolder = ".";
  s.accumulate = 32;
  s.displayPath = path.c_str();
  const RenderResult r = renderDocument(g.host, s);
  checkOk(r.status, path.c_str());
  for (const string &w : r.warningList) {
    printf("warning: %s\n", w.c_str());
  }
  printf("%s\n", path.c_str());
}

void slabs(const std::string &sets, const std::string &set, const std::string &path)
{
  Gallery g;
  g.sets = sets;
  copiesblock::addBox(&g.object("Flat", g.material(set, false, nullptr), -0.52), {-0.5f, 0, 0}, {0.5f, 0.2f, 1});
  copiesblock::addBox(&g.object("Relief", g.material(set, true, nullptr), 0.52), {-0.5f, 0, 0}, {0.5f, 0.2f, 1});
  RenderSettings s;
  s.width = 1600;
  s.height = 860;
  s.fovY = 0.55;
  s.lookFrom(0.0, -2.1, 0.7, 0.0, 0.0, 0.5);
  draw(g, s, path);
}

void cylinder(const std::string &sets, const std::string &path)
{
  Gallery g;
  g.sets = sets;
  constexpr int kSides = 12;
  for (bool relief : {false, true}) {
    copiesblock::Shape &s = g.object(relief ? "Relief" : "Flat", g.material("brick", relief, "Round"), relief ? 1.0 : -1.0);
    std::vector<float> &uv = s.uvEach["Round"];
    for (int k = 0; k <= kSides; k++) {
      const double a = 2.0 * 3.14159265358979 * k / kSides;
      for (float z : {0.0f, 2.0f}) {
        const float c = float(std::cos(a)), si = float(std::sin(a));
        s.positions.insert(s.positions.end(), {0.7f * c, 0.7f * si, z});
        s.normals.insert(s.normals.end(), {c, si, 0.0f});
        s.faces.push_back(0.0f);
        uv.insert(uv.end(), {float(k) / kSides * 2.0f, z * 0.5f});
      }
      if (k < kSides) {
        const uint32_t i = uint32_t(k * 2);
        s.indices.insert(s.indices.end(), {i, i + 2, i + 3, i, i + 3, i + 1});
      }
    }
    s.materials.assign(s.indices.size() / 3, 0);
  }
  RenderSettings s;
  s.width = 1600;
  s.height = 1000;
  s.fovY = 0.55;
  s.lookFrom(0.0, -4.8, 1.6, 0.0, 0.0, 1.0);
  draw(g, s, path);
}

} // namespace

int main(int argc, char **argv)
{
  if (argc < 4) {
    fprintf(stderr, "forgedcc_relief_pictures <the texture sets' folder> <folder> <end of the names> [warp|hardware]\n");
    return 1;
  }
#ifdef _WIN32
  _putenv_s("FORGEDCC_ADAPTER", argc > 4 && strcmp(argv[4], "warp") == 0 ? "warp" : "hardware");
#endif
  const std::string sets = argv[1], folder = argv[2], end = std::string(argv[3]) + ".png";
  for (const char *set : {"brick", "heavy_tree_bark", "pebbles"}) {
    slabs(sets, set, folder + "/" + set + end);
  }
  cylinder(sets, folder + "/cylinder" + end);
  return failures == 0 ? 0 : 1;
}
