/* Light and lines on a cut scene (cut_view/parts.h): the sun against rays, and whole pictures against a model that was
 * made already cut. */
#include "parts.h"

#include "renderkit/renderkit.h"

#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"
#include "coredcc/scene/commands.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace cutview {

namespace {

/* The kept half of a tray that is cut at @p lo's y: the wall on that side is gone. Its front and rim are each one U. */
bool addBay(Host &h, const char *name, const double3 &lo, const double3 &hi, double wall)
{
  const double x[4] = {lo[0], lo[0] + wall, hi[0] - wall, hi[0]}, z[3] = {lo[2], lo[2] + wall, hi[2]};
  const double y[3] = {lo[1], hi[1] - wall, hi[1]};
  litestl::util::Vector<double> xyz;
  litestl::util::Vector<uint32_t> loops, sizes;
  auto at = [&](int i, int j, int k) {
    for (double v : {x[i], y[j], z[k]}) {
      xyz.append(v);
    }
    return uint32_t(xyz.size() / 3) - 1;
  };
  /* f, b: the front and the back of the outside; p, q: those of the pocket. */
  const uint32_t f00 = at(0, 0, 0), f30 = at(3, 0, 0), f32 = at(3, 0, 2), f02 = at(0, 0, 2);
  const uint32_t b00 = at(0, 2, 0), b30 = at(3, 2, 0), b32 = at(3, 2, 2), b02 = at(0, 2, 2);
  const uint32_t p11 = at(1, 0, 1), p21 = at(2, 0, 1), p22 = at(2, 0, 2), p12 = at(1, 0, 2);
  const uint32_t q11 = at(1, 1, 1), q21 = at(2, 1, 1), q22 = at(2, 1, 2), q12 = at(1, 1, 2);
  auto face = [&](std::initializer_list<uint32_t> loop) {
    for (uint32_t v : loop) {
      loops.append(v);
    }
    sizes.append(uint32_t(loop.size()));
  };
  face({f00, f30, f32, p22, p21, p11, p12, f02});
  face({f02, p12, q12, q22, p22, f32, b32, b02});
  face({f00, b00, b30, f30});
  face({b30, b00, b02, b32});
  face({b00, f00, f02, b02});
  face({f30, b30, b32, f32});
  face({p11, p21, q21, q11});
  face({q11, q21, q22, q12});
  face({p11, q11, q12, p12});
  face({p21, p22, q22, q21});
  return checkOk(forgedcc::addSolid(h, name, xyz, loops, sizes, 0, 0, 0), name);
}

bool grey(Host &h, const char *object, double r, double g, double b)
{
  const std::string path = std::string("materials[\"") + object + " paint\"].roughness";
  return paint(h, object, r, g, b) &&
         checkOk(coredcc::setValueUndo(h.context(), path.c_str(), coredcc::PropValue::ofFloat(1.0)), path.c_str());
}

int difference(const RenderResult &a, const RenderResult &b, int *over2)
{
  int worst = 0;
  *over2 = 0;
  if (a.displayPixels.size() == 0 || a.displayPixels.size() != b.displayPixels.size()) {
    return 256;
  }
  for (int i = 0; i < int(a.displayPixels.size()); i++) {
    int most = 0;
    for (int c = 0; c < 4; c++) {
      most = std::max(most, std::abs(int((a.displayPixels[i] >> (8 * c)) & 255) -
                                     int((b.displayPixels[i] >> (8 * c)) & 255)));
    }
    *over2 += most > 2;
    worst = std::max(worst, most);
  }
  return worst;
}

/* A tray, a block in it and a floor; and the same made without what the cut at y = 0 leaves out. */
bool makeWhole(Host &h)
{
  return addAll(h, {tray("Case", {-1.2, -0.8, 0}, {1.2, 0.8, 0.9}, 0.12), box("Block", {-0.5, -0.5, 0.12}, {0.2, 0.5, 0.5}),
                    box("Floor", {-2.5, -2, -0.2}, {2.5, 2, 0})}) &&
         grey(h, "Case", 0.5, 0.5, 0.6) && grey(h, "Block", 0.6, 0.3, 0.2) && grey(h, "Floor", 0.5, 0.5, 0.5);
}

bool makeCut(Host &h)
{
  return addBay(h, "Case", {-1.2, 0, 0}, {1.2, 0.8, 0.9}, 0.12) && add(h, box("Block", {-0.5, 0, 0.12}, {0.2, 0.5, 0.5})) &&
         add(h, box("Floor", {-2.5, 0, -0.2}, {2.5, 2, 0})) && grey(h, "Case", 0.5, 0.5, 0.6) &&
         grey(h, "Block", 0.6, 0.3, 0.2) && grey(h, "Floor", 0.5, 0.5, 0.5);
}

struct Look {
  const char *what;
  void (*set)(RenderSettings *);
};

RenderSettings lookSettings()
{
  RenderSettings s = dataSettings(192, 144);
  s.lookFrom(1.6, -4.2, 2.4, 0.0, 0.3, 0.3);
  s.sunDirection = double3(0.5, 0.8, -0.7);
  s.sunShadowed = true;
  s.cut.colorFrom = "object";
  return s;
}

/* The same picture from the whole model cut, and from the one made cut. */
void compareLooks(Host &whole, Host &cut, std::initializer_list<Look> looks)
{
  for (const Look &look : looks) {
    RenderSettings s = lookSettings();
    look.set(&s);
    const RenderResult b = draw(cut, s, look.what);
    const bool ok = checkOk(s.cutAt("front", 0.0), "cutAt");
    const RenderResult a = draw(whole, s, look.what);
    int over2 = 0;
    const int worst = difference(a, b, &over2);
    int faces = 0;
    for (uint8_t k : a.cutPixels) {
      faces += k != 0;
    }
    printf("%s: %d of 255 from the model made cut at most, %d pixels by more than 2; %d pixels of cut faces\n", look.what,
           worst, over2, faces);
    /* One pixel of an outline can fall on an edge's other side, as the two are triangulated differently. */
    CHECK(ok && faces > 1500 && over2 <= 2);
  }
}

} // namespace

/* The sun alone, from in front of the cut, from behind it and from the side: each pixel is lit when a ray to the sun is
 * free in the cut scene, else black. So the part left out casts nothing, no light passes a cut face into what is behind
 * it, and a cut face has no acne. Pixels within 3 of a change are left out, as the map's shadows are 3 texels soft. */
void testShadow()
{
  const std::vector<Part> parts = {box("Floor", {-3, -2.5, -0.3}, {3, 2.5, 0}),
                                   tray("Case", {-1.2, -0.8, 0}, {1.2, 0.8, 0.9}, 0.12),
                                   box("Post", {1.5, -0.6, 0}, {1.9, 0.5, 1.2}),
                                   hollow("Tank", {-2.2, -0.5, 0.1}, {-1.5, 0.6, 1.0}, 0.1),
                                   /* Wholly left out by both planes. */
                                   box("Hood", {-1.0, -1.9, 1.0}, {0.8, -1.2, 1.5})};
  Host h;
  if (!addAll(h, parts)) {
    return;
  }
  const Plane planes[] = {{{0, 0.05, 0}, {0, -1, 0}}, {{0.1, 0, 0.5}, {0.3, -2, 0.4}}};
  const double3 suns[] = {{0.3, 0.8, -0.6}, {0.2, 0.05, -1.0}, {-0.9, 0.3, -0.5}, {0.4, -0.7, -0.6}};
  for (const Plane &p : planes) {
    for (const double3 &sun : suns) {
      RenderSettings s = dataSettings(240, 180);
      s.lookFrom(0.6, -4.4, 2.9, 0.0, 0.2, 0.3);
      s.lightsFrom = "settings";
      s.toneMap = "plain";
      s.environmentIntensity = 0.0;
      s.sunDirection = sun;
      s.sunColor = double3(1, 1, 1);
      s.sunIntensity = 3.0;
      s.sunShadowed = true;
      setPlane(&s, p);
      const RenderResult r = draw(h, s, "shadow");
      const auto camera = cameraOf(r);
      const int w = r.width, ht = r.height;
      const double3 toSun = sun * (-1.0 / std::sqrt(sun.dot(sun)));
      /* 0 the background, 1 faces away from the sun or nearly, 2 in shadow, 3 lit; by part and kind. */
      std::vector<int> want(size_t(w * ht));
      for (int y = 0; y < ht; y++) {
        for (int x = 0; x < w; x++) {
          const auto ray = forgedcc::render::pixelRay(camera, uint32_t(w), uint32_t(ht), x + 0.5, y + 0.5);
          const Hit hit = cast(parts, &p, ray);
          int state = 0;
          if (hit.part >= 0) {
            const double facing = hit.normal.dot(toSun);
            forgedcc::render::Ray up;
            up.origin = ray.origin + ray.direction * hit.t + hit.normal * 2e-3;
            up.direction = toSun;
            state = std::fabs(facing) < 0.05 ? 1 : facing < 0.0 || cast(parts, &p, up).part >= 0 ? 2 : 3;
            state += 4 * (1 + hit.part * 3 + hit.kind);
          }
          want[size_t(y * w + x)] = state;
        }
      }
      int lit = 0, dark = 0, wrong = 0, cutLit = 0;
      for (int y = 3; y + 3 < ht; y++) {
        for (int x = 3; x + 3 < w; x++) {
          const int state = want[size_t(y * w + x)];
          bool clear = state % 4 >= 2;
          for (int k = 0; k < 49 && clear; k++) {
            clear = want[size_t((y + k / 7 - 3) * w + x + k % 7 - 3)] == state;
          }
          if (!clear) {
            continue;
          }
          const bool bright = channel(r, x, y, 0) > 25;
          lit += state % 4 == 3, dark += state % 4 == 2;
          cutLit += state % 4 == 3 && r.isCut(x, y);
          if (bright != (state % 4 == 3) && wrong++ < 3) {
            printf("at %d, %d: %d of 255, and the ray says %s (part %d, kind %d)\n", x, y, channel(r, x, y, 0),
                   state % 4 == 3 ? "lit" : "dark", (state / 4 - 1) / 3, (state / 4 - 1) % 3);
          }
        }
      }
      printf("sun (%g, %g, %g): %d pixels lit, %d of them of cut faces, %d dark, %d wrong\n", sun[0], sun[1], sun[2], lit,
             cutLit, dark, wrong);
      CHECK(wrong == 0 && lit > 500 && dark > 100 && (cutLit > 300) == (p.normal.dot(toSun) > 0.1));
    }
  }
}

/* AO, outlines and a sharp shadow: what a script sees of a cut model is what it would see of one made
 * like that. Outlines stand where the id changes, which is everywhere on a box anyway. */
void testLook()
{
  Host whole, cut;
  if (!makeWhole(whole) || !makeCut(cut)) {
    return;
  }
  compareLooks(whole, cut,
               {{"the sun's shadow", [](RenderSettings *) {}},
                {"AO",
                 [](RenderSettings *s) {
                   s->ao.on = true;
                   s->ao.radius = 0.4;
                   s->environmentIntensity = 1.5;
                 }},
                {"outlines", [](RenderSettings *s) {
                   s->outline.on = true;
                   s->lightsFrom = "inspection";
                 }}});
}

/* The same, accumulated. */
void testSoft()
{
  Host whole, cut;
  if (!makeWhole(whole) || !makeCut(cut)) {
    return;
  }
  compareLooks(whole, cut, {{"16 samples", [](RenderSettings *s) { s->accumulate = 16; }}});
  /* A panel, whose shadow is soft when accumulated. */
  for (Host *h : {&whole, &cut}) {
    const char *panel = "render.light.newObject(name='Lamp' kind='area' location=(0.4, -0.6, 2.5))";
    checkOk(coredcc::invoke(h->context(), panel).status(), panel);
  }
  compareLooks(whole, cut, {{"a panel's soft shadow", [](RenderSettings *s) {
                               s->accumulate = 16;
                               s->ev100 = 6.0;
                             }}});
}

/* Shadows from the environment, in every direction: light doesn't come through a cut face. */
void testSky()
{
  Host whole, cut;
  if (!makeWhole(whole) || !makeCut(cut)) {
    return;
  }
  /* CLAUDENOTE: temporary experiment: which samples, pixels and objects differ. */
  for (int i = 0; i < 3; i++) {
    RenderSettings s = lookSettings();
    s.sunDirection = i == 0 ? double3(0, 0, -1) : i == 1 ? double3(0, 1, 0) : double3(0.6, 0, -0.8);
    s.environmentIntensity = 0.0;
    s.sunIntensity = 3.0;
    const RenderResult r = draw(cut, s, "exp sun");
    int dark = 0, lit = 0, between = 0;
    for (int k = 0; k < r.width * r.height; k++) {
      if ((r.idPixels[k] & 0xffff) == 3) {
        const int v = channel(r, k % r.width, k / r.width, 0);
        dark += v < 10, lit += v > 100, between += v >= 10 && v <= 100;
      }
    }
    printf("exp sun %d: floor: %d dark, %d between, %d lit\n", i, dark, between, lit);
  }
  for (int n = 2; n <= 32; n += n < 4 ? 1 : 7) {
    RenderSettings s = lookSettings();
    s.environmentShadows = true;
    s.accumulate = n;
    s.environmentIntensity = 1.5;
    s.sunIntensity = 0.5;
    const RenderResult b = draw(cut, s, "exp");
    checkOk(s.cutAt("front", 0.0), "cutAt");
    const RenderResult a = draw(whole, s, "exp");
    int over2 = 0, seen = 0;
    const int worst = difference(a, b, &over2);
    printf("exp n %d: worst %d, over2 %d;", n, worst, over2);
    const int w = a.width, h = a.height;
    std::vector<int> cells(size_t((w / 3) * (h / 3)));
    for (int y = 0; y < h; y++) {
      for (int x = 0; x < w; x++) {
        int d = 0;
        for (int c = 0; c < 3; c++) {
          const int e = channel(a, x, y, c) - channel(b, x, y, c);
          d = std::abs(e) > std::abs(d) ? e : d;
        }
        if (std::abs(d) > 2) {
          cells[size_t(y / 3 * (w / 3) + x / 3)]++;
          if (seen++ % 40 == 0) {
            const size_t i = size_t(y * w + x);
            printf(" (%d %d id %u cut %d%d: %d vs %d)", x, y, a.idPixels[int(i)] & 0xffff, int(a.cutPixels[int(i)]), 0,
                   channel(a, x, y, 0), channel(b, x, y, 0));
          }
        }
      }
    }
    printf("\n");
    if (n == 2 || n == 8 || n == 32) {
      for (int y = 0; y < h / 3; y++) {
        for (int x = 0; x < w / 3; x++) {
          const int i = (y * 3 + 1) * w + x * 3 + 1;
          const int k = cells[size_t(y * (w / 3) + x)];
          printf("%c", k ? '0' + k : a.cutPixels[i] ? '#' : a.idPixels[i] ? 'a' + int(a.idPixels[i] % 26) : ' ');
        }
        printf("\n");
      }
    }
  }
  compareLooks(whole, cut, {{"shadows from the environment", [](RenderSettings *s) {
                               s->environmentShadows = true;
                               s->accumulate = 32;
                               s->environmentIntensity = 1.5;
                               s->sunIntensity = 0.5;
                             }}});
}

} // namespace cutview
