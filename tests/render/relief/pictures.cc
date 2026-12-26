/* Pictures of materials with and without relief, for people (docs/building.md, "Renderer: pictures and times").
 * Run by hand:
 *
 *   forgedcc_relief_pictures <the texture sets' folder> <folder> <end of the names> [warp|hardware] [distance]
 *
 * It writes `bump-brick`, `bump-heavy_tree_bark` and `bump-pebbles`, three slabs each: without relief, with the normal map,
 * and with a Bump on the heights. `bump-noise` is a floor with a Bump on a Noise, and `cylinder` one of 12 sides with smooth
 * normals and UVs, whose directions change from side to side, without and with its normal map.
 *
 * With "distance" as a fifth argument it writes only `distance-without`, `distance-with` and `distance-large`, as `.hdr`: a
 * shining floor of fish scales, whose relief is smaller than a pixel far away, without and with the roughness for that,
 * and 8 times as large, whose means are nearer to the truth. */
#include "gallery.h"

namespace {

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

/* @p set without relief, with its normal map, and with a Bump on its heights. */
void slabs(const std::string &sets, const char *set, double distance, const std::string &path)
{
  Gallery g;
  g.sets = sets;
  const Relief kinds[] = {Relief::None, Relief::Map, Relief::Heights};
  const char *names[] = {"Flat", "Map", "Bump"};
  for (int i = 0; i < 3; i++) {
    Look look;
    look.relief = kinds[i];
    look.distance = distance;
    copiesblock::addBox(&g.object(names[i], g.material(set, look), 1.04 * (i - 1)), {-0.5f, 0, 0}, {0.5f, 0.2f, 1});
  }
  RenderSettings s;
  /* Not above 2048: a wider picture of many samples, after another document's, can have black tiles on the hardware adapter. */
  s.width = 2040;
  s.height = 760;
  s.fovY = 0.5;
  s.lookFrom(0.0, -2.35, 0.7, 0.0, 0.0, 0.5);
  draw(g, s, path);
}

/* A Bump on a Noise: a floor close up, seen at a flat angle. */
void noise(const std::string &path)
{
  Gallery g;
  NodeId principled;
  GraphDef *net = g.network("Plaster", &principled);
  checkOk(net->setLiteral(principled, "baseColor", PropValue::ofVec3(0.26, 0.21, 0.16)), "baseColor");
  checkOk(net->setLiteral(principled, "roughness", PropValue::ofFloat(0.55)), "roughness");
  const NodeId noise = *net->addNode(renderkit::kShaderNoiseNode), bump = *net->addNode(renderkit::kShaderBumpNode);
  checkOk(net->setLiteral(noise, "scale", PropValue::ofFloat(25.0)), "scale");
  checkOk(net->setLiteral(noise, "detail", PropValue::ofFloat(3.0)), "detail");
  checkOk(net->setLiteral(bump, "distance", PropValue::ofFloat(0.006)), "distance");
  checkOk(net->link({noise, "factor"}, {bump, "height"}).status(), "height");
  checkOk(net->link({bump, "normal"}, {principled, "normal"}).status(), "normal");
  copiesblock::addBox(&g.object("Floor", "Plaster", 0.0), {-4, -1, -0.1f}, {4, 7, 0});
  RenderSettings s;
  s.width = 1600;
  s.height = 700;
  s.fovY = 0.5;
  s.lookFrom(0.0, -0.5, 0.1, 0.0, 0.0, 0.0);
  draw(g, s, path);
}

void cylinder(const std::string &sets, const std::string &path)
{
  Gallery g;
  g.sets = sets;
  constexpr int kSides = 12;
  for (bool relief : {false, true}) {
    copiesblock::Shape &s = g.object(relief ? "Relief" : "Flat", g.material("brick", {.relief = relief ? Relief::Map : Relief::None, .uv = "Round"}), relief ? 1.0 : -1.0);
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

void distance(const std::string &sets, const std::string &folder, const std::string &end)
{
  struct Shot {
    const char *what;
    bool rougher;
    int larger;
  };
  for (const Shot &shot : {Shot{"without", false, 1}, Shot{"with", true, 1}, Shot{"large", true, 8}}) {
    Gallery g;
    g.sets = sets;
    copiesblock::addBox(&g.object("Floor", g.material("fish_scales", {.relief = Relief::Map, .rougher = shot.rougher}), 0.0),
                        {-20, -3, -0.1f}, {20, 40, 0});
    RenderSettings s;
    s.width = 640 * shot.larger;
    s.height = 720 * shot.larger;
    s.samples = 1;
    s.fovY = 0.5;
    s.lookFrom(0.0, -2.0, 1.4, 0.0, 3.0, 0.0);
    s.lightsFrom = "settings";
    s.sunDirection = litestl::math::double3(0.0, -1.0, -0.3);
    s.sunIntensity = 5.0;
    s.sunShadowed = false;
    s.environmentColor = litestl::math::double3(0.18, 0.2, 0.24);
    s.imageFolder = ".";
    const std::string path = folder + "/distance-" + shot.what + end + ".hdr";
    s.hdrPath = path.c_str();
    const RenderResult r = renderDocument(g.host, s);
    checkOk(r.status, path.c_str());
    for (const string &w : r.warningList) {
      printf("warning: %s\n", w.c_str());
    }
    printf("%s\n", path.c_str());
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc < 4) {
    fprintf(stderr, "forgedcc_relief_pictures <the texture sets' folder> <folder> <end of the names> [warp|hardware] [distance]\n");
    return 1;
  }
#ifdef _WIN32
  _putenv_s("FORGEDCC_ADAPTER", argc > 4 && strcmp(argv[4], "warp") == 0 ? "warp" : "hardware");
#endif
  if (argc > 5 && strcmp(argv[5], "distance") == 0) {
    distance(argv[1], argv[2], argv[3]);
    return failures == 0 ? 0 : 1;
  }
  const std::string sets = argv[1], folder = argv[2], end = std::string(argv[3]) + ".png";
  /* The Distances that fit the sets' normal maps to their heights. */
  const std::pair<const char *, double> all[] = {{"brick", 0.006}, {"heavy_tree_bark", 0.0055}, {"pebbles", 0.008}};
  for (const auto &[set, distance] : all) {
    slabs(sets, set, distance, folder + "/bump-" + set + end);
  }
  noise(folder + "/bump-noise" + end);
  cylinder(sets, folder + "/cylinder" + end);
  return failures == 0 ? 0 : 1;
}
