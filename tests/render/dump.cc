/* The pictures each renderer stage must keep (docs/plans/2026-12-17-renderer-pipeline-implementation.md, "Rules for
 * every stage"): the outputs of fixed scenes, written as files, to compare before and after a change.
 *
 *   forgedcc_render_dump write <dir> [warp|hardware]
 *   forgedcc_render_dump compare <before> <after>
 *   forgedcc_render_dump save-scene <file>
 *   forgedcc_render_dump save-materials <file>
 *
 * `write` draws, at 512² with every output:
 * - 8 render worlds: the render tests' scene (scene.h) with the sun shadowed or not, 4 samples or 1, and the fixed
 *   material or a material program that mixes two surfaces across each object. Files `world<k>_<output>.bin`, the
 *   readback's bytes, and `world<k>_display.png` to look at; k's bits are shadowed (1), one sample (2) and the
 *   program (4). The shadowed worlds also write `world<k>_sun_map.bin`, the sun's shadow map (stage 4a).
 * - the same scene with each effect a later stage added, with the fixed material and with the program (`_program`):
 *   `effect_<name>[_program]_<output>`, for AO, lights with a size and a spot, their soft shadows over 8 samples,
 *   shadows from the environment over 8 samples, and the transparent background with its radiance (`_hdr.bin`).
 *   Added before subsurface scattering (docs/plans/2026-12-21-subsurface-scattering.md, stage 0), which changes them.
 * - documents through forgedcc::render, as its output files: `scene_*`, tests/data/scene_lights_v1.coredcc
 *   (UberTopo boxes under the kit `render`'s lights, seen by its camera), `network_*`, two boxes, one shaded by
 *   a shading network, under the settings' lights, and `materials_*` and `materials_studio_*`,
 *   tests/data/scene_materials_v1.coredcc with the default settings and the preset "studio".
 * `compare` says which files of <before> differ from <after>'s, or are missing there, and exits 1 if any do.
 * `groups <png> [warp|hardware]` draws 1,000 boxes and a floor under a shadowed sun, each object colored by the group
 * of casters that holds it (stage 4a), for people to look at. `lights <png> [warp|hardware]` draws 300 boxes on a floor
 * under 6 colored point lights, each casting shadows through its cube (stage 4b).
 * `save-scene` wrote tests/data/scene_lights_v1.coredcc before the light block changed in stage 6a, and
 * scene_lights_v2.coredcc (with the lights' unused members set too) before it changed in stage 6b: three UberTopo
 * boxes, the lights of lights_v1.h, and a camera at (5, -7, 4) looking at (0, 0, 0.5). `save-materials` wrote
 * tests/data/scene_materials_v1.coredcc before subsurface scattering changed the material (materials_v1.h). */
#include "harness.h"
#include "lights_v1.h"
#include "materials_v1.h"
#include "scene.h"

#include "forgedcc/gpu/loader.h"
#include "forgedcc/host/host.h"
#include "forgedcc/host/render_api.h"
#include "forgedcc/render/output/files.h"
#include "forgedcc/render/testing/meshes.h"

#include "renderkit/renderkit.h"

#include "coredcc/api/library_io.h"
#include "coredcc/command/executor.h"
#include "coredcc/graph/def.h"
#include "coredcc/graph/provider.h"
#include "coredcc/props/value.h"
#include "coredcc/scene/commands.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <string>
#include <vector>

using namespace forgedcc;
using namespace forgedcc::render;
using coredcc::Status;
using rtest::checkOk;

namespace fs = std::filesystem;

namespace {

/* The fixed material's values, mixed across each object with a metal of roughness 0.3. */
const char *kMixProgram = R"(import mesh_interface;

Lit litAt(FragmentIn i, Shading shading)
{
    uint at = objects[i.slot].id.y;
    float4 a = materialValues[at];
    float4 b = materialValues[at + 1];
    Surface s;
    s.position = i.position;
    s.normal = normalize(i.normal);
    s.baseColor = a.rgb;
    s.metallic = a.a;
    s.roughness = b.a;
    s.emission = b.rgb * view.shading.x;
    s.subsurface = 0.0;
    s.scatterDistance = float3(1e-6);
    Reaching r = reachingAt(i, shading);
    Surface t = s;
    t.metallic = 1.0;
    t.roughness = 0.3;
    float m = saturate(i.local.x * 0.5 + 0.5);
    Lit l = noLight();
    l.color = m * litBy(s, r, shading).color + (1.0 - m) * litBy(t, r, shading).color;
    return l;
}
)";

bool writeFile(const fs::path &path, const void *data, size_t bytes)
{
  FILE *f = fopen(path.string().c_str(), "wb");
  const bool ok = f != nullptr && fwrite(data, 1, bytes, f) == bytes;
  if (f != nullptr) {
    fclose(f);
  }
  if (!ok) {
    printf("FAILED: writing %s\n", path.string().c_str());
  }
  return ok;
}

bool readFile(const fs::path &path, std::vector<uint8_t> *out)
{
  FILE *f = fopen(path.string().c_str(), "rb");
  if (f == nullptr) {
    return false;
  }
  fseek(f, 0, SEEK_END);
  out->resize(size_t(ftell(f)));
  fseek(f, 0, SEEK_SET);
  const bool ok = fread(out->data(), 1, out->size(), f) == out->size();
  fclose(f);
  return ok;
}

/* Gives every object of @p w its own copy of kMixProgram, with its fixed material's values. */
void useProgram(RenderWorld *w)
{
  for (int o = 0; o < int(w->objects.size()); o++) {
    RenderMaterial &m = w->objects[o].material;
    RenderShader sh;
    sh.source = kMixProgram;
    for (float v : {m.baseColor[0], m.baseColor[1], m.baseColor[2], m.metallic, m.emission[0], m.emission[1],
                    m.emission[2], m.roughness})
    {
      sh.values.append(v);
    }
    w->shaders.append(sh);
    m.shader = o;
  }
}

bool writeReadback(const fs::path &dir, const char *prefix, const char *name, const gpu::Readback &b)
{
  char file[96];
  snprintf(file, sizeof(file), "%s_%s.bin", prefix, name);
  if (b.data.size() == 0) {
    printf("%s: no %s\n", prefix, name);
    return false;
  }
  return writeFile(dir / file, b.data.data(), size_t(b.data.size()));
}

const char *const kEffects[] = {"ao", "sized", "soft", "sky", "transparent"};

/* The scene with one effect on (kEffects[e]): a panel, a sphere light and a spot join the point light for `sized`
 * and `soft`, casting in `soft`. */
bool writeEffect(const fs::path &dir, Renderer &r, gpu::Device &dev, int e, bool program)
{
  RenderWorld w = rtest::makeScene();
  FrameSettings fs;
  fs.width = fs.height = 512;
  const char *name = kEffects[e];
  if (strcmp(name, "ao") == 0) {
    fs.ao.on = true;
  }
  else if (strcmp(name, "sized") == 0 || strcmp(name, "soft") == 0) {
    const bool soft = strcmp(name, "soft") == 0;
    PointLight panel;
    panel.shape = LightShape::Rectangle;
    panel.position = double3(-2.5, -2.0, 3.0);
    panel.right = float3(0.6f, 0.0f, 0.0f);
    panel.up = float3(0.0f, 0.42f, 0.42f);
    panel.color = float3(0.7f, 0.85f, 1.0f);
    panel.intensity = 6.0f;
    PointLight ball;
    ball.shape = LightShape::Sphere;
    ball.position = double3(0.5, -1.0, 2.8);
    ball.radius = 0.35f;
    ball.intensity = 5.0f;
    PointLight spot;
    spot.position = double3(1.5, 3.5, 3.0);
    spot.direction = float3(0.0f, -0.6f, -0.8f);
    spot.spotAngle = 0.9f;
    spot.spotBlend = 0.3f;
    spot.color = float3(1.0f, 0.6f, 0.4f);
    spot.intensity = 20.0f;
    for (PointLight *l : {&panel, &ball, &spot}) {
      l->shadowed = soft;
      w.lights.points.append(*l);
    }
    w.lights.sun.shadowed = soft;
    fs.accumulate = soft ? 8 : 1;
  }
  else if (strcmp(name, "sky") == 0) {
    fs.ao.on = true;
    fs.environmentShadows = true;
    fs.accumulate = 8;
  }
  else {
    fs.transparent = true;
    fs.outputs.hdr = true;
  }
  if (program) {
    useProgram(&w);
  }
  RenderCache cache(dev);
  FrameOutputs out;
  if (!checkOk(r.render(cache, w, fs, &out), name)) {
    return false;
  }
  bool ok = true;
  for (const auto &p : out.problems) {
    printf("effect %s: %s\n", name, p.c_str());
    ok = false;
  }
  char prefix[64];
  snprintf(prefix, sizeof(prefix), "effect_%s%s", name, program ? "_program" : "");
  ok = writeReadback(dir, prefix, "tone_mapped", out.toneMapped) && ok;
  ok = writeReadback(dir, prefix, "display", out.display) && ok;
  if (fs.outputs.hdr) {
    ok = writeReadback(dir, prefix, "hdr", out.hdr) && ok;
  }
  const std::string png = (dir / (std::string(prefix) + "_display.png")).string();
  return checkOk(output::writeDisplay(png.c_str(), out.display), prefix) && ok;
}

bool writeWorlds(const fs::path &dir, bool hardware)
{
  gpu::Device dev;
  const Status s = dev.init(hardware ? gpu::AdapterChoice::Hardware : gpu::AdapterChoice::Warp);
  if (!checkOk(s, "the device")) {
    return false;
  }
  printf("worlds on %s\n", dev.adapter().toString().c_str());
  bool ok = true;
  {
    Renderer r(dev);
    if (!checkOk(r.init(), "the renderer")) {
      return false;
    }
    for (int k = 0; k < 8; k++) {
      RenderWorld w = rtest::makeScene();
      w.lights.sun.shadowed = (k & 1) != 0;
      FrameSettings fs;
      fs.width = fs.height = 512;
      fs.samples = (k & 2) ? 1 : 4;
      fs.outputs.depth = fs.outputs.normal = fs.outputs.id = fs.outputs.sunMap = true;
      if (k & 4) {
        useProgram(&w);
      }
      RenderCache cache(dev);
      FrameOutputs out;
      if (!checkOk(r.render(cache, w, fs, &out), "rendering a world")) {
        return false;
      }
      for (const auto &p : out.problems) {
        printf("world %d: %s\n", k, p.c_str());
        ok = false;
      }
      const std::pair<const char *, const gpu::Readback *> outputs[] = {
          {"tone_mapped", &out.toneMapped}, {"display", &out.display}, {"depth", &out.depth},
          {"normal", &out.normal},          {"id", &out.id}};
      if (w.lights.sun.shadowed) {
        char file[64];
        snprintf(file, sizeof(file), "world%d_sun_map.bin", k);
        const bool whole = out.sunMap.data.size() == size_t(fs.shadowMapSize) * fs.shadowMapSize * 4;
        if (!whole) {
          printf("world %d: the sun's map has %d bytes\n", k, int(out.sunMap.data.size()));
        }
        ok = whole && writeFile(dir / file, out.sunMap.data.data(), size_t(out.sunMap.data.size())) && ok;
      }
      for (const auto &[name, b] : outputs) {
        char file[64];
        snprintf(file, sizeof(file), "world%d_%s.bin", k, name);
        ok = writeFile(dir / file, b->data.data(), size_t(b->data.size())) && ok;
      }
      char png[64];
      snprintf(png, sizeof(png), "world%d_display.png", k);
      ok = checkOk(output::writeDisplay((dir / png).string().c_str(), out.display), png) && ok;
    }
    for (int e = 0; e < int(std::size(kEffects)) * 2; e++) {
      ok = writeEffect(dir, r, dev, e / 2, (e & 1) != 0) && ok;
    }
  }
  return checkOk(dev.takeErrors(), "uncaptured errors") && ok;
}

void setPaths(RenderSettings *s, const fs::path &dir, const char *prefix)
{
  const std::string p = (dir / prefix).string();
  s->displayPath = (p + "_display.png").c_str();
  s->depthPath = (p + "_depth.pfm").c_str();
  s->normalPath = (p + "_normal.pfm").c_str();
  s->idPath = (p + "_id.bin").c_str();
  s->idPngPath = (p + "_id.png").c_str();
}

bool renderInto(Host &h, RenderSettings s, const fs::path &dir, const char *prefix)
{
  setPaths(&s, dir, prefix);
  RenderResult r = renderDocument(h, s);
  for (int i = 0; i < r.warningCount(); i++) {
    printf("%s: warning: %s\n", prefix, r.warning(i).c_str());
  }
  if (!checkOk(r.status, prefix)) {
    return false;
  }
  printf("%s on %s: lights from %s, camera from %s, %d objects drawn\n", prefix, r.adapter.c_str(),
         r.lightsFrom.c_str(), r.cameraFrom.c_str(), r.objectsDrawn);
  return true;
}

coredcc::BlockHandle named(Host &h, const char *type, const char *name)
{
  coredcc::BlockHandle found;
  h.context().library()->forEach([&](coredcc::BlockHandle b, const coredcc::Datablock &d) {
    if (!found && d.type() == coredcc::TypeId::of(type) && strcmp(d.name().c_str(), name) == 0) {
      found = b;
    }
  });
  return found;
}

bool runWith(Host &h, const char *id, std::initializer_list<std::pair<const char *, coredcc::BlockHandle>> pointers)
{
  coredcc::Context &ctx = h.context();
  const coredcc::CommandDef *def = ctx.runtime().ext<coredcc::CommandRegistry>().find(id);
  coredcc::PropertyBag in = def->newInputs();
  for (const auto &[name, b] : pointers) {
    if (!checkOk(in.set(name, coredcc::detail::pointerTo(*ctx.library(), b)), name)) {
      return false;
    }
  }
  return checkOk(ctx.executor()->run(ctx, *def, std::move(in)).status(), id);
}

bool sceneDocument(const fs::path &dir)
{
  const fs::path file = fs::path(FORGEDCC_TEST_DATA) / "scene_lights_v1.coredcc";
  std::vector<uint8_t> bytes;
  if (!readFile(file, &bytes)) {
    printf("FAILED: reading %s\n", file.string().c_str());
    return false;
  }
  Host *h = newEmptyDocument();
  const bool loaded =
      checkOk(coredcc::loadLibrary(h->context(), std::span<const uint8_t>(bytes.data(), bytes.size())).status(),
              "loading scene_lights_v1") &&
      checkOk(useFirstScene(*h), "its scene");
  RenderSettings s;
  s.width = 480;
  s.height = 320;
  const bool ok = loaded && renderInto(*h, s, dir, "scene");
  litestl::alloc::Delete(h);
  return ok;
}

/* tests/data/scene_materials_v1.coredcc, with the default settings and with the preset "studio". */
bool materialsDocument(const fs::path &dir)
{
  const fs::path file = fs::path(FORGEDCC_TEST_DATA) / "scene_materials_v1.coredcc";
  std::vector<uint8_t> bytes;
  if (!readFile(file, &bytes)) {
    printf("FAILED: reading %s\n", file.string().c_str());
    return false;
  }
  Host *h = newEmptyDocument();
  bool ok =
      checkOk(coredcc::loadLibrary(h->context(), std::span<const uint8_t>(bytes.data(), bytes.size())).status(),
              "loading scene_materials_v1") &&
      checkOk(useFirstScene(*h), "its scene");
  RenderSettings s;
  s.width = 480;
  s.height = 320;
  ok = ok && renderInto(*h, s, dir, "materials");
  ok = ok && checkOk(s.usePreset("studio"), "the preset") && renderInto(*h, s, dir, "materials_studio");
  litestl::alloc::Delete(h);
  return ok;
}

bool saveMaterials(const char *path)
{
  Host h;
  if (!checkOk(materials_v1::makeScene(h), "the scene")) {
    return false;
  }
  coredcc::Result<litestl::util::Vector<uint8_t>> bytes = coredcc::saveLibrary(*h.context().library());
  if (!checkOk(bytes.status(), "saving") || !writeFile(path, bytes->data(), size_t(bytes->size()))) {
    return false;
  }
  const std::string text = std::string("scene_materials_v1.coredcc: written by forgedcc_render_dump save-materials on "
                                       "2026-12-21, before subsurface scattering (materials_v1.h says what it holds).\n\n") +
                           materials_v1::describe(h).c_str();
  return writeFile(std::string(path) + ".txt", text.data(), text.size());
}

bool networkDocument(const fs::path &dir)
{
  Host h;
  if (!checkOk(addBoxAt(h, "plain", 1.0, -1.2, 0.0, 0.0), "a box") ||
      !checkOk(addBoxAt(h, "shaded", 1.0, 0.4, 0.0, 0.0), "a box") ||
      !checkOk(coredcc::invoke(h.context(), "render.material.new(name='M' baseColor=(0.2, 0.5, 0.9) roughness=0.4)")
                   .status(),
               "a material") ||
      !runWith(h, renderkit::kAssignMaterialCommand,
               {{"target", named(h, coredcc::kObjectType, "shaded")},
                {"material", named(h, renderkit::kMaterialType, "M")}}) ||
      !runWith(h, renderkit::kNewNetworkCommand, {{"material", named(h, renderkit::kMaterialType, "M")}}))
  {
    return false;
  }
  coredcc::GraphDef *d = coredcc::graphDefOf(
      *h.context().library(),
      renderkit::materialNetwork(*h.context().library(), named(h, renderkit::kMaterialType, "M")));
  coredcc::NodeId p;
  d->forEachNode([&](const coredcc::GraphNode &n) {
    p = p.isNull() && strcmp(n.typeName().c_str(), renderkit::kShaderPrincipledNode) == 0 ? n.id() : p;
  });
  if (!checkOk(d->setLiteral(p, "metallic", coredcc::PropValue::ofFloat(0.7)), "metallic") ||
      !checkOk(d->setLiteral(p, "roughness", coredcc::PropValue::ofFloat(0.25)), "roughness"))
  {
    return false;
  }
  RenderSettings s;
  s.width = 400;
  s.height = 300;
  return renderInto(h, s, dir, "network");
}

bool saveScene(const char *path)
{
  Host h;
  coredcc::Context &ctx = h.context();
  if (!checkOk(addBoxAt(h, "floor", 8.0, -4.0, -4.0, -8.0), "the floor") ||
      !checkOk(addBoxAt(h, "a", 1.0, -1.5, -0.5, 0.0), "box a") ||
      !checkOk(addBoxAt(h, "b", 0.8, 0.6, 0.2, 0.0), "box b") || !checkOk(lights_v1::addLights(ctx, true), "the lights") ||
      !checkOk(lights_v1::setUnusedMembers(ctx), "their unused members") ||
      !checkOk(coredcc::invoke(ctx, "render.camera.newObject(name='Cam' location=(5.0, -7.0, 4.0))").status(),
               "the camera"))
  {
    return false;
  }
  const coredcc::CommandDef *def = ctx.runtime().ext<coredcc::CommandRegistry>().find(renderkit::kLookAtCommand);
  coredcc::PropertyBag in = def->newInputs();
  if (!checkOk(in.set("object", coredcc::detail::pointerTo(*ctx.library(), named(h, coredcc::kObjectType, "Cam"))),
               "the camera's object") ||
      !checkOk(in.set("target", coredcc::PropValue::ofVec3(0.0, 0.0, 0.5)), "its target") ||
      !checkOk(ctx.executor()->run(ctx, *def, std::move(in)).status(), "looking at the boxes"))
  {
    return false;
  }
  return checkOk(lights_v1::save(ctx, path,
                                 "scene_lights_v2.coredcc: written by forgedcc_render_dump save-scene on 2026-12-19, "
                                 "before stage 6b. UberTopo boxes 'floor' (8, corner (-4, -4, -8)), 'a' (1, corner "
                                 "(-1.5, -0.5, 0)) and 'b' (0.8, corner (0.6, 0.2, 0)); camera 'Cam' at (5, -7, 4) "
                                 "looking at (0, 0, 0.5), EV100 15. Lights: Sun at (3, -4, 6) looking at the origin, "
                                 "Bulb at (1.5, -2, 2.5), Lamp at (-2, 1, 2), Sky and Studio at the origin."),
                 "saving");
}

int compare(const fs::path &before, const fs::path &after)
{
  int same = 0, differ = 0;
  for (const auto &e : fs::directory_iterator(before)) {
    if (!e.is_regular_file()) {
      continue;
    }
    std::vector<uint8_t> a, b;
    const fs::path other = after / e.path().filename();
    if (!readFile(e.path(), &a) || !readFile(other, &b)) {
      printf("missing: %s\n", other.string().c_str());
      differ++;
      continue;
    }
    size_t bytes = a.size() == b.size() ? 0 : std::max(a.size(), b.size());
    for (size_t i = 0; i < std::min(a.size(), b.size()); i++) {
      bytes += a[i] != b[i] ? 1 : 0;
    }
    if (bytes != 0) {
      printf("differs: %s (%zu bytes of %zu)\n", e.path().filename().string().c_str(), bytes, a.size());
      differ++;
    }
    else {
      same++;
    }
  }
  printf("%d files the same, %d differ or are missing\n", same, differ);
  return differ == 0 && same > 0 ? 0 : 1;
}

} // namespace

/* 1,000 boxes on a field of 60 by 60 and a floor, each colored by its group of casters, which the first frame makes. */
bool writeGroups(const char *png, bool hardware)
{
  gpu::Device dev;
  if (!checkOk(dev.init(hardware ? gpu::AdapterChoice::Hardware : gpu::AdapterChoice::Warp), "the device")) {
    return false;
  }
  Renderer r(dev);
  if (!checkOk(r.init(), "the renderer")) {
    return false;
  }
  RenderWorld w;
  w.meshes.append(render::testing::makePlane(1, 34, 34));
  w.meshes.append(render::testing::makeBox(2, float3(0.5f, 0.5f, 0.5f)));
  w.objects.append(rtest::object(1, 1, Mat4d(), float3(0.8f, 0.8f, 0.8f), 0.0f, 0.8f));
  uint64_t state = 0x2545f4914f6cdd1dull;
  auto next = [&state]() {
    state = state * 6364136223846793005ull + 1442695040888963407ull;
    return double(state >> 11) / double(1ull << 53);
  };
  for (uint32_t i = 0; i < 1000; i++) {
    const double x = -30 + 60 * next(), y = -30 + 60 * next(), size = 0.3 + 0.9 * next();
    w.objects.append(rtest::object(10 + i, 2,
                                   Mat4d::translation(double3(x, y, 0.5 * size)) *
                                       Mat4d::scaling(double3(size, size, size)),
                                   float3(0.5f, 0.5f, 0.5f), 0.0f, 0.6f));
  }
  /* From the side the shadows fall toward: the sun shines along +x and +y. */
  w.camera.world = lookAt(double3(20, 52, 36), double3(0, 0, 0), double3(0, 0, 1));
  w.camera.fovY = 0.8;
  w.lights.sun.direction = float3(0.35f, 0.5f, -1.0f);
  w.lights.sun.intensity = 3.0f;
  w.lights.sun.shadowed = true;
  w.lights.environment.color = float3(0.25f, 0.3f, 0.4f);
  FrameSettings fs;
  fs.width = 1024;
  fs.height = 768;
  RenderCache cache(dev);
  FrameOutputs out;
  if (!checkOk(r.render(cache, w, fs, &out), "the first frame")) {
    return false;
  }
  /* A hue a group, the floor's group left grey. */
  const float3 palette[] = {{0.9f, 0.3f, 0.2f}, {0.2f, 0.6f, 0.9f}, {0.3f, 0.8f, 0.3f}, {0.9f, 0.8f, 0.2f},
                            {0.7f, 0.3f, 0.8f}, {0.2f, 0.8f, 0.8f}, {0.9f, 0.5f, 0.7f}, {0.5f, 0.4f, 0.2f}};
  const auto &groups = cache.castGroups();
  for (int g = 0; g < int(groups.size()); g++) {
    for (const RenderCache::CastItem &item : groups[g].items) {
      for (RenderObject &o : w.objects) {
        if (o.id == item.id && o.id != 1) {
          o.material.baseColor = palette[g % 8];
        }
      }
    }
  }
  if (!checkOk(r.render(cache, w, fs, &out), "the colored frame")) {
    return false;
  }
  printf("%d groups of casters, %u casters drawn into %u map(s); passes:", int(groups.size()), out.counts.castersDrawn,
         out.counts.shadowMaps);
  for (const char *p : out.passes) {
    printf(" %s", p);
  }
  printf("; the sun's map covers %.3f units a texel\n", out.shadow.texelWorld);
  return checkOk(output::writeDisplay(png, out.display), png);
}

/* 300 boxes on a field of 24 by 24 and a floor, under 6 colored point lights that cast shadows, and a dim environment. */
bool writeLights(const char *png, bool hardware)
{
  gpu::Device dev;
  if (!checkOk(dev.init(hardware ? gpu::AdapterChoice::Hardware : gpu::AdapterChoice::Warp), "the device")) {
    return false;
  }
  Renderer r(dev);
  if (!checkOk(r.init(), "the renderer")) {
    return false;
  }
  RenderWorld w;
  w.meshes.append(render::testing::makePlane(1, 16, 16));
  w.meshes.append(render::testing::makeBox(2, float3(0.5f, 0.5f, 0.5f)));
  w.objects.append(rtest::object(1, 1, Mat4d(), float3(0.8f, 0.8f, 0.8f), 0.0f, 0.8f));
  uint64_t state = 0x9e3779b97f4a7c15ull;
  auto next = [&state]() {
    state = state * 6364136223846793005ull + 1442695040888963407ull;
    return double(state >> 11) / double(1ull << 53);
  };
  for (uint32_t i = 0; i < 300; i++) {
    const double x = -12 + 24 * next(), y = -12 + 24 * next(), size = 0.3 + 0.9 * next();
    w.objects.append(rtest::object(10 + i, 2,
                                   Mat4d::translation(double3(x, y, 0.5 * size)) *
                                       Mat4d::scaling(double3(size, size, size * (1.0 + 2.0 * next()))),
                                   float3(0.7f, 0.7f, 0.7f), 0.0f, 0.6f));
  }
  const float3 colors[] = {{1.0f, 0.45f, 0.3f}, {0.35f, 0.6f, 1.0f}, {0.5f, 1.0f, 0.45f},
                           {1.0f, 0.85f, 0.4f}, {0.85f, 0.45f, 1.0f}, {0.4f, 1.0f, 0.95f}};
  for (int i = 0; i < 6; i++) {
    PointLight p;
    const double a = 2.0 * 3.14159265358979 * i / 6.0;
    p.position = double3(7.0 * std::cos(a), 7.0 * std::sin(a), 2.0 + 0.4 * i);
    p.color = colors[i];
    p.intensity = 25.0f;
    p.shadowed = true;
    w.lights.points.append(p);
  }
  w.camera.world = lookAt(double3(14, -22, 17), double3(0, 0, 0), double3(0, 0, 1));
  w.camera.fovY = 0.8;
  w.lights.sun.intensity = 0.0f;
  w.lights.environment.color = float3(0.02f, 0.025f, 0.035f);
  FrameSettings fs;
  fs.width = 1024;
  fs.height = 768;
  RenderCache cache(dev);
  FrameOutputs out;
  if (!checkOk(r.render(cache, w, fs, &out), "the frame")) {
    return false;
  }
  printf("%u shadowed lights, %u casters drawn into %u map(s)\n", out.counts.shadowedLights, out.counts.castersDrawn,
         out.counts.shadowMaps);
  return checkOk(output::writeDisplay(png, out.display), png);
}

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  const char *mode = argc > 1 ? argv[1] : "";
  if (strcmp(mode, "compare") == 0 && argc > 3) {
    return compare(argv[2], argv[3]);
  }
  if (strcmp(mode, "save-scene") == 0 && argc > 2) {
    return saveScene(argv[2]) ? 0 : 1;
  }
  if (strcmp(mode, "save-materials") == 0 && argc > 2) {
    return saveMaterials(argv[2]) ? 0 : 1;
  }
  if (strcmp(mode, "groups") == 0 && argc > 2) {
    const bool hardware = argc > 3 && strcmp(argv[3], "hardware") == 0;
    return checkOk(gpu::loadLibraries(), "loading the GPU DLLs") && writeGroups(argv[2], hardware) ? 0 : 1;
  }
  if (strcmp(mode, "lights") == 0 && argc > 2) {
    const bool hardware = argc > 3 && strcmp(argv[3], "hardware") == 0;
    return checkOk(gpu::loadLibraries(), "loading the GPU DLLs") && writeLights(argv[2], hardware) ? 0 : 1;
  }
  if (strcmp(mode, "write") != 0 || argc < 3) {
    printf("usage: forgedcc_render_dump write <dir> [warp|hardware]\n"
           "       forgedcc_render_dump compare <before> <after>\n"
           "       forgedcc_render_dump groups <png> [warp|hardware]\n"
           "       forgedcc_render_dump lights <png> [warp|hardware]\n"
           "       forgedcc_render_dump save-scene <file>\n"
           "       forgedcc_render_dump save-materials <file>\n");
    return 1;
  }
  const fs::path dir = argv[2];
  const bool hardware = argc > 3 && strcmp(argv[3], "hardware") == 0;
  std::error_code ec;
  fs::create_directories(dir, ec);
#ifdef _WIN32
  _putenv_s("FORGEDCC_ADAPTER", hardware ? "hardware" : "warp");
#endif
  if (!checkOk(gpu::loadLibraries(), "loading the GPU DLLs")) {
    return 1;
  }
  const bool ok = writeWorlds(dir, hardware) && sceneDocument(dir) && networkDocument(dir) && materialsDocument(dir);
  printf(ok && rtest::failures == 0 ? "written\n" : "FAILED\n");
  return ok && rtest::failures == 0 ? 0 : 1;
}
