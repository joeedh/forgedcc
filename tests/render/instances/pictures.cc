/* Pictures of many copies, for people (docs/building.md, "Renderer: pictures and times"). Run by hand:
 *
 *   forgedcc_cut_copies_pictures <folder> [warp|hardware] [store|forest|light]
 *
 * It writes `cut-store.png`, a store of hollow barrels and crates on shelves, `cut-forest.png`, 6,000 copies of trees,
 * and `forest-light-off.png` and `forest-light-on.png`, a forest from within, without and with bounced light.
 * Each is one object with a list of copies. */
#include "scenes.h"

#include <array>
#include <cmath>

using namespace instancescenes;

namespace {

using Point = std::array<float, 2>;

/* The closed outline @p points (radius and height, counterclockwise) turned round the z axis, with a face
 * for each of its edges. */
void addTurned(copiesblock::Shape *s, const std::vector<Point> &points, int segments, uint32_t material,
               bool smooth = true)
{
  const auto corner = [&](const Point &p, double k) {
    const double a = 2.0 * 3.14159265358979 * std::fmod(k, segments) / segments;
    return std::array<float, 3>{float(p[0] * std::cos(a)), float(p[0] * std::sin(a)), p[1]};
  };
  const float face = s->faces.empty() ? 0.0f : s->faces.back() + 1.0f;
  for (size_t i = 0; i < points.size(); i++) {
    const Point p = points[i], q = points[(i + 1) % points.size()];
    if (p[0] == 0.0f && q[0] == 0.0f) {
      continue;
    }
    const float along = std::hypot(q[0] - p[0], q[1] - p[1]);
    const Point out{(q[1] - p[1]) / along, (p[0] - q[0]) / along};
    for (int k = 0; k < segments; k++) {
      const uint32_t first = uint32_t(s->positions.size() / 3);
      const std::array<float, 3> at[4] = {corner(p, k), corner(p, k + 1), corner(q, k + 1), corner(q, k)};
      for (int c = 0; c < 4; c++) {
        const std::array<float, 3> n = corner(out, smooth ? (c == 0 || c == 3 ? k : k + 1) : k + 0.5);
        s->positions.insert(s->positions.end(), at[c].begin(), at[c].end());
        s->normals.insert(s->normals.end(), n.begin(), n.end());
        s->faces.push_back(face + float(i));
      }
      if (p[0] != 0.0f) {
        s->indices.insert(s->indices.end(), {first, first + 1, first + 2});
        s->materials.push_back(material);
      }
      if (q[0] != 0.0f) {
        s->indices.insert(s->indices.end(), {first, first + 2, first + 3});
        s->materials.push_back(material);
      }
    }
  }
}

/* A box with walls @p wall thick round a closed hollow. */
void addHollowBox(copiesblock::Shape *s, const float (&size)[3], float wall)
{
  copiesblock::addBox(s, {0, 0, 0}, {size[0], size[1], size[2]});
  const size_t vertices = s->normals.size(), indices = s->indices.size();
  copiesblock::addBox(s, {wall, wall, wall}, {size[0] - wall, size[1] - wall, size[2] - wall});
  for (size_t i = vertices; i < s->normals.size(); i++) {
    s->normals[i] = -s->normals[i];
  }
  for (size_t i = indices; i < s->indices.size(); i += 3) {
    std::swap(s->indices[i + 1], s->indices[i + 2]);
  }
}

double part(int i, double by)
{
  return std::fmod(i * by, 1.0);
}

/* Turned by @p angle round z and scaled by @p scale. */
void addAt(copiesblock::Copies *c, int prototype, double x, double y, double z, double angle, double scale)
{
  const float co = float(std::cos(angle) * scale), si = float(std::sin(angle) * scale);
  const float rows[12] = {co, -si, 0, float(x), si, co, 0, float(y), 0, 0, float(scale), float(z)};
  c->add(uint32_t(prototype), rows);
}

struct Lit : Document {
  copiesblock::Copies *list = nullptr;

  explicit Lit(const char *name)
  {
    run("render.light.newObject(name='Sun' kind='sun' location=(-5.0, -9.0, 9.0))");
    run("render.lookAt(object='scene.objects[\"Sun\"]' target=(0.0, 0.0, 0.0))");
    run("render.light.newObject(name='Sky' kind='environment')");
    BlockHandle data;
    list = copiesblock::addCopies(host, copiesblock::kBoth, name, &data);
  }
};

void draw(Lit &d, RenderSettings s, const std::string &path)
{
  d.list->changed();
  s.width = 1600;
  s.height = 900;
  s.lightsFrom = "scene";
  s.accumulate = 16;
  s.ao.on = true;
  s.displayPath = path.c_str();
  const RenderResult r = renderDocument(d.host, s);
  checkOk(r.status, path.c_str());
  for (const string &w : r.warningList) {
    printf("warning: %s\n", w.c_str());
  }
  printf("%s: %d copies, light gathered in %.0f ms\n", path.c_str(), int(d.list->list.count()), r.gatherMs);
  for (const auto &lines : {r.cutAreas(), r.overlaps()}) {
    for (const string &line : lines) {
      printf("  %s\n", line.c_str());
    }
  }
}

void store(const std::string &folder)
{
  Lit d("Store");
  d.run("render.material.new(name='steel' baseColor=(0.12, 0.3, 0.42) roughness=0.5)");
  d.run("render.material.new(name='wood' baseColor=(0.55, 0.33, 0.14) roughness=0.8)");
  d.run("render.material.new(name='shelf' baseColor=(0.5, 0.5, 0.5) roughness=0.7)");
  copiesblock::Copies &c = *d.list;
  c.ownNames = {"shelf"};
  copiesblock::addBox(&c.own, {-4.6f, -3.0f, -0.15f}, {4.6f, 3.0f, 0});
  for (const float z : {1.4f, 2.8f}) {
    copiesblock::addBox(&c.own, {-4.6f, -3.0f, z}, {4.6f, 3.0f, z + 0.08f});
  }
  copiesblock::Shape &barrel = c.shapes[1], &crate = c.shapes[2];
  addTurned(&barrel, {{0, 0}, {0.36f, 0}, {0.45f, 0.35f}, {0.45f, 0.75f}, {0.36f, 1.1f}, {0, 1.1f}, {0, 1.04f}, {0.32f, 1.04f},
                      {0.4f, 0.75f}, {0.4f, 0.35f}, {0.32f, 0.06f}, {0, 0.06f}}, 28, 0, false);
  addHollowBox(&crate, {1.0f, 0.8f, 0.7f}, 0.07f);
  c.prototype(1, {"steel"});
  c.prototype(2, {"wood"});
  int i = 0;
  for (int level = 0; level < 3; level++) {
    const double z = level == 0 ? 0.0 : 1.4 * level + 0.08;
    for (int row = 0; row < 5; row++) {
      for (int k = 0; k < 8; k++, i++) {
        const double x = -4.0 + 1.12 * k, y = -2.4 + 1.15 * row;
        if ((k + level) % 3 != 0) {
          addAt(&c, 0, x + 0.06 * part(i, 0.618), y, z, i, 0.9 + 0.1 * part(i, 0.377));
        }
        else {
          addAt(&c, 1, x - 0.45, y - 0.35, z, 0.12 * (part(i, 0.618) - 0.5), 0.85 + 0.1 * part(i, 0.719));
        }
      }
    }
  }
  RenderSettings s;
  s.lookFrom(3.2, -12.5, 5.6, 0.0, 0.0, 1.75);
  s.fovY = 0.44;
  s.ev100 = 14.0;
  s.outline.on = true;
  checkOk(s.cutAt("front", -1.25), "the cut");
  s.cut.color = {0.8, 0.16, 0.05};
  draw(d, s, folder + "/cut-store.png");
}

void forest(const std::string &folder)
{
  Lit d("Forest");
  d.run("render.material.new(name='bark' baseColor=(0.3, 0.17, 0.08) roughness=0.9)");
  d.run("render.material.new(name='leaves' baseColor=(0.07, 0.26, 0.06) roughness=0.9)");
  d.run("render.material.new(name='pine' baseColor=(0.03, 0.15, 0.08) roughness=0.9)");
  d.run("render.material.new(name='grass' baseColor=(0.22, 0.3, 0.1) roughness=1.0)");
  copiesblock::Copies &c = *d.list;
  c.ownNames = {"grass"};
  copiesblock::addBox(&c.own, {-2, -2, -0.6f}, {112, 112, 0});
  copiesblock::Shape &round = c.shapes[1], &pine = c.shapes[2];
  addTurned(&round, {{0, 0}, {0.16f, 0}, {0.12f, 1.2f}, {0, 1.2f}}, 12, 0);
  addTurned(&round, {{0, 1.2f}, {0.6f, 1.35f}, {1.0f, 1.9f}, {1.05f, 2.5f}, {0.7f, 3.2f}, {0, 3.5f}}, 20, 1);
  addTurned(&pine, {{0, 0}, {0.13f, 0}, {0.1f, 0.7f}, {0, 0.7f}}, 12, 0);
  addTurned(&pine, {{0, 0.7f}, {1.0f, 0.7f}, {0.55f, 1.8f}, {0.75f, 1.8f}, {0.35f, 2.9f}, {0.5f, 2.9f}, {0, 4.4f}}, 20, 1);
  c.prototype(1, {"bark", "leaves"});
  c.prototype(2, {"bark", "pine"});
  for (int i = 0; i < 6000; i++) {
    const int x = i % 78, y = i / 78;
    addAt(&c, part(i, 0.618) < 0.45 ? 0 : 1, 1.42 * x + 0.5 * part(i, 0.377), 1.42 * y + 0.5 * part(i, 0.719), 0, i,
          0.42 + 0.22 * part(i, 0.533));
  }
  RenderSettings s;
  s.lookFrom(50.0, 24.0, 9.0, 55.0, 46.0, 0.5);
  s.fovY = 0.5;
  s.ev100 = 14.0;
  checkOk(s.cutAt("front", 40.0), "the cut");
  s.cut.color = {0.85, 0.3, 0.05};
  draw(d, s, folder + "/cut-forest.png");
}

/* A ball of leaves about @p at. */
void addBall(copiesblock::Shape *s, const float (&at)[3], float radius, uint32_t material)
{
  std::vector<Point> outline;
  for (int k = 0; k <= 8; k++) {
    const double a = 3.14159265358979 * (k / 8.0 - 0.5);
    outline.push_back({k % 8 == 0 ? 0.0f : float(radius * std::cos(a)), float(radius * std::sin(a))});
  }
  const size_t first = s->positions.size();
  addTurned(s, outline, 14, material);
  for (size_t i = first; i < s->positions.size(); i++) {
    s->normals[i] = s->positions[i] / radius;
    s->positions[i] += at[(i - first) % 3];
  }
}

/* Trees with room to stand under them, and one red wall that its light can be seen from. */
void forestLight(const std::string &folder)
{
  Lit d("Forest");
  d.run("render.material.new(name='bark' baseColor=(0.35, 0.22, 0.13) roughness=0.9)");
  d.run("render.material.new(name='leaves' baseColor=(0.16, 0.38, 0.07) roughness=0.9)");
  d.run("render.material.new(name='red' baseColor=(0.7, 0.08, 0.05) roughness=0.9)");
  d.run("render.material.new(name='sand' baseColor=(0.55, 0.47, 0.34) roughness=1.0)");
  copiesblock::Copies &c = *d.list;
  c.ownNames = {"sand", "red"};
  copiesblock::addBox(&c.own, {-40, -40, -0.6f}, {40, 40, 0});
  const size_t before = c.own.materials.size();
  copiesblock::addBox(&c.own, {1.5f, -3.0f, 0}, {5.5f, -2.8f, 2.2f});
  for (size_t i = before; i < c.own.materials.size(); i++) {
    c.own.materials[i] = 1;
  }
  copiesblock::Shape &tree = c.shapes[1];
  addTurned(&tree, {{0, 0}, {0.2f, 0}, {0.13f, 3.2f}, {0, 3.2f}}, 14, 0);
  for (int i = 0; i < 26; i++) {
    const double a = 2.4 * i, up = i / 25.0, wide = 1.45 * std::sin(3.14159 * (0.22 + 0.7 * up));
    addBall(&tree, {float(wide * std::cos(a)), float(wide * std::sin(a)), float(2.7 + 2.3 * up)}, float(0.62 + 0.25 * part(i, 0.618)), 1);
  }
  c.prototype(1, {"bark", "leaves"});
  for (int i = 0; i < 484; i++) {
    const double x = 3.6 * (i % 22 - 11) + 1.6 * part(i, 0.377), y = 3.6 * (i / 22 - 11) + 1.6 * part(i, 0.719);
    /* A clearing before the wall, and a way from the camera to it. */
    if (std::hypot(x - 3.5, y + 5.0) > 3.6 && (std::fabs(x - 1.5) > 1.6 || y > -4.0 || y < -17.0)) {
      addAt(&c, 0, x, y, 0, i, 0.85 + 0.4 * part(i, 0.533));
    }
  }
  RenderSettings s;
  s.lookFrom(1.0, -15.5, 1.7, 3.0, -3.0, 1.5);
  s.fovY = 0.8;
  s.ev100 = 12.5;
  for (const bool on : {false, true}) {
    s.bouncedLight.on = on;
    draw(d, s, folder + (on ? "/forest-light-on.png" : "/forest-light-off.png"));
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc < 2) {
    printf("usage: forgedcc_cut_copies_pictures <folder> [warp|hardware] [store|forest|light]\n");
    return 1;
  }
#ifdef _WIN32
  _putenv_s("FORGEDCC_ADAPTER", argc > 2 && strcmp(argv[2], "hardware") == 0 ? "hardware" : "warp");
#endif
  const std::string only = argc > 3 ? argv[3] : "";
  if (only.empty() || only == "store") {
    store(argv[1]);
  }
  if (only.empty() || only == "forest") {
    forest(argv[1]);
  }
  if (only.empty() || only == "light") {
    forestLight(argv[1]);
  }
  return failures == 0 ? 0 : 1;
}
