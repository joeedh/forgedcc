/* Experiment B1 of docs/plans/2026-12-17-renderer-pipeline-implementation.md ("Before building"): which depth bias
 * of the pass `back_faces` leaves closed solids unmarked, thin wedges and T-junctions included, while open and
 * turned-over faces are still marked. Run by hand; not a test.
 *
 *   forgedcc_experiment_b1 warp|hardware [constant,slope ...]
 *
 * For each bias it draws each solid from 16 directions, perspective and orthographic, at two sizes of picture and
 * two scales of the scene, and counts the marked pixels. */
#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/render/renderer.h"
#include "forgedcc/render/testing/meshes.h"
#include "forgedcc/render/view.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace forgedcc;
using namespace forgedcc::render;

namespace {

struct V3 {
  double x, y, z;
};
V3 operator-(V3 a, V3 b)
{
  return {a.x - b.x, a.y - b.y, a.z - b.z};
}
V3 operator+(V3 a, V3 b)
{
  return {a.x + b.x, a.y + b.y, a.z + b.z};
}
V3 operator*(V3 a, double s)
{
  return {a.x * s, a.y * s, a.z * s};
}

using Polygon = std::vector<V3>;

/* Flat-shaded triangles of convex polygons, each turned to face away from @p centre. */
RenderMesh meshOf(uint64_t id, const std::vector<Polygon> &polys, V3 centre, int flip = -1)
{
  RenderMesh m;
  m.id = id;
  m.version = 1;
  for (int f = 0; f < int(polys.size()); f++) {
    Polygon p = polys[f];
    V3 n{0, 0, 0}, mid{0, 0, 0};
    for (size_t i = 0; i < p.size(); i++) {
      const V3 a = p[i], b = p[(i + 1) % p.size()];
      n = n + V3{(a.y - b.y) * (a.z + b.z), (a.z - b.z) * (a.x + b.x), (a.x - b.x) * (a.y + b.y)};
      mid = mid + a * (1.0 / p.size());
    }
    const V3 out = mid - centre;
    if ((n.x * out.x + n.y * out.y + n.z * out.z < 0) != (f == flip)) {
      std::reverse(p.begin(), p.end());
      n = n * -1.0;
    }
    const double len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
    const uint32_t base = m.vertexCount();
    for (const V3 &v : p) {
      for (double c : {v.x, v.y, v.z}) {
        m.positions.append(float(c));
      }
      for (double c : {n.x / len, n.y / len, n.z / len}) {
        m.normals.append(float(c));
      }
    }
    for (uint32_t i = 1; i + 1 < p.size(); i++) {
      for (uint32_t k : {base, base + i, base + i + 1}) {
        m.indices.append(k);
      }
    }
  }
  m.computeBounds();
  return m;
}

/* A box from −h to h, with the top (+z) cut into n × n and each side into s strips: T-junctions where they meet. */
std::vector<Polygon> box(V3 h, int n = 1, int s = 1, bool open = false)
{
  std::vector<Polygon> p;
  for (int i = 0; i < n; i++) {
    for (int j = 0; j < n && !open; j++) {
      const double x0 = -h.x + 2 * h.x * i / n, x1 = -h.x + 2 * h.x * (i + 1) / n;
      const double y0 = -h.y + 2 * h.y * j / n, y1 = -h.y + 2 * h.y * (j + 1) / n;
      p.push_back({{x0, y0, h.z}, {x1, y0, h.z}, {x1, y1, h.z}, {x0, y1, h.z}});
    }
  }
  p.push_back({{-h.x, -h.y, -h.z}, {h.x, -h.y, -h.z}, {h.x, h.y, -h.z}, {-h.x, h.y, -h.z}});
  for (int k = 0; k < s; k++) {
    const double a = -1 + 2.0 * k / s, b = -1 + 2.0 * (k + 1) / s;
    p.push_back({{a * h.x, -h.y, -h.z}, {b * h.x, -h.y, -h.z}, {b * h.x, -h.y, h.z}, {a * h.x, -h.y, h.z}});
    p.push_back({{a * h.x, h.y, -h.z}, {b * h.x, h.y, -h.z}, {b * h.x, h.y, h.z}, {a * h.x, h.y, h.z}});
    p.push_back({{-h.x, a * h.y, -h.z}, {-h.x, b * h.y, -h.z}, {-h.x, b * h.y, h.z}, {-h.x, a * h.y, h.z}});
    p.push_back({{h.x, a * h.y, -h.z}, {h.x, b * h.y, -h.z}, {h.x, b * h.y, h.z}, {h.x, a * h.y, h.z}});
  }
  return p;
}

/* A prism whose cross-section in x and z is a triangle with an angle of @p degrees at the origin. */
std::vector<Polygon> wedge(double degrees)
{
  const double a = degrees * 3.14159265358979323846 / 180.0;
  const V3 A{-0.5, 0, 0}, B{0.5, 0, 0}, C{-0.5 + std::cos(a), 0, std::sin(a)};
  const V3 y0{0, -0.5, 0}, y1{0, 0.5, 0};
  return {{A + y0, B + y0, B + y1, A + y1},
          {A + y0, C + y0, C + y1, A + y1},
          {B + y0, C + y0, C + y1, B + y1},
          {A + y0, B + y0, C + y0},
          {A + y1, B + y1, C + y1}};
}

struct Shape {
  const char *name;
  RenderMesh mesh;
  bool closed;
};

std::vector<Shape> shapes()
{
  const V3 o{0, 0, 0};
  std::vector<Shape> s;
  s.push_back({"box", meshOf(1, box({0.5, 0.4, 0.3}), o), true});
  s.push_back({"wedge 1 degree", meshOf(2, wedge(1.0), {0.0, 0.0, 0.004}), true});
  s.push_back({"wedge 0.2 degree", meshOf(3, wedge(0.2), {0.0, 0.0, 0.0008}), true});
  s.push_back({"T-junctions, top 7x7", meshOf(4, box({0.5, 0.4, 0.3}, 7), o), true});
  s.push_back({"T-junctions, sides 9", meshOf(5, box({0.5, 0.4, 0.3}, 1, 9), o), true});
  s.push_back({"T-junctions, both", meshOf(6, box({0.5, 0.4, 0.3}, 5, 3), o), true});
  s.push_back({"thin plate 1/1000", meshOf(7, box({0.5, 0.4, 0.0005}), o), true});
  RenderMesh sphere = testing::makeUvSphere(100, 0.5f, 24, 12);
  s.push_back({"sphere", sphere, true});
  s.push_back({"open box (control)", meshOf(8, box({0.5, 0.4, 0.3}, 1, 1, true), o), false});
  s.push_back({"one face turned over (control)", meshOf(9, box({0.5, 0.4, 0.3}), o, 0), false});
  return s;
}

/* Marked pixels of one shape from every view. */
struct Count {
  uint64_t pixels = 0;
  int views = 0, viewsMarked = 0;
  /* Marked where the ids show the background (a crack in the front faces), and marked in a whole 2×2 square. */
  uint64_t cracks = 0, squares = 0;
};

/* Whether pixel (x, y) is in a 2×2 square of marks. */
bool inSquare(const gpu::Readback &m, int x, int y)
{
  auto at = [&](int i, int j) {
    return i >= 0 && j >= 0 && i < int(m.width) && j < int(m.height) && m.data[j * int(m.width) + i] != 0;
  };
  for (int dx : {-1, 0}) {
    for (int dy : {-1, 0}) {
      if (at(x + dx, y + dy) && at(x + dx + 1, y + dy) && at(x + dx, y + dy + 1) && at(x + dx + 1, y + dy + 1)) {
        return true;
      }
    }
  }
  return false;
}

Count measure(Renderer &r, RenderCache &cache, const Shape &shape)
{
  Count c;
  for (double scale : {1.0, 1000.0}) {
    RenderWorld w;
    w.meshes.append(shape.mesh);
    RenderObject obj;
    obj.id = 1;
    obj.mesh = shape.mesh.id;
    obj.world = Mat4d::scaling(double3(scale, scale, scale));
    w.objects.append(obj);
    for (int k = 0; k < 16; k++) {
      /* Directions on a Fibonacci sphere, not along an axis. */
      const double z = 1.0 - (k + 0.5) / 8.0, rad = std::sqrt(std::fmax(0.0, 1.0 - z * z)), t = k * 2.399963;
      const double3 from(rad * std::cos(t), rad * std::sin(t), z);
      for (bool ortho : {false, true}) {
        const uint32_t sizes[2][2] = {{256, 256}, {97, 61}};
        for (const uint32_t *size : sizes) {
          w.camera.projection = ortho ? Projection::Orthographic : Projection::Perspective;
          frameAll(&w.camera, w.bounds(), size[0], size[1], from);
          FrameSettings fs;
          fs.width = size[0];
          fs.height = size[1];
          fs.picture = false;
          fs.backFaces = true;
          fs.outputs = OutputSet();
          fs.outputs.display = fs.outputs.toneMapped = false;
          fs.outputs.backMask = true;
          fs.outputs.id = true;
          FrameOutputs out;
          const coredcc::Status st = r.render(cache, w, fs, &out);
          if (!st.ok()) {
            printf("FAILED: %s\n", st.toString().c_str());
            exit(1);
          }
          static bool said = false;
          if (!said && getenv("B1_DEBUG")) {
            said = true;
            for (const char *pass : out.passes) {
              printf("pass %s\n", pass);
            }
            printf("mask %zu bytes, %u x %u, %u bytes a texel; %u objects written, %u bundles\n",
                   size_t(out.backMask.data.size()), out.backMask.width, out.backMask.height,
                   out.backMask.bytesPerTexel, out.counts.objectsWritten, out.counts.bundlesEncoded);
            for (const auto &p : out.problems) {
              printf("problem %s\n", p.c_str());
            }
          }
          uint64_t marked = 0;
          const gpu::Readback &m = out.backMask;
          for (int i = 0; i < int(m.data.size()); i++) {
            if (m.data[i] == 0) {
              continue;
            }
            marked++;
            uint32_t id;
            memcpy(&id, &out.id.data[i * 4], 4);
            c.cracks += id == 0 ? 1 : 0;
            c.squares += inSquare(m, i % int(m.width), i / int(m.width)) ? 1 : 0;
          }
          c.pixels += marked;
          c.views++;
          c.viewsMarked += marked > 0 ? 1 : 0;
        }
      }
    }
  }
  return c;
}

} // namespace

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  const bool hardware = argc > 1 && strcmp(argv[1], "hardware") == 0;
  std::vector<std::pair<int, float>> biases;
  for (int i = 2; i < argc; i++) {
    int constant = 0;
    float slope = 0.0f;
    if (sscanf(argv[i], "%d,%f", &constant, &slope) == 2) {
      biases.push_back({constant, slope});
    }
  }
  if (biases.empty()) {
    biases = {{0, 0.0f}, {-1, 0.0f}, {-4, 0.0f}, {-16, 0.0f}, {0, -1.0f}, {-1, -1.0f}, {-4, -1.0f}, {-16, -1.0f},
              {-4, -4.0f}};
  }
  if (!gpu::loadLibraries().ok()) {
    return 1;
  }
  gpu::Device dev;
  if (!dev.init(hardware ? gpu::AdapterChoice::Hardware : gpu::AdapterChoice::Warp).ok()) {
    return 1;
  }
  printf("B1 on %s\n", dev.adapter().toString().c_str());
  const std::vector<Shape> all = shapes();
  for (const auto &[constant, slope] : biases) {
    Renderer r(dev);
    r.tuning.backFaceDepthBias = constant;
    r.tuning.backFaceSlopeBias = slope;
    if (!r.init().ok()) {
      return 1;
    }
    RenderCache cache(dev);
    printf("bias %d, slope %g:\n", constant, slope);
    for (const Shape &s : all) {
      const Count c = measure(r, cache, s);
      printf("  %-32s %8llu pixels marked, in %d of %d views; %llu where the ids show the background; %llu in 2x2 "
             "squares\n",
             s.name, (unsigned long long)c.pixels, c.viewsMarked, c.views, (unsigned long long)c.cracks,
             (unsigned long long)c.squares);
    }
  }
  return 0;
}
