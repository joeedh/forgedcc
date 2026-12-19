/* The light block's units (stage 6a of docs/plans/2026-12-17-renderer-pipeline-implementation.md, "Tests"), in a
 * bare Runtime with only the kit `render`:
 * - light_v1: tests/data/renderkit_lights_v1.coredcc, saved with payload version 1, loads with each light's value in
 *   the member for its kind and nothing left over. Saved again and loaded, it is the same. An `intensity` in a
 *   version 2 file stays unread.
 * - light_alias: `intensity` read, written, undone and redone for each kind and across a change of kind; undo puts
 *   all three members back even when the kind changed without undo in between. A watcher of `intensity` hears a
 *   write of the kind's member and its undo, and the other way round. A value out of range is clamped or refused
 *   as the kind's member does it. The catalog leaves `intensity` out. */
#include "light_units.h"

#include "bare.h"

#include "renderkit/renderkit.h"

#include "coredcc/api/change_bus.h"
#include "coredcc/bind/catalog.h"
#include "coredcc/command/set_property.h"

#include <cmath>
#include <memory>
#include <vector>

namespace renderkitTests {

namespace {

struct Expected {
  const char *name;
  renderkit::LightKind kind;
  float illuminance, luminousIntensity, luminance;
};

/* lights_v1.h's lights: each value in its kind's member, the other two at their defaults. */
const Expected kV1[] = {
    {"Sun", renderkit::LightKind::Sun, 50000.0f, 1000.0f, 5000.0f},
    {"Bulb", renderkit::LightKind::Point, 100000.0f, 140.0f, 5000.0f},
    {"Lamp", renderkit::LightKind::Point, 100000.0f, 300.0f, 5000.0f},
    {"Sky", renderkit::LightKind::Environment, 100000.0f, 1000.0f, 3000.0f},
    {"Studio", renderkit::LightKind::Environment, 100000.0f, 1000.0f, 1000.0f},
};

bool readFile(const char *path, std::vector<uint8_t> *out)
{
  FILE *f = fopen(path, "rb");
  if (f == nullptr) {
    return false;
  }
  for (int c = fgetc(f); c != EOF; c = fgetc(f)) {
    out->push_back(uint8_t(c));
  }
  fclose(f);
  return true;
}

/* A bare Runtime with @p bytes loaded; null, counting a failure, if they don't load cleanly. */
std::unique_ptr<Bare> loaded(std::span<const uint8_t> bytes, const char *what)
{
  auto b = std::make_unique<Bare>(false);
  Result<LoadReport> r = loadLibrary(b->ctx, bytes);
  if (!checkOk(r.status(), what)) {
    return nullptr;
  }
  printf("%s: %lld records, %lld issues, %lld placeholders\n", what, (long long)r->records,
         (long long)r->issues.total, (long long)r->missingType);
  CHECK(r->issues.total == 0 && r->missingType == 0);
  return b;
}

litestl::util::Vector<uint8_t> saved(Bare &b)
{
  Result<litestl::util::Vector<uint8_t>> s = saveLibrary(b.lib);
  checkOk(s.status(), "saving");
  return s.ok() ? std::move(s).value() : litestl::util::Vector<uint8_t>();
}

renderkit::Light *lightNamed(Bare &b, const char *name)
{
  return const_cast<renderkit::Light *>(renderkit::lightOf(b.lib, b.named(renderkit::kLightType, name)));
}

std::string path(const char *light, const char *member)
{
  return std::string("lights[\"") + light + "\"]." + member;
}

/* Every light of kV1 as expected, read from its block and by path, with nothing unread. */
void checkV1(Bare &b, const char *when)
{
  for (const Expected &e : kV1) {
    const renderkit::Light *l = lightNamed(b, e.name);
    if (!l) {
      printf("FAILED: %s: no light '%s'\n", when, e.name);
      failures++;
      continue;
    }
    printf("%s: %s: kind %d, illuminance %g, luminousIntensity %g, luminance %g, intensity %g, %d unread\n", when,
           e.name, l->kind, l->illuminance, l->luminousIntensity, l->luminance,
           b.number(path(e.name, "intensity").c_str()), int(l->unread.size()));
    CHECK(l->kind == int32_t(e.kind) && l->illuminance == e.illuminance &&
          l->luminousIntensity == e.luminousIntensity && l->luminance == e.luminance && l->unread.size() == 0);
    CHECK(b.number(path(e.name, "intensity").c_str()) == double(renderkit::lightIntensity(*l)));
    CHECK(b.number(path(e.name, "luminousIntensity").c_str()) == double(e.luminousIntensity));
  }
  const renderkit::Light *lamp = lightNamed(b, "Lamp"), *studio = lightNamed(b, "Studio");
  CHECK(lamp && !lamp->castShadows && near(lamp->color[1], 0.8));
  CHECK(studio && strcmp(studio->image.c_str(), "studio.hdr") == 0);
}

/* The three members of light `L`. */
struct Three {
  float illuminance, luminousIntensity, luminance;
  bool operator==(const Three &o) const
  {
    return illuminance == o.illuminance && luminousIntensity == o.luminousIntensity && luminance == o.luminance;
  }
};

Three threeOf(Bare &b)
{
  const renderkit::Light *l = lightNamed(b, "L");
  return l ? Three{l->illuminance, l->luminousIntensity, l->luminance} : Three{-1.0f, -1.0f, -1.0f};
}

const Three kDefaults{100000.0f, 1000.0f, 5000.0f};

bool newLight(Bare &b, const char *kind)
{
  const std::string invocation = std::string("render.light.newObject(name='L' kind='") + kind + "')";
  return checkOk(invoke(b.ctx, invocation.c_str()).status(), invocation.c_str());
}

bool set(Bare &b, const char *member, const PropValue &v)
{
  return checkOk(setValueUndo(b.ctx, path("L", member).c_str(), v), member);
}

} // namespace

void testLightV1()
{
  std::vector<uint8_t> bytes;
  if (!readFile(FORGEDCC_TEST_DATA "/renderkit_lights_v1.coredcc", &bytes)) {
    CHECK(!"reading renderkit_lights_v1.coredcc");
    return;
  }
  std::unique_ptr<Bare> first = loaded(std::span<const uint8_t>(bytes.data(), bytes.size()), "version 1");
  if (!first) {
    return;
  }
  checkV1(*first, "version 1");

  /* Saved again (version 2) and loaded: the same, and saving that gives the same bytes. */
  const litestl::util::Vector<uint8_t> again = saved(*first);
  std::unique_ptr<Bare> second = loaded(std::span<const uint8_t>(again.data(), size_t(again.size())), "version 2");
  if (!second) {
    return;
  }
  checkV1(*second, "version 2");
  const litestl::util::Vector<uint8_t> third = saved(*second);
  CHECK(third.size() == again.size() && memcmp(third.data(), again.data(), size_t(again.size())) == 0);

  /* An `intensity` that a version 2 file holds (a later build's, say) isn't version 1's: it stays unread. */
  renderkit::Light *sun = lightNamed(*second, "Sun");
  if (!sun) {
    return;
  }
  BlockEntry stray;
  stray.name = "intensity";
  stray.value = PropValue::ofFloat(7.0);
  sun->unread.append(std::move(stray));
  const litestl::util::Vector<uint8_t> withStray = saved(*second);
  std::unique_ptr<Bare> fourth =
      loaded(std::span<const uint8_t>(withStray.data(), size_t(withStray.size())), "version 2 with an intensity");
  const renderkit::Light *back = fourth ? lightNamed(*fourth, "Sun") : nullptr;
  if (back) {
    printf("the stray intensity: illuminance %g, %d unread ('%s')\n", back->illuminance, int(back->unread.size()),
           back->unread.size() ? back->unread[0].name.c_str() : "");
    CHECK(back->illuminance == 50000.0f && back->unread.size() == 1 &&
          strcmp(back->unread[0].name.c_str(), "intensity") == 0 && back->unread[0].value.asFloat() == 7.0);
  }
}

void testLightAlias()
{
  /* Each kind: `intensity` is its member, and only that member changes, also through undo and redo. */
  const struct {
    const char *kind;
    float Three::*member;
    const char *name;
  } kinds[] = {{"sun", &Three::illuminance, "illuminance"},
               {"point", &Three::luminousIntensity, "luminousIntensity"},
               {"environment", &Three::luminance, "luminance"}};
  for (const auto &k : kinds) {
    Bare b;
    if (!newLight(b, k.kind)) {
      continue;
    }
    CHECK(threeOf(b) == kDefaults);
    CHECK(b.number(path("L", "intensity").c_str()) == double(kDefaults.*k.member));
    Three written = kDefaults;
    written.*k.member = 7.0f;
    set(b, "intensity", PropValue::ofFloat(7.0));
    CHECK(threeOf(b) == written && b.number(path("L", k.name).c_str()) == 7.0);
    checkOk(b.history.undo(b.ctx), "undo");
    CHECK(threeOf(b) == kDefaults && b.number(path("L", "intensity").c_str()) == double(kDefaults.*k.member));
    checkOk(b.history.redo(b.ctx), "redo");
    CHECK(threeOf(b) == written && b.number(path("L", "intensity").c_str()) == 7.0);
    printf("%s: intensity is %s\n", k.kind, k.name);
  }

  /* Across a change of kind, each undo and redo gives all three back. */
  {
    Bare b;
    if (newLight(b, "sun")) {
      set(b, "intensity", PropValue::ofFloat(7.0));
      set(b, "kind", PropValue::ofEnum(int64_t(renderkit::LightKind::Point)));
      CHECK(b.number(path("L", "intensity").c_str()) == 1000.0);
      set(b, "intensity", PropValue::ofFloat(9.0));
      const Three steps[] = {kDefaults, {7.0f, 1000.0f, 5000.0f}, {7.0f, 1000.0f, 5000.0f}, {7.0f, 9.0f, 5000.0f}};
      for (int i = 3; i > 0; i--) {
        CHECK(threeOf(b) == steps[i]);
        checkOk(b.history.undo(b.ctx), "undo");
      }
      CHECK(threeOf(b) == kDefaults && lightNamed(b, "L")->kind == int32_t(renderkit::LightKind::Sun));
      for (int i = 1; i <= 3; i++) {
        checkOk(b.history.redo(b.ctx), "redo");
        CHECK(threeOf(b) == steps[i]);
      }
      CHECK(lightNamed(b, "L")->kind == int32_t(renderkit::LightKind::Point));
    }
  }

  /* The kind changed without undo after a write of `intensity`: undoing that write still puts the sun's member back,
   * and leaves the point's alone. Undo with only the value read would write 100 000 cd. */
  {
    Bare b;
    if (newLight(b, "sun")) {
      set(b, "intensity", PropValue::ofFloat(7.0));
      checkOk(setValue(b.ctx, path("L", "kind").c_str(), PropValue::ofEnum(int64_t(renderkit::LightKind::Point))),
              "the kind, without undo");
      checkOk(b.history.undo(b.ctx), "undoing the intensity");
      const Three t = threeOf(b);
      printf("after the kind changed without undo, undone: illuminance %g, luminousIntensity %g, luminance %g\n",
             t.illuminance, t.luminousIntensity, t.luminance);
      CHECK(t == kDefaults);
    }
  }

  /* Out of range: coredcc applies the def's range before the accessor's setter runs, so a write of `intensity` is
   * clamped or refused exactly as one of the kind's member is. */
  {
    Bare b;
    if (newLight(b, "sun")) {
      const struct {
        double in;
        float out;
      } writes[] = {{-5.0, 0.0f}, {1e30, 1e12f}, {1e12, 1e12f}};
      for (const auto &w : writes) {
        for (const char *member : {"illuminance", "intensity"}) {
          set(b, member, PropValue::ofFloat(123.0));
          set(b, member, PropValue::ofFloat(w.in));
          printf("%s = %g: illuminance %g\n", member, w.in, threeOf(b).illuminance);
          CHECK(threeOf(b).illuminance == w.out);
        }
      }
      for (const char *member : {"illuminance", "intensity"}) {
        set(b, member, PropValue::ofFloat(123.0));
        CHECK(!setValueUndo(b.ctx, path("L", member).c_str(), PropValue::ofFloat(std::nan(""))).ok());
        CHECK(threeOf(b).illuminance == 123.0f);
      }
    }
  }

  /* Watchers of either name hear a write of the other, and its undo. */
  {
    Bare b;
    if (newLight(b, "sun")) {
      ChangeBus &bus = b.rt.ext<ChangeBus>();
      int heardIntensity = 0, heardIlluminance = 0, heardLuminance = 0;
      Result<ScopedConnection> wi =
          bus.watch(b.ctx, path("L", "intensity"), [&](const PropValue &, const Status &) { heardIntensity++; });
      Result<ScopedConnection> wm =
          bus.watch(b.ctx, path("L", "illuminance"), [&](const PropValue &, const Status &) { heardIlluminance++; });
      Result<ScopedConnection> wl =
          bus.watch(b.ctx, path("L", "luminance"), [&](const PropValue &, const Status &) { heardLuminance++; });
      CHECK(wi.ok() && wm.ok() && wl.ok());
      bus.flush();
      auto heard = [&](const char *what, int intensity, int illuminance) {
        bus.flush();
        printf("%s: intensity's watcher heard %d, illuminance's %d, luminance's %d\n", what, heardIntensity,
               heardIlluminance, heardLuminance);
        CHECK(heardIntensity == intensity && heardIlluminance == illuminance && heardLuminance == 0);
      };
      set(b, "illuminance", PropValue::ofFloat(20.0));
      heard("illuminance written", 1, 1);
      checkOk(b.history.undo(b.ctx), "undo");
      heard("its undo", 2, 2);
      set(b, "intensity", PropValue::ofFloat(30.0));
      heard("intensity written", 3, 3);
      checkOk(b.history.undo(b.ctx), "undo");
      heard("its undo", 4, 4);
      checkOk(b.history.redo(b.ctx), "redo");
      heard("its redo", 5, 5);
      /* The kind: `intensity` now reads the point's member; the sun's keeps its value, so its watcher is quiet. */
      set(b, "kind", PropValue::ofEnum(int64_t(renderkit::LightKind::Point)));
      heard("kind written", 6, 5);
    }
  }

  /* `intensity` is Private: the catalog leaves it out and has the three members. */
  {
    Bare b;
    const std::string catalog = apiCatalog(b.ctx);
    const bool hasIntensity = catalog.find("\"intensity\"") != std::string::npos;
    const bool hasMembers = catalog.find("\"illuminance\"") != std::string::npos &&
                            catalog.find("\"luminousIntensity\"") != std::string::npos &&
                            catalog.find("\"luminance\"") != std::string::npos;
    printf("the catalog: %s intensity, %s the three members\n", hasIntensity ? "has" : "leaves out",
           hasMembers ? "has" : "lacks");
    CHECK(!hasIntensity && hasMembers);
  }
}

} // namespace renderkitTests
