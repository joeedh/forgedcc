/* The light block's sizes (stage 6b of docs/plans/2026-12-17-renderer-pipeline-implementation.md, "Tests"), in a bare
 * Runtime with only the kit `render`:
 * - light_v2: tests/data/renderkit_lights_v2.coredcc, saved with payload version 2, loads with all three members of
 *   every light as its text says, and the new members at their defaults. Saved again and loaded, it is the same.
 * - light_area: an area light in candela and in nits. Changing `brightnessIn` writes the member that then counts, by
 *   the light's area; undo gives back the exact bytes of both, also when the size, the kind or the scene's unit
 *   changed in between. `intensity` is the one that counts, and watchers of either name hear a write. A spot's
 *   `intensity` is its candela. A light of another kind converts nothing. */
#include "light_units.h"

#include "coredcc/api/change_bus.h"
#include "coredcc/bind/catalog.h"

#include <cmath>
#include <cstring>

namespace renderkitTests {

namespace {

using renderkit::BrightnessIn;
using renderkit::Light;
using renderkit::LightKind;

constexpr double kPi = 3.14159265358979323846;

/* The values in renderkit_lights_v2.coredcc.txt. */
struct Expected {
  const char *name;
  LightKind kind;
  float illuminance, luminousIntensity, luminance;
};
const Expected kV2[] = {{"Sun", LightKind::Sun, 50000.0f, 201.0f, 301.0f},
                        {"Bulb", LightKind::Point, 102.0f, 140.0f, 302.0f},
                        {"Lamp", LightKind::Point, 103.0f, 300.0f, 303.0f},
                        {"Sky", LightKind::Environment, 104.0f, 204.0f, 3000.0f},
                        {"Studio", LightKind::Environment, 105.0f, 205.0f, 1000.0f}};

bool sizesAreDefaults(const Light &l)
{
  return l.brightnessIn == int32_t(BrightnessIn::Candela) && l.shape == int32_t(renderkit::AreaShape::Rectangle) &&
         l.width == 1.0f && l.height == 1.0f && l.radius == 0.0f && l.spotAngle == 0.8f && l.spotBlend == 0.15f &&
         l.angle == 0.0f;
}

void checkV2(Bare &b, const char *when)
{
  for (const Expected &e : kV2) {
    const Light *l = lightNamed(b, e.name);
    if (!l) {
      printf("FAILED: %s: no light '%s'\n", when, e.name);
      failures++;
      continue;
    }
    printf("%s: %s: kind %d, illuminance %g, luminousIntensity %g, luminance %g, sizes %s, %d unread\n", when, e.name,
           l->kind, l->illuminance, l->luminousIntensity, l->luminance, sizesAreDefaults(*l) ? "default" : "CHANGED",
           int(l->unread.size()));
    CHECK(l->kind == int32_t(e.kind) && l->illuminance == e.illuminance &&
          l->luminousIntensity == e.luminousIntensity && l->luminance == e.luminance && l->unread.size() == 0);
    CHECK(sizesAreDefaults(*l));
  }
  const Light *lamp = lightNamed(b, "Lamp"), *studio = lightNamed(b, "Studio");
  CHECK(lamp && !lamp->castShadows && near(lamp->color[1], 0.8));
  CHECK(studio && strcmp(studio->image.c_str(), "studio.hdr") == 0);
}

/* What `brightnessIn` writes, compared by bytes. */
struct Bytes {
  int32_t brightnessIn;
  float luminousIntensity, luminance;
};

Bytes bytesOf(Bare &b)
{
  const Light *l = lightNamed(b, "L");
  return l ? Bytes{l->brightnessIn, l->luminousIntensity, l->luminance} : Bytes{-1, -1.0f, -1.0f};
}

bool same(const Bytes &a, const Bytes &b)
{
  return memcmp(&a, &b, sizeof(Bytes)) == 0;
}

PropValue in(BrightnessIn b)
{
  return PropValue::ofEnum(int64_t(b));
}

/* Writes without undo. */
bool setPlain(Bare &b, const char *member, const PropValue &v)
{
  return checkOk(setValue(b.ctx, path("L", member).c_str(), v), member);
}

void testConversion()
{
  Bare b;
  if (!newLight(b, "area")) {
    return;
  }
  const Light *l = lightNamed(b, "L");
  CHECK(sizesAreDefaults(*l) && renderkit::lightArea(*l) == 1.0 && renderkit::lightIntensity(*l) == 1000.0f);
  set(b, "width", PropValue::ofFloat(0.3));
  set(b, "height", PropValue::ofFloat(0.7));
  set(b, "luminousIntensity", PropValue::ofFloat(123.456));
  const double area = double(0.3f) * double(0.7f);
  const Bytes candela = bytesOf(b);

  set(b, "brightnessIn", in(BrightnessIn::Nits));
  const Bytes nits = bytesOf(b);
  printf("%g cd on %g m² is %g nits\n", candela.luminousIntensity, area, nits.luminance);
  CHECK(nits.luminousIntensity == candela.luminousIntensity);
  CHECK(std::fabs(nits.luminance / (double(123.456f) / area) - 1.0) < 1e-6);
  CHECK(b.number(path("L", "intensity").c_str()) == double(nits.luminance));
  checkOk(b.history.undo(b.ctx), "undo");
  CHECK(same(bytesOf(b), candela) && b.number(path("L", "intensity").c_str()) == double(candela.luminousIntensity));
  checkOk(b.history.redo(b.ctx), "redo");
  CHECK(same(bytesOf(b), nits));

  /* Back to candela, after the panel grew: the nits stay, so the candela follow the size. */
  set(b, "width", PropValue::ofFloat(0.6));
  set(b, "brightnessIn", in(BrightnessIn::Candela));
  const double grown = double(nits.luminance) * double(0.6f) * double(0.7f);
  CHECK(std::fabs(bytesOf(b).luminousIntensity / grown - 1.0) < 1e-6 && bytesOf(b).luminance == nits.luminance);
  checkOk(b.history.undo(b.ctx), "undoing the switch back");
  CHECK(same(bytesOf(b), nits));
  checkOk(b.history.undo(b.ctx), "undoing the width");

  /* What changes without undo after the switch doesn't reach what its undo writes. */
  coredcc::Scene *scene = coredcc::activeScene(b.ctx);
  setPlain(b, "width", PropValue::ofFloat(5.0));
  setPlain(b, "shape", PropValue::ofEnum(int64_t(renderkit::AreaShape::Disc)));
  setPlain(b, "kind", PropValue::ofEnum(int64_t(LightKind::Spot)));
  CHECK(scene && scene->units.setDisplayUnit(UnitFamily::Length, "mm").ok());
  checkOk(b.history.undo(b.ctx), "undoing the switch after the size, the kind and the unit changed");
  CHECK(same(bytesOf(b), candela));
  checkOk(b.history.redo(b.ctx), "redo");
  CHECK(same(bytesOf(b), nits));

  /* The scene's unit is for showing lengths only: the area stays in m². */
  setPlain(b, "width", PropValue::ofFloat(0.3));
  l = lightNamed(b, "L");
  CHECK(std::fabs(renderkit::lightArea(*l) - kPi * 0.25 * double(0.3f) * double(0.3f)) < 1e-12);
}

/* No area, or another kind: the switch changes nothing else, and an overflow is held at the members' limit. */
void testNothingToConvert()
{
  Bare b;
  if (!newLight(b, "area")) {
    return;
  }
  set(b, "width", PropValue::ofFloat(0.0));
  set(b, "brightnessIn", in(BrightnessIn::Nits));
  const Bytes t = bytesOf(b);
  CHECK(t.brightnessIn == 1 && t.luminousIntensity == 1000.0f && t.luminance == 5000.0f);
  set(b, "brightnessIn", in(BrightnessIn::Candela));
  CHECK(bytesOf(b).luminousIntensity == 1000.0f);
  set(b, "width", PropValue::ofFloat(1e-12));
  set(b, "brightnessIn", in(BrightnessIn::Nits));
  CHECK(bytesOf(b).luminance == 1e12f);
  set(b, "width", PropValue::ofFloat(-3.0));
  CHECK(lightNamed(b, "L")->width == 0.0f);

  for (const char *kind : {"point", "spot", "environment", "sun"}) {
    Bare other;
    if (newLight(other, kind)) {
      set(other, "width", PropValue::ofFloat(2.0));
      const double before = other.number(path("L", "intensity").c_str());
      set(other, "brightnessIn", in(BrightnessIn::Nits));
      const Bytes o = bytesOf(other);
      CHECK(o.brightnessIn == 1 && o.luminousIntensity == 1000.0f && o.luminance == 5000.0f);
      CHECK(other.number(path("L", "intensity").c_str()) == before);
    }
  }
}

/* `intensity` for an area light in either unit and for a spot, its undo across a switch, and who hears what. */
void testIntensity()
{
  Bare b;
  if (!newLight(b, "area")) {
    return;
  }
  ChangeBus &bus = b.rt.ext<ChangeBus>();
  int intensity = 0, candela = 0, nits = 0;
  Result<ScopedConnection> wi =
      bus.watch(b.ctx, path("L", "intensity"), [&](const PropValue &, const Status &) { intensity++; });
  Result<ScopedConnection> wc =
      bus.watch(b.ctx, path("L", "luminousIntensity"), [&](const PropValue &, const Status &) { candela++; });
  Result<ScopedConnection> wn =
      bus.watch(b.ctx, path("L", "luminance"), [&](const PropValue &, const Status &) { nits++; });
  CHECK(wi.ok() && wc.ok() && wn.ok());
  bus.flush();
  auto heard = [&](const char *what, int i, int c, int n) {
    bus.flush();
    printf("%s: watchers of intensity heard %d, luminousIntensity %d, luminance %d\n", what, intensity, candela, nits);
    CHECK(intensity == i && candela == c && nits == n);
    intensity = candela = nits = 0;
  };
  set(b, "width", PropValue::ofFloat(2.0));
  heard("the width", 0, 0, 0);
  set(b, "intensity", PropValue::ofFloat(50.0));
  CHECK(bytesOf(b).luminousIntensity == 50.0f && bytesOf(b).luminance == 5000.0f);
  heard("intensity in candela", 1, 1, 0);
  set(b, "brightnessIn", in(BrightnessIn::Nits));
  CHECK(bytesOf(b).luminance == 25.0f);
  heard("the switch to nits", 1, 0, 1);
  set(b, "intensity", PropValue::ofFloat(80.0));
  CHECK(bytesOf(b).luminousIntensity == 50.0f && bytesOf(b).luminance == 80.0f);
  heard("intensity in nits", 1, 0, 1);
  set(b, "luminance", PropValue::ofFloat(90.0));
  CHECK(b.number(path("L", "intensity").c_str()) == 90.0);
  heard("luminance", 1, 0, 1);
  checkOk(b.history.undo(b.ctx), "undo");
  heard("its undo", 1, 0, 1);
  checkOk(b.history.undo(b.ctx), "undo");
  checkOk(b.history.undo(b.ctx), "undoing the switch");
  CHECK(bytesOf(b).luminousIntensity == 50.0f && bytesOf(b).luminance == 5000.0f);
  heard("undone to candela", 1, 0, 1);

  /* Switched without undo after a write of `intensity`: its undo still gives the candela back, not the nits. */
  set(b, "intensity", PropValue::ofFloat(60.0));
  setPlain(b, "brightnessIn", in(BrightnessIn::Nits));
  checkOk(b.history.undo(b.ctx), "undoing the intensity");
  CHECK(bytesOf(b).luminousIntensity == 50.0f && bytesOf(b).luminance == 5000.0f);

  Bare spot;
  if (newLight(spot, "spot")) {
    set(spot, "intensity", PropValue::ofFloat(70.0));
    CHECK(bytesOf(spot).luminousIntensity == 70.0f && bytesOf(spot).luminance == 5000.0f);
    CHECK(renderkit::lightIntensity(*lightNamed(spot, "L")) == 70.0f);
  }
}

} // namespace

void testLightV2()
{
  std::vector<uint8_t> bytes;
  if (!readFile(FORGEDCC_TEST_DATA "/renderkit_lights_v2.coredcc", &bytes)) {
    CHECK(!"reading renderkit_lights_v2.coredcc");
    return;
  }
  std::unique_ptr<Bare> first = loaded(std::span<const uint8_t>(bytes.data(), bytes.size()), "version 2");
  if (!first) {
    return;
  }
  checkV2(*first, "version 2");
  /* With a size, saved as version 3 and loaded: the size is there, and saving that gives the same bytes. */
  Light *bulb = lightNamed(*first, "Bulb");
  if (!bulb) {
    return;
  }
  bulb->radius = 0.25f;
  bulb->spotAngle = 1.25f;
  bulb->brightnessIn = int32_t(BrightnessIn::Nits);
  bulb->shape = int32_t(renderkit::AreaShape::Disc);
  const litestl::util::Vector<uint8_t> again = saved(*first);
  std::unique_ptr<Bare> second = loaded(std::span<const uint8_t>(again.data(), size_t(again.size())), "version 3");
  const Light *back = second ? lightNamed(*second, "Bulb") : nullptr;
  if (!back) {
    CHECK(!"the bulb in version 3");
    return;
  }
  CHECK(back->radius == 0.25f && back->spotAngle == 1.25f && back->brightnessIn == int32_t(BrightnessIn::Nits) &&
        back->shape == int32_t(renderkit::AreaShape::Disc) && back->unread.size() == 0);
  const litestl::util::Vector<uint8_t> third = saved(*second);
  CHECK(third.size() == again.size() && memcmp(third.data(), again.data(), size_t(again.size())) == 0);
}

void testLightArea()
{
  testConversion();
  testNothingToConvert();
  testIntensity();
  Bare b;
  const std::string catalog = apiCatalog(b.ctx);
  for (const char *name : {"\"brightnessIn\"", "\"width\"", "\"radius\"", "\"spotAngle\"", "\"angle\""}) {
    CHECK(catalog.find(name) != std::string::npos);
  }
}

} // namespace renderkitTests
