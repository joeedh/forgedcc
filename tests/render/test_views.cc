/* Views, hiding and sheets through forgedcc::render (see
 * docs/renderer/readable-data.md).
 *
 *   forgedcc_view_tests views|hide|sheet|unreadable warp|hardware
 *
 * - views: an L of two boxes from each of the 7 named views gives the ids that rays cast in C++ give, away from
 *   edges; in the six straight views its outline fills the picture within 2 pixels of the 5% margin.
 * - hide: hiding a box draws the picture of a document without it; showing it again uploads no mesh; a name that
 *   isn't an object is refused, naming it.
 * - sheet: each tile of "front, top, right, iso" equals its view drawn alone, with positionAt by tile; drawn again,
 *   the sheet encodes no bundle; useCameraOf refuses it. The place that five views leave has the background's color.
 * - unreadable: an object whose geometry can't be read is left out with a warning, once in a sheet; hiding or isolating it is
 *   accepted, framing on it is refused with the reason.
 * Exits 0 on success, 1 on a failure, 77 when asked for hardware on a machine that has none. */
#include "mesh_block.h"

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/host/host.h"
#include "forgedcc/host/render_api.h"
#include "forgedcc/render/view.h"

#include "coredcc/api/ref_text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

using namespace forgedcc;
using coredcc::Status;
using litestl::math::double3;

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

bool checkOk(const Status &s, const char *what)
{
  if (!s.ok()) {
    printf("FAILED: %s: %s\n", what, s.toString().c_str());
    failures++;
  }
  return s.ok();
}

/* The L: a box of 2 at the origin and one of 1 beside it in +x. */
struct Box {
  double lo[3], hi[3];
};
const Box kL[2] = {{{0, 0, 0}, {2, 2, 2}}, {{2, 0, 0}, {3, 1, 1}}};

bool addL(Host &h)
{
  return checkOk(addBoxAt(h, "a", 2.0, 0.0, 0.0, 0.0), "box a") && checkOk(addBoxAt(h, "b", 1.0, 2.0, 0.0, 0.0), "box b");
}

/* The nearest box along the ray, or -1. */
int castRay(const render::Ray &r)
{
  int best = -1;
  double bestT = 1e300;
  for (int b = 0; b < 2; b++) {
    double t0 = -1e300, t1 = 1e300;
    for (int k = 0; k < 3; k++) {
      if (r.direction[k] == 0.0) {
        if (r.origin[k] < kL[b].lo[k] || r.origin[k] > kL[b].hi[k]) {
          t0 = 1e300;
        }
        continue;
      }
      const double a = (kL[b].lo[k] - r.origin[k]) / r.direction[k], c = (kL[b].hi[k] - r.origin[k]) / r.direction[k];
      t0 = std::max(t0, std::min(a, c));
      t1 = std::min(t1, std::max(a, c));
    }
    if (t0 <= t1 && t1 > 0.0 && t0 < bestT) {
      bestT = t0;
      best = b;
    }
  }
  return best;
}

render::RenderCamera cameraOf(const RenderResult &r)
{
  render::RenderCamera c;
  c.projection = r.orthographic ? render::Projection::Orthographic : render::Projection::Perspective;
  c.world = render::Mat4d::fromColumns(r.cameraWorld);
  c.fovY = r.fovY;
  c.orthoHeight = r.orthoHeight;
  return c;
}

RenderSettings viewSettings(const char *view, int w, int h)
{
  RenderSettings s;
  s.width = w;
  s.height = h;
  s.view = view;
  s.picture = false;
  s.ids = true;
  s.depth = true;
  return s;
}

void testViews()
{
  Host h;
  if (!addL(h)) {
    return;
  }
  const int w = 96, ht = 64;
  for (const char *view : {"front", "back", "left", "right", "top", "bottom", "iso"}) {
    RenderResult r = renderDocument(h, viewSettings(view, w, ht));
    if (!checkOk(r.status, view)) {
      continue;
    }
    const render::RenderCamera cam = cameraOf(r);
    /* Which rendered id each box has, from the pixels where both agree. */
    int idOf[2] = {-1, -1};
    std::string ref(size_t(w * ht), '\0');
    for (int y = 0; y < ht; y++) {
      for (int x = 0; x < w; x++) {
        const int b = castRay(render::pixelRay(cam, w, ht, x + 0.5, y + 0.5));
        ref[size_t(y * w + x)] = char(b + 1);
        if (b >= 0 && idOf[b] < 0) {
          idOf[b] = r.idAt(x, y);
        }
      }
    }
    int interior = 0, wrong = 0, x0 = w, x1 = -1, y0 = ht, y1 = -1;
    for (int y = 0; y < ht; y++) {
      for (int x = 0; x < w; x++) {
        const int id = r.idAt(x, y);
        if (id > 0) {
          x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
        }
        /* Only where the reference is the same in the 3x3 around: rays on an edge may go either way. */
        bool uniform = true;
        for (int dy = -1; dy <= 1; dy++) {
          for (int dx = -1; dx <= 1; dx++) {
            const int i = std::clamp(x + dx, 0, w - 1), j = std::clamp(y + dy, 0, ht - 1);
            uniform = uniform && ref[size_t(j * w + i)] == ref[size_t(y * w + x)];
          }
        }
        if (!uniform) {
          continue;
        }
        interior++;
        const int b = ref[size_t(y * w + x)] - 1;
        wrong += (b < 0 ? id != 0 : id != idOf[b]) ? 1 : 0;
      }
    }
    const double spanX = x1 - x0 + 1, spanY = y1 - y0 + 1;
    const double fillX = fabs(spanX - w / 1.05), fillY = fabs(spanY - ht / 1.05);
    const double offX = fabs((x0 + x1 + 1) * 0.5 - w * 0.5), offY = fabs((y0 + y1 + 1) * 0.5 - ht * 0.5);
    printf("%-6s: %d of %d pixels away from edges differ from the rays; outline %gx%g at (%d, %d), %.1f and %.1f from "
           "the margin, %.1f and %.1f off centre\n",
           view, wrong, interior, spanX, spanY, x0, y0, fillX, fillY, offX, offY);
    /* From the left, box b is behind box a: the rays see one box there. */
    CHECK(wrong == 0 && interior > w * ht / 2 && idOf[0] > 0 && idOf[1] != 0);
    if (strcmp(view, "iso") != 0) {
      CHECK(std::min(fillX, fillY) <= 2.0 && offX <= 2.0 && offY <= 2.0);
    }
  }
  /* Errors that say what to do. */
  RenderSettings bad = viewSettings("side", w, ht);
  RenderResult r = renderDocument(h, bad);
  CHECK(!r.status.ok() && strstr(r.status.message(), "front, back, left, right, top, bottom or iso") != nullptr);
  RenderSettings both = viewSettings("top", w, ht);
  both.lookFrom(5, 5, 5, 0, 0, 0);
  r = renderDocument(h, both);
  printf("view with lookFrom: %s\n", r.status.toString().c_str());
  CHECK(!r.status.ok() && strstr(r.status.message(), "frameAll is false") != nullptr);
}

bool sameBytes(const litestl::util::Vector<uint32_t> &a, const litestl::util::Vector<uint32_t> &b)
{
  return a.size() == b.size() && a.size() > 0 && memcmp(a.data(), b.data(), a.size() * 4) == 0;
}

void testHide()
{
  Host both, one;
  if (!addL(both) || !checkOk(addBoxAt(one, "a", 2.0, 0.0, 0.0, 0.0), "box a alone")) {
    return;
  }
  RenderSettings s;
  s.width = 96;
  s.height = 64;
  s.ids = true;
  RenderResult first = renderDocument(both, s);
  if (!checkOk(first.status, "both boxes") || first.ids().size() != 2) {
    CHECK(first.ids().size() == 2);
    return;
  }
  const litestl::util::string boxB = first.objectOf(2);
  RenderSettings hiding = s;
  hiding.hide(boxB);
  RenderResult hidden = renderDocument(both, hiding);
  RenderResult alone = renderDocument(one, s);
  if (!checkOk(hidden.status, "box b hidden") || !checkOk(alone.status, "box a alone")) {
    return;
  }
  printf("box b hidden: %s the picture of box a alone, ids %s; %d objects in the id table\n",
         sameBytes(hidden.displayPixels, alone.displayPixels) ? "the same as" : "NOT the same as",
         sameBytes(hidden.idPixels, alone.idPixels) ? "the same" : "different", int(hidden.ids().size()));
  CHECK(sameBytes(hidden.displayPixels, alone.displayPixels) && sameBytes(hidden.idPixels, alone.idPixels));
  CHECK(hidden.ids().size() == 1 && hidden.meshesUploaded == 0);
  hiding.showAll();
  RenderResult shown = renderDocument(both, hiding);
  printf("shown again: %d meshes uploaded, %d built, %d bundles encoded\n", shown.meshesUploaded, shown.meshesBuilt,
         shown.bundlesEncoded);
  CHECK(shown.status.ok() && shown.meshesUploaded == 0 && shown.meshesBuilt == 0 &&
        sameBytes(shown.displayPixels, first.displayPixels));
  RenderSettings iso = s;
  iso.isolate(first.objectOf(1));
  RenderResult isolated = renderDocument(both, iso);
  CHECK(isolated.status.ok() && sameBytes(isolated.displayPixels, alone.displayPixels));
  /* What would be drawn, without drawing: the whole scene's id table, whatever was hidden last. */
  const RenderResult drawn = drawnObjects(both);
  CHECK(drawn.status.ok() && drawn.ids().size() == 2 && first.ids().size() == 2 && drawn.displayPixels.size() == 0);
  for (int i = 0; i < int(drawn.ids().size()) && i < int(first.ids().size()); i++) {
    CHECK(drawn.ids()[i] == first.ids()[i] && drawn.objectOf(drawn.ids()[i]) == first.objectOf(first.ids()[i]));
  }
  RenderSettings wrong = s;
  wrong.hide("objects[\"nothing\"]");
  RenderResult refused = renderDocument(both, wrong);
  printf("hiding what isn't there: %s\n", refused.status.toString().c_str());
  CHECK(refused.status.code() == coredcc::StatusCode::NotFound &&
        strstr(refused.status.message(), "hide names 'objects[\"nothing\"]'") != nullptr);
}

void testSheet()
{
  Host h;
  if (!addL(h)) {
    return;
  }
  const int w = 64, ht = 48;
  RenderSettings s;
  s.width = w;
  s.height = ht;
  s.ids = s.depth = true;
  RenderResult sheet = renderSheet(h, s, "front, top, right, iso");
  if (!checkOk(sheet.status, "the sheet")) {
    return;
  }
  CHECK(sheet.width == 2 * w && sheet.height == 2 * ht);
  const char *names[4] = {"front", "top", "right", "iso"};
  int differ = 0, positions = 0;
  for (int i = 0; i < 4; i++) {
    RenderSettings one = s;
    one.view = names[i];
    RenderResult r = renderDocument(h, one);
    if (!checkOk(r.status, names[i])) {
      return;
    }
    const int ox = (i % 2) * w, oy = (i / 2) * ht;
    CHECK(strcmp(sheet.tileAt(ox + 3, oy + 3).c_str(), names[i]) == 0);
    for (int y = 0; y < ht; y++) {
      for (int x = 0; x < w; x++) {
        differ += sheet.idAt(ox + x, oy + y) != r.idAt(x, y) || sheet.depthAt(ox + x, oy + y) != r.depthAt(x, y) ||
                          sheet.colorAt(ox + x, oy + y) != r.colorAt(x, y)
                      ? 1
                      : 0;
        const double3 a = sheet.positionAt(ox + x, oy + y), b = r.positionAt(x, y);
        positions += a[0] != b[0] || a[1] != b[1] || a[2] != b[2] ? 1 : 0;
      }
    }
  }
  RenderResult again = renderSheet(h, s, "front, top, right, iso");
  RenderSettings copy = s;
  const Status refused = copy.useCameraOf(sheet);
  printf("tiles: %d pixels differ from the views drawn alone, %d positions; drawn again, %d bundles encoded; "
         "useCameraOf: %s\n",
         differ, positions, again.bundlesEncoded, refused.toString().c_str());
  CHECK(differ == 0 && positions == 0 && again.status.ok() && again.bundlesEncoded == 0);
  CHECK(strstr(refused.message(), "This result is a sheet of 4 views. Render one view to use its camera.") != nullptr);
  /* For people to look at: FORGEDCC_RENDER_OUT names a directory to write a larger sheet to. */
  if (const char *keep = getenv("FORGEDCC_RENDER_OUT")) {
    RenderSettings big;
    big.width = 384;
    big.height = 288;
    big.displayPath = (std::string(keep) + "/render-sheet.png").c_str();
    checkOk(renderSheet(h, big, "front, top, right, iso").status, "the sheet to look at");
  }
  CHECK(sheet.tileAt(-1, 0).size() == 0 && renderSheet(h, s, "front, sideways").status.code() ==
                                                coredcc::StatusCode::InvalidArgument);
}

/* Five views in a grid of 3 × 2: the sixth place looks like background, and has no view, id or depth. */
void testSheetRest()
{
  Host h;
  if (!addL(h)) {
    return;
  }
  const int w = 64, ht = 48;
  for (const bool transparent : {false, true}) {
    RenderSettings s;
    s.width = w;
    s.height = ht;
    s.ids = s.depth = true;
    s.transparent = transparent;
    const RenderResult sheet = renderSheet(h, s, "iso, front, right, top, bottom");
    if (!checkOk(sheet.status, "a sheet of five")) {
      return;
    }
    CHECK(sheet.width == 3 * w && sheet.height == 2 * ht && sheet.idAt(w, ht) == 0);
    const auto background = sheet.colorAt(w, ht);
    int differ = 0;
    for (int y = ht; y < 2 * ht; y++) {
      for (int x = 2 * w; x < 3 * w; x++) {
        differ += sheet.colorAt(x, y) != background || sheet.idAt(x, y) != 0 || sheet.depthAt(x, y) != 0.0 ? 1 : 0;
      }
    }
    const uint32_t color = uint32_t(background);
    printf("a sheet of five%s: %d pixels of the sixth place differ from the background, 0x%08x\n",
           transparent ? ", transparent" : "", differ, unsigned(color));
    CHECK(differ == 0 && sheet.tileAt(2 * w + 3, ht + 3).size() == 0);
    CHECK(transparent ? color >> 24 == 0 : color >> 24 == 0xff && (color & 0xffffff) != 0);
  }
}

void testUnreadable()
{
  Host h;
  coredcc::BlockHandle data;
  if (!addL(h) || !checkOk(meshblock::addKit(h), "the kit")) {
    return;
  }
  meshblock::Mesh *m = meshblock::addMesh(h, "Broken", &data);
  CHECK(m != nullptr);
  if (m == nullptr) {
    return;
  }
  m->refuses = "the mesh is torn in half";
  const auto warned = [](const RenderResult &r) {
    int n = 0;
    for (const litestl::util::string &w : r.warningList) {
      n += strstr(w.c_str(), "'Broken' wasn't drawn") != nullptr && strstr(w.c_str(), "torn in half") != nullptr ? 1 : 0;
    }
    return n;
  };
  const RenderSettings plain = viewSettings("iso", 64, 48);
  const RenderResult all = renderDocument(h, plain);
  if (!checkOk(all.status, "without the broken one")) {
    return;
  }
  CHECK(warned(all) == 1 && std::count(all.idPixels.begin(), all.idPixels.end(), 0u) < 64 * 48);

  std::string broken;
  h.context().library()->forEach([&](coredcc::BlockHandle b, const coredcc::Datablock &d) {
    if (d.type() == coredcc::TypeId::of(coredcc::kObjectType) && strcmp(d.name().c_str(), "Broken") == 0) {
      broken = coredcc::formatRef(h.context().runtime(), *coredcc::detail::pointerTo(*h.context().library(), b).tryPointer()).c_str();
    }
  });
  printf("the broken one: %s\n", broken.c_str());
  RenderSettings hide = plain;
  hide.hide(broken.c_str());
  const RenderResult hidden = renderDocument(h, hide);
  CHECK(checkOk(hidden.status, "hiding it") && hidden.idPixels.size() == all.idPixels.size() &&
        std::equal(hidden.idPixels.begin(), hidden.idPixels.end(), all.idPixels.begin()));
  RenderSettings alone = plain;
  alone.isolate(broken.c_str());
  const RenderResult isolated = renderDocument(h, alone);
  CHECK(checkOk(isolated.status, "isolating it") &&
        std::count(isolated.idPixels.begin(), isolated.idPixels.end(), 0u) == 64 * 48);
  RenderSettings frame = plain;
  frame.frameOn = broken.c_str();
  const RenderResult framed = renderDocument(h, frame);
  printf("framed on: %s\n", framed.status.ok() ? "ok" : framed.status.message());
  CHECK(!framed.status.ok() && strstr(framed.status.message(), "couldn't be drawn") != nullptr);
  RenderSettings wrong = plain;
  wrong.hide("nobody");
  CHECK(!renderDocument(h, wrong).status.ok());

  const RenderResult sheet = renderSheet(h, plain, "front, top, right, iso");
  CHECK(checkOk(sheet.status, "a sheet") && warned(sheet) == 1);
}

} // namespace

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  const char *which = argc > 1 ? argv[1] : "";
  const bool hardware = argc > 2 && strcmp(argv[2], "hardware") == 0;
  if (hardware) {
    if (!checkOk(gpu::loadLibraries(), "loading the GPU DLLs")) {
      return 1;
    }
    gpu::Device probe;
    const Status s = probe.init(gpu::AdapterChoice::Hardware);
    if (!s.ok() || probe.adapter().type == WGPUAdapterType_CPU) {
      printf("no hardware adapter: %s\n", s.ok() ? probe.adapter().toString().c_str() : s.message());
      return 77;
    }
  }
#ifdef _WIN32
  _putenv_s("FORGEDCC_ADAPTER", hardware ? "hardware" : "warp");
#endif
  if (strcmp(which, "views") == 0) {
    testViews();
  }
  else if (strcmp(which, "hide") == 0) {
    testHide();
  }
  else if (strcmp(which, "unreadable") == 0) {
    testUnreadable();
  }
  else if (strcmp(which, "sheet") == 0) {
    testSheet();
    testSheetRest();
  }
  else {
    printf("usage: forgedcc_view_tests views|hide|sheet|unreadable warp|hardware\n");
    return 1;
  }
  printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
  return failures == 0 ? 0 : 1;
}
