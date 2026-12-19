/* Comparing two renders (stage 3c of docs/plans/2026-12-17-renderer-pipeline-implementation.md), run by
 * forgedcc_scene_tests:
 * - scene_compare_moved: one box of ten moved by an edit. With the camera framed again, the comparison is refused
 *   naming the camera; with useCameraOf, the changed pixels are exactly those the box covers in either render,
 *   their bounds are the box's two places projected by the camera, and the objects and faces named are the box's
 *   alone. Writes scene_compare.png.
 * - scene_compare_same: one document drawn twice, framed each time, is the same, with no shaded pixel.
 * - scene_compare_triangulation: an L whose end face is triangulated another way, by an edit that puts a vertex in
 *   the middle of one of its edges, is the same, although its depths differ in many pixels; the L moved 1 mm toward
 *   the camera by another edit is not. The same L in a second document differs everywhere: its object has another
 *   name.
 * - scene_compare_tolerance: the same edge split from three camera heights at 256, 512 and 1024 wide is the same in all
 *   nine, and the table of how far the depth moved is printed (stage 3c's measurements).
 * - scene_compare_small_move: the L moved along its end face's normal by 1/8 of a pixel's footprint changes that
 *   face's pixels, and not the top's, which slides in its own plane; moved by 1/64 it is the same. At 256 and 1024
 *   wide in perspective, and 512 wide orthographic.
 * - scene_compare_grazing: a slab's top seen almost edge-on (|cos θ| about the 1/64 floor and above): its edge split
 *   is the same, and a move of 1/8 of a footprint along its normal changes its pixels.
 * - scene_compare_edges: made-up results, without a GPU. A face's edge moved by 1 pixel at the same depth is the same
 *   (another triangulation's snapped vertices do that); moved by 2 pixels, or by 1 with the depth 1/16 of a footprint
 *   off, it is a change; a face renamed is a change at every one of its pixels, and so are normals tilted on one face.
 * - scene_compare_refused: a failed render, a sheet, other sizes, ids, depth or normals missing, and faces in one
 *   result only are refused, each with its own message. */
#include "doc_solids.h"
#include "scene_cases.h"

#include "forgedcc/host/host.h"
#include "forgedcc/host/render_api.h"
#include "forgedcc/render/view.h"

#include "coredcc/api/ref_text.h"
#include "coredcc/base/kit.h"
#include "coredcc/command/executor.h"
#include "coredcc/lib/block_list.h"
#include "coredcc/lib/library.h"
#include "coredcc/scene/commands.h"

#include "ubertopo/dcc/edit_command.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <span>
#include <string>

#define CHECK(expr) check((expr), #expr)

namespace sceneTests {

namespace {

using forgedcc::Host;
using forgedcc::RenderDifference;
using forgedcc::RenderResult;
using forgedcc::RenderSettings;
namespace render = forgedcc::render;
namespace dcc = ubertopo::dcc;

/* test.splitEdge: puts a vertex in the middle of the edge from the complex's vertex `vertex` along x, so both faces
 * on it are triangulated again, with the same surface. */
struct SplitEdge : dcc::EditCommand<double, SplitEdge> {
  static constexpr const char *kLabel = "test.splitEdge";
  coredcc::Result<coredcc::BlockHandle> target(coredcc::Context &ctx) const
  {
    return block_input(ctx);
  }
  coredcc::Status edit(dcc::EditSession<double> &s, coredcc::Context &ctx)
  {
    const uint32_t row = uint32_t(ctx.inputs()->get("vertex")->asInt());
    CDCC_TRY(s.txn("split an edge", [&](ubertopo::topo::Editor<double> &ed) {
      const auto &c = ed.complex();
      const ubertopo::topo::VertRef v(row);
      ubertopo::topo::EdgeRef along;
      c.for_each_edge_at(v, [&](ubertopo::topo::EdgeRef e) {
        const auto ends = c.edge_verts(e);
        const auto &a = c.pos(ends[0]), &b = c.pos(ends[1]);
        if (a[1] == b[1] && a[2] == b[2]) {
          along = e;
        }
      });
      const auto ends = c.edge_verts(along);
      const auto &a = c.pos(ends[0]), &b = c.pos(ends[1]);
      typename ubertopo::topo::Editor<double>::Point mid = a;
      for (int i = 0; i < 3; i++) {
        mid[i] = 0.5 * (a[i] + b[i]);
      }
      return ed.split_edge(along, mid);
    }));
    return s.rebuild_regions();
  }
  static litestl::binding::types::Struct<SplitEdge> *defineBindings()
  {
    auto *st = new litestl::binding::types::Struct<SplitEdge>("test::SplitEdge", sizeof(SplitEdge));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }
};

/* Splits the edge along x at vertex @p vertex of `name`'s complex (test.splitEdge, in a kit of its own: the host is
 * strict). */
bool splitEdge(Host &h, const char *name, int vertex = 0)
{
  coredcc::Context &ctx = h.context();
  coredcc::KitDef def("forgedcc_compare_tests");
  def.version(1).uiName("forgedcc_compare_tests").description("Edits for stage 3c's tests.").dependency("ubertopo", 1);
  def.registerFn([](coredcc::Runtime &rt) {
    coredcc::CommandDef cmd("test.splitEdge");
    cmd.input(coredcc::PropertyDef::pointerProp("block", coredcc::StructId()))
        .input(coredcc::PropertyDef::intProp("vertex").defaultValue(coredcc::PropValue::ofInt(0)));
    return coredcc::addNativeCommand<SplitEdge>(rt, std::move(cmd)).status();
  });
  if (!checkOk(ctx.runtime().kits().add(std::move(def)).status(), "the test kit")) {
    return false;
  }
  coredcc::Library &lib = *ctx.library();
  coredcc::BlockHandle block;
  lib.forEach([&](coredcc::BlockHandle b, const coredcc::Datablock &d) {
    if (d.type() != coredcc::TypeId::of(coredcc::kObjectType) && strcmp(d.name().c_str(), name) == 0) {
      block = b;
    }
  });
  const coredcc::CommandDef *def2 = ctx.runtime().ext<coredcc::CommandRegistry>().find("test.splitEdge");
  coredcc::PropertyBag in = def2->newInputs();
  return check(in.set("block", coredcc::detail::pointerTo(lib, block)).ok() &&
                   in.set("vertex", coredcc::PropValue::ofInt(vertex)).ok(),
               "the inputs") &&
         checkOk(ctx.executor()->run(ctx, *def2, std::move(in)).status(), "splitting an edge");
}

/* A render with everything compareRenders compares. */
RenderSettings full(int w, int h)
{
  RenderSettings s;
  s.width = w;
  s.height = h;
  s.ids = s.depth = s.normals = s.faces = true;
  return s;
}

/* Moves object `name` to (x, y, z) with core.object.setWorld, as an undoable edit. */
bool moveTo(Host &h, const char *name, double x, double y, double z)
{
  coredcc::Context &ctx = h.context();
  const coredcc::Library &lib = *ctx.library();
  coredcc::BlockHandle found;
  lib.forEach([&](coredcc::BlockHandle b, const coredcc::Datablock &d) {
    if (d.type() == coredcc::TypeId::of(coredcc::kObjectType) && strcmp(d.name().c_str(), name) == 0) {
      found = b;
    }
  });
  const coredcc::CommandDef *def = ctx.runtime().ext<coredcc::CommandRegistry>().find(coredcc::kSetObjectWorldCommand);
  coredcc::PropertyBag in = def->newInputs();
  double m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1};
  litestl::util::Vector<coredcc::PropValue> matrices;
  matrices.append(coredcc::PropValue::ofComponents(coredcc::PropValue::Type::Mat4, m));
  const bool set = in.set("objects", coredcc::blockList(lib, std::span<const coredcc::BlockHandle>(&found, 1))).ok() &&
                   in.set("matrices", coredcc::PropValue::ofList(matrices)).ok();
  return check(set, "setWorld's inputs") && checkOk(ctx.executor()->run(ctx, *def, std::move(in)).status(), name);
}

/* The pixel rectangle covering the box [lo, hi] in @p r's camera: x0, y0, x1, y1 of the pixel centres inside it. */
void projectBox(const RenderResult &r, const double lo[3], const double hi[3], double out[4])
{
  render::RenderCamera c;
  c.projection = r.orthographic ? render::Projection::Orthographic : render::Projection::Perspective;
  c.world = render::Mat4d::fromColumns(r.cameraWorld);
  c.fovY = r.fovY;
  c.orthoHeight = r.orthoHeight;
  c.nearClip = r.nearClip;
  c.farClip = r.farClip;
  const render::ViewMatrices v = render::viewMatrices(c, uint32_t(r.width), uint32_t(r.height));
  out[0] = out[1] = 1e30;
  out[2] = out[3] = -1e30;
  for (int i = 0; i < 8; i++) {
    const double p[4] = {(i & 1 ? hi[0] : lo[0]) - v.origin[0], (i & 2 ? hi[1] : lo[1]) - v.origin[1],
                         (i & 4 ? hi[2] : lo[2]) - v.origin[2], 1.0};
    double clip[4] = {0, 0, 0, 0};
    for (int row = 0; row < 4; row++) {
      for (int k = 0; k < 4; k++) {
        clip[row] += v.viewProjection.at(row, k) * p[k];
      }
    }
    const double x = (clip[0] / clip[3] + 1.0) * 0.5 * r.width, y = (1.0 - clip[1] / clip[3]) * 0.5 * r.height;
    out[0] = std::min(out[0], x), out[1] = std::min(out[1], y);
    out[2] = std::max(out[2], x), out[3] = std::max(out[3], y);
  }
  /* The first and last pixel whose centre (+0.5) is inside. */
  out[0] = std::ceil(out[0] - 0.5), out[1] = std::ceil(out[1] - 0.5);
  out[2] = std::floor(out[2] - 0.5), out[3] = std::floor(out[3] - 0.5);
}

std::string message(const RenderDifference &d)
{
  return d.status.ok() ? std::string("(ok)") : std::string(d.status.message());
}

} // namespace

void testCompareMoved()
{
  Host h;
  char name[8];
  for (int i = 0; i < 10; i++) {
    snprintf(name, sizeof(name), "b%d", i);
    if (!checkOk(forgedcc::addBoxAt(h, name, 1.0, 2.0 * i, 0.0, 0.0), name)) {
      return;
    }
  }
  RenderSettings s = full(512, 384);
  RenderResult before = forgedcc::renderDocument(h, s);
  if (!checkOk(before.status, "before the move") || !moveTo(h, "b4", 8.0, 0.0, 1.5)) {
    return;
  }
  RenderResult framed = forgedcc::renderDocument(h, s);
  const RenderDifference refused = forgedcc::compareRenders(before, framed);
  printf("framed again: %s\n", message(refused).c_str());
  CHECK(message(refused) == "The two renders have different cameras. Set the second with useCameraOf(first).");

  CHECK(s.useCameraOf(before).ok());
  RenderResult after = forgedcc::renderDocument(h, s);
  if (!checkOk(after.status, "after the move")) {
    return;
  }
  const RenderDifference d = forgedcc::compareRenders(before, after);
  if (!checkOk(d.status, "comparing")) {
    return;
  }
  /* b4's id, from the pixel at the middle of its top face before the move. */
  const double top[3] = {8.5, 0.5, 1.0};
  double mid[4];
  projectBox(before, top, top, mid);
  const int32_t id = before.idAt(int32_t(std::lround(mid[0])), int32_t(std::lround(mid[1])));
  const std::string box = before.objectOf(id).c_str();
  int covered = 0;
  std::set<std::string> boxFaces;
  for (int y = 0; y < before.height; y++) {
    for (int x = 0; x < before.width; x++) {
      for (const RenderResult *r : {&before, &after}) {
        if (r->idAt(x, y) == id) {
          boxFaces.insert(r->faceAt(x, y).c_str());
        }
      }
      covered += before.idAt(x, y) == id || after.idAt(x, y) == id ? 1 : 0;
    }
  }
  const double lo0[3] = {8, 0, 0}, hi0[3] = {9, 1, 1}, lo1[3] = {8, 0, 1.5}, hi1[3] = {9, 1, 2.5};
  double a[4], b[4];
  projectBox(before, lo0, hi0, a);
  projectBox(before, lo1, hi1, b);
  const double expect[4] = {std::min(a[0], b[0]), std::min(a[1], b[1]), std::max(a[2], b[2]), std::max(a[3], b[3])};
  const int32_t got[4] = {d.left, d.top, d.right, d.bottom};
  bool bounds = true;
  for (int i = 0; i < 4; i++) {
    bounds = bounds && std::fabs(got[i] - expect[i]) <= 1.0;
  }
  std::set<std::string> faces;
  for (const auto &f : d.faces()) {
    faces.insert(f.c_str());
  }
  printf("b4 (id %d) moved: %d pixels changed (it covers %d in either render), bounds %d %d %d %d (projected %.0f %.0f "
         "%.0f %.0f); %d objects named, %d faces (b4 shows %d); %d pixels only shaded\n",
         int(id), int(d.changedPixels), covered, int(d.left), int(d.top), int(d.right), int(d.bottom), expect[0],
         expect[1], expect[2], expect[3], int(d.objects().size()), int(faces.size()), int(boxFaces.size()),
         int(d.shadedPixels));
  CHECK(!d.same && d.changedPixels == covered && covered > 500 && bounds);
  CHECK(d.objects().size() == 1 && box.size() > 0 && box == d.objects()[0].c_str());
  CHECK(faces == boxFaces && faces.size() >= 2 && boxFaces.count("") == 0);
  CHECK(d.writePicture("scene_compare.png").ok());
  FILE *png = fopen("scene_compare.png", "rb");
  CHECK(png != nullptr);
  if (png != nullptr) {
    fclose(png);
  }
}

void testCompareSame()
{
  Host h;
  for (int i = 0; i < 3; i++) {
    char name[8];
    snprintf(name, sizeof(name), "b%d", i);
    if (!checkOk(forgedcc::addBoxAt(h, name, 1.0, 1.5 * i, 0.3 * i, 0.0), name)) {
      return;
    }
  }
  const RenderSettings s = full(320, 240);
  RenderResult one = forgedcc::renderDocument(h, s);
  RenderResult two = forgedcc::renderDocument(h, s);
  if (!checkOk(one.status, "the first") || !checkOk(two.status, "the second")) {
    return;
  }
  const RenderDifference d = forgedcc::compareRenders(one, two);
  printf("drawn twice: %s, same %s, %d changed, %d shaded, bounds %d %d %d %d\n", message(d).c_str(),
         d.same ? "yes" : "no", int(d.changedPixels), int(d.shadedPixels), int(d.left), int(d.top), int(d.right),
         int(d.bottom));
  CHECK(d.status.ok() && d.same && d.changedPixels == 0 && d.shadedPixels == 0);
  CHECK(d.left == -1 && d.top == -1 && d.right == -1 && d.bottom == -1 && d.objects().size() == 0 &&
        d.faces().size() == 0);
}

void testCompareTriangulation()
{
  Host h, other;
  if (!checkOk(rtest::docsolids::addPrism(h, "part", rtest::docsolids::lShape()), "the L") ||
      !checkOk(rtest::docsolids::addPrism(other, "part", rtest::docsolids::lShape()), "the L elsewhere")) {
    return;
  }
  RenderSettings s = full(512, 384);
  s.lookFrom(-2.5, -6.0, 4.0, 1.0, 0.0, 1.0);
  RenderResult a = forgedcc::renderDocument(h, s);
  if (!checkOk(a.status, "the L") || !checkOk(s.useCameraOf(a), "its camera") || !splitEdge(h, "part")) {
    return;
  }
  RenderResult b = forgedcc::renderDocument(h, s);
  if (!checkOk(b.status, "the L split") || !moveTo(h, "part", 0.0, -0.001, 0.0)) {
    return;
  }
  RenderResult c = forgedcc::renderDocument(h, s);
  RenderResult elsewhere = forgedcc::renderDocument(other, s);
  if (!checkOk(c.status, "the L moved") || !checkOk(elsewhere.status, "the L elsewhere")) {
    return;
  }
  int differ = 0, endFace = 0;
  double worst = 0.0;
  for (int i = 0; i < a.width * a.height; i++) {
    const float x = a.depthPixels[i], y = b.depthPixels[i];
    const bool end = std::fabs(a.normalPixels[i * 3 + 1] + 1.0f) < 1e-3f;
    endFace += end ? 1 : 0;
    if (x != y) {
      differ += end ? 1 : 0;
      worst = std::max(worst, std::fabs(double(x) - y) / std::max(double(x), double(y)));
    }
  }
  const RenderDifference same = forgedcc::compareRenders(a, b);
  const RenderDifference moved = forgedcc::compareRenders(b, c);
  const RenderDifference apart = forgedcc::compareRenders(a, elsewhere);
  printf("the L's end face triangulated another way: %d of its %d pixels have another depth, by up to %.2g; %s, same "
         "%s, %d changed, %d shaded\n",
         differ, endFace, worst, message(same).c_str(), same.same ? "yes" : "no", int(same.changedPixels),
         int(same.shadedPixels));
  printf("the L moved 1 mm toward the camera: %s, same %s, %d changed; in another document: %d changed, %d objects\n",
         message(moved).c_str(), moved.same ? "yes" : "no", int(moved.changedPixels), int(apart.changedPixels),
         int(apart.objects().size()));
  CHECK(differ > endFace / 10 && same.status.ok() && same.same);
  CHECK(moved.status.ok() && !moved.same && moved.changedPixels > endFace / 2);
  CHECK(apart.status.ok() && !apart.same && apart.objects().size() == 2);
}

/* compare_tolerance: how far another triangulation moves the depth, for three camera heights and three sizes, and
 * that compareRenders calls each the same. Each pixel's change is given relative to its depth, then as a fraction of
 * the pixel's footprint (its width in the world at that depth), along the view and along the surface's normal. */
void testCompareTolerance()
{
  printf("eye z, size: pixels whose depth differs; the worst change relative to the depth; in pixel footprints, along "
         "the view and along the normal; what compareRenders says\n");
  for (double ez : {4.0, 2.5, 2.1}) {
    for (int size : {256, 512, 1024}) {
      Host h;
      if (!checkOk(rtest::docsolids::addPrism(h, "part", rtest::docsolids::lShape()), "the L")) {
        return;
      }
      RenderSettings s = full(size, size * 3 / 4);
      s.lookFrom(-2.5, -6.0, ez, 1.0, 0.0, 1.0);
      RenderResult a = forgedcc::renderDocument(h, s);
      if (!checkOk(a.status, "the L") || !checkOk(s.useCameraOf(a), "its camera") || !splitEdge(h, "part")) {
        return;
      }
      RenderResult b = forgedcc::renderDocument(h, s);
      if (!checkOk(b.status, "the L split")) {
        return;
      }
      const double perDepth = 2.0 * std::tan(0.5 * a.fovY) / a.height;
      double relative = 0.0, along = 0.0, normal = 0.0;
      int differ = 0;
      for (int y = 0; y < a.height; y++) {
        for (int x = 0; x < a.width; x++) {
          const int i = y * a.width + x;
          const double d0 = a.depthPixels[i], d1 = b.depthPixels[i];
          if (d0 == d1 || d0 <= 0.0 || d1 <= 0.0) {
            continue;
          }
          differ++;
          const litestl::math::double3 p = a.positionAt(x, y), e = a.cameraEye;
          const double ray[3] = {p[0] - e[0], p[1] - e[1], p[2] - e[2]};
          const double len = std::sqrt(ray[0] * ray[0] + ray[1] * ray[1] + ray[2] * ray[2]);
          const float *n = &a.normalPixels[i * 3];
          const double cosine = std::fabs(ray[0] * n[0] + ray[1] * n[1] + ray[2] * n[2]) / len;
          const double moved = std::fabs(d0 - d1), footprint = d0 * perDepth;
          relative = std::max(relative, moved / d0);
          along = std::max(along, moved / footprint);
          normal = std::max(normal, moved * cosine / footprint);
        }
      }
      const RenderDifference d = forgedcc::compareRenders(a, b);
      printf("%.1f, %d x %d: %d; %.2g; 1/%.0f and 1/%.0f; same %s, %d changed\n", ez, a.width, a.height, differ,
             relative, along > 0 ? 1.0 / along : 0.0, normal > 0 ? 1.0 / normal : 0.0, d.same ? "yes" : "no",
             int(d.changedPixels));
      CHECK(differ > 100 && d.status.ok() && d.same);
    }
  }
}

namespace {

/* The mean footprint of the pixels whose normal is @p n, and how many there are. */
double footprintOn(const RenderResult &r, const double n[3], int *count)
{
  const double perDepth = 2.0 * std::tan(0.5 * r.fovY) / r.height;
  double sum = 0.0;
  *count = 0;
  for (int i = 0; i < r.width * r.height; i++) {
    const float *m = &r.normalPixels[i * 3];
    if (r.depthPixels[i] > 0 && std::fabs(m[0] - n[0]) + std::fabs(m[1] - n[1]) + std::fabs(m[2] - n[2]) < 3e-3) {
      sum += r.orthographic ? r.orthoHeight / r.height : r.depthPixels[i] * perDepth;
      (*count)++;
    }
  }
  return *count > 0 ? sum / *count : 0.0;
}

/* How many of @p d's changed pixels have normal @p n in @p r. */
int changedOn(const RenderDifference &d, const RenderResult &r, const double n[3])
{
  int changed = 0;
  for (int i = 0; i < r.width * r.height; i++) {
    const float *m = &r.normalPixels[i * 3];
    if (d.kinds[i] == 1 && r.depthPixels[i] > 0 &&
        std::fabs(m[0] - n[0]) + std::fabs(m[1] - n[1]) + std::fabs(m[2] - n[2]) < 3e-3) {
      changed++;
    }
  }
  return changed;
}

} // namespace

void testCompareSmallMove()
{
  const double end[3] = {0, -1, 0}, top[3] = {0, 0, 1};
  /* Perspective at two sizes, and orthographic (size 512, as a negative number). */
  for (int config : {256, 1024, -512}) {
    const int size = std::abs(config);
    for (double fraction : {1.0 / 8.0, 1.0 / 64.0}) {
      Host h;
      if (!checkOk(rtest::docsolids::addPrism(h, "part", rtest::docsolids::lShape()), "the L")) {
        return;
      }
      RenderSettings s = full(size, size * 3 / 4);
      s.lookFrom(-2.5, -6.0, 4.0, 1.0, 0.0, 1.0);
      s.orthographic = config < 0;
      s.orthoHeight = 4.0;
      RenderResult a = forgedcc::renderDocument(h, s);
      if (!checkOk(a.status, "the L") || !checkOk(s.useCameraOf(a), "its camera")) {
        return;
      }
      int endPixels = 0, topPixels = 0;
      const double footprint = footprintOn(a, end, &endPixels);
      footprintOn(a, top, &topPixels);
      if (!moveTo(h, "part", 0.0, -fraction * footprint, 0.0)) {
        return;
      }
      RenderResult b = forgedcc::renderDocument(h, s);
      const RenderDifference d = forgedcc::compareRenders(a, b);
      if (!checkOk(d.status, "comparing")) {
        return;
      }
      const int endChanged = changedOn(d, a, end), topChanged = changedOn(d, a, top);
      printf("%d x %d%s, moved %.3g (1/%.0f of a footprint of %.3g): the end face %d of %d pixels changed, the top %d "
             "of %d, all %d\n",
             a.width, a.height, a.orthographic ? " orthographic" : "", fraction * footprint, 1.0 / fraction, footprint, endChanged, endPixels, topChanged,
             topPixels, int(d.changedPixels));
      if (fraction > 1.0 / 32.0) {
        CHECK(endPixels > 1000 && endChanged > endPixels * 95 / 100 && topChanged < topPixels / 20);
      }
      else {
        CHECK(endPixels > 1000 && d.changedPixels < endPixels / 50);
      }
    }
  }
}

void testCompareGrazing()
{
  const double top[3] = {0, 0, 1};
  for (double above : {0.1, 0.4}) {
    for (int pass = 0; pass < 2; pass++) {
      Host h;
      /* A slab 4 by 4 and 0.1 thick; its vertex 3 is at (0, -2, 0.1), on the top's edge along x. */
      const rtest::docsolids::Solid slab = rtest::docsolids::prism({{0, 0}, {4, 0}, {4, 0.1}, {0, 0.1}}, 4.0);
      if (!checkOk(rtest::docsolids::addPrism(h, "slab", slab), "the slab")) {
        return;
      }
      RenderSettings s = full(1024, 768);
      s.lookFrom(-6.0, 0.0, 0.1 + above, 2.0, 0.0, 0.1);
      s.fovY = 0.2;
      RenderResult a = forgedcc::renderDocument(h, s);
      if (!checkOk(a.status, "the slab") || !checkOk(s.useCameraOf(a), "its camera")) {
        return;
      }
      int topPixels = 0;
      const double footprint = footprintOn(a, top, &topPixels);
      double lo = 1.0, hi = 0.0;
      for (int y = 0; y < a.height; y++) {
        for (int x = 0; x < a.width; x++) {
          const float *n = &a.normalPixels[(y * a.width + x) * 3];
          if (a.depthPixels[y * a.width + x] > 0 && std::fabs(n[2] - 1.0f) < 1e-3f) {
            const litestl::math::double3 p = a.positionAt(x, y), e = a.cameraEye;
            const double dx = e[0] - p[0], dy = e[1] - p[1], dz = e[2] - p[2];
            const double c = dz / std::sqrt(dx * dx + dy * dy + dz * dz);
            lo = std::min(lo, c), hi = std::max(hi, c);
          }
        }
      }
      const bool split = pass == 0;
      if (split ? !splitEdge(h, "slab", 3) : !moveTo(h, "slab", 0.0, 0.0, footprint / 8.0)) {
        return;
      }
      RenderResult b = forgedcc::renderDocument(h, s);
      const RenderDifference d = forgedcc::compareRenders(a, b);
      if (!checkOk(d.status, "comparing")) {
        return;
      }
      const int topChanged = changedOn(d, a, top);
      printf("eye %.1f above the slab, cos from %.3f to %.3f, %d top pixels: %s, %d of them changed, all %d\n", above,
             lo, hi, topPixels, split ? "an edge split" : "moved 1/8 of a footprint up", topChanged,
             int(d.changedPixels));
      if (split) {
        CHECK(topPixels > 2000 && d.same);
      }
      else {
        CHECK(topPixels > 2000 && topChanged > topPixels * 9 / 10);
      }
    }
  }
}

namespace {

/* A made-up result 16 × 8 of one object: face "A" left of column @p split and face @p right from it, all at depth 5
 * facing the camera, as compareRenders reads them. */
RenderResult madeUp(int split, const char *right)
{
  RenderResult r;
  r.width = 16;
  r.height = 8;
  r.hasCamera = true;
  r.fovY = 0.8;
  for (int i = 0; i < 16; i++) {
    r.cameraWorld[i] = i % 5 == 0 ? 1.0 : 0.0;
  }
  r.idList.append(1);
  r.objectList.append("object");
  const bool aFirst = strcmp("A", right) < 0;
  r.faceKeys.append(RenderResult::faceKey(1, 1));
  r.faceKeys.append(RenderResult::faceKey(1, 2));
  r.facePathList.append(aFirst ? "A" : right);
  r.facePathList.append(aFirst ? right : "A");
  for (int y = 0; y < 8; y++) {
    for (int x = 0; x < 16; x++) {
      r.idPixels.append(1);
      r.facePixels.append((x < split) == aFirst ? 1 : 2);
      r.depthPixels.append(5.0f);
      for (float c : {0.0f, 0.0f, 1.0f}) {
        r.normalPixels.append(c);
      }
    }
  }
  return r;
}

} // namespace

void testCompareEdges()
{
  const RenderResult before = madeUp(8, "B");
  struct Case {
    RenderResult after;
    int changed;
    const char *what;
  };
  const Case cases[] = {
      {madeUp(8, "B"), 0, "the same"},
      {madeUp(7, "B"), 0, "the edge moved 1 pixel, at the same depth"},
      {madeUp(6, "B"), 16, "moved 2 pixels: both columns change"},
      {madeUp(8, "C"), 64, "the right face renamed"},
  };
  int right = 0;
  for (const Case &c : cases) {
    const RenderDifference d = forgedcc::compareRenders(before, c.after);
    printf("%s: %s, %d changed (expected %d)\n", c.what, message(d).c_str(), int(d.changedPixels), c.changed);
    right += d.status.ok() && d.changedPixels == c.changed ? 1 : 0;
  }
  /* The edge moved 1 pixel, but the depth there by 1/16 of a footprint: a change. */
  RenderResult deeper = madeUp(7, "B");
  const double footprint = 5.0 * 2.0 * std::tan(0.4) / 8;
  for (int y = 0; y < 8; y++) {
    deeper.depthPixels[y * 16 + 7] = float(5.0 + footprint / 16.0);
  }
  const RenderDifference d = forgedcc::compareRenders(before, deeper);
  printf("the edge moved 1 pixel, its depth by 1/16 of a footprint: %d changed (expected 8)\n", int(d.changedPixels));
  /* Only the normals of column 3 tilted, on the same face at the same depth: a change. */
  RenderResult tilted = madeUp(8, "B");
  for (int y = 0; y < 8; y++) {
    tilted.normalPixels[(y * 16 + 3) * 3 + 1] = 0.01f;
  }
  const RenderDifference t = forgedcc::compareRenders(before, tilted);
  printf("the normals of one column tilted: %d changed (expected 8)\n", int(t.changedPixels));
  CHECK(right == 4 && d.changedPixels == 8 && t.changedPixels == 8);
}

void testCompareRefused()
{
  Host h;
  if (!checkOk(forgedcc::addBoxAt(h, "box", 1.0, 0.0, 0.0, 0.0), "a box")) {
    return;
  }
  RenderSettings s = full(128, 96);
  RenderResult good = forgedcc::renderDocument(h, s);
  if (!checkOk(good.status, "the box")) {
    return;
  }
  CHECK(s.useCameraOf(good).ok());
  auto with = [&](void (*change)(RenderSettings &)) {
    RenderSettings t = s;
    change(t);
    return forgedcc::renderDocument(h, t);
  };
  RenderSettings bad = s;
  bad.outline.width = 20.0;
  const RenderResult failed = forgedcc::renderDocument(h, bad);
  const RenderResult sheet = forgedcc::renderSheet(h, full(64, 48), "front, top");
  const RenderResult smaller = with([](RenderSettings &t) { t.width = 64; });
  const RenderResult noIds = with([](RenderSettings &t) { t.ids = t.faces = false; });
  const RenderResult noDepth = with([](RenderSettings &t) { t.depth = false; });
  const RenderResult noNormals = with([](RenderSettings &t) { t.normals = false; });
  const RenderResult noFaces = with([](RenderSettings &t) { t.faces = false; });
  struct Case {
    const RenderResult *before, *after;
    const char *expect;
  };
  const std::string failedText = std::string("The second render failed: ") + failed.status.message();
  const Case cases[] = {
      {&good, &failed, failedText.c_str()},
      {&sheet, &good, "The first render is a sheet of 2 views. Render one view to compare it."},
      {&good, &smaller, "The two renders have different sizes: 128 × 96 and 64 × 96."},
      {&noIds, &good, "The first render has no ids. Set `ids = true`."},
      {&good, &noDepth, "The second render has no depth. Set `depth = true`."},
      {&good, &noNormals, "The second render has no normals. Set `normals = true`."},
      {&noNormals, &noNormals, "The first render has no normals. Set `normals = true`."},
      {&noFaces, &good, "The first render has no faces. Set `faces = true`."},
  };
  int right = 0;
  for (const Case &c : cases) {
    const std::string got = message(forgedcc::compareRenders(*c.before, *c.after));
    right += got == c.expect ? 1 : 0;
    if (got != c.expect) {
      printf("FAILED: got \"%s\", expected \"%s\"\n", got.c_str(), c.expect);
    }
  }
  /* Without faces in both, the rest is still compared. */
  const RenderDifference fewer = forgedcc::compareRenders(noFaces, noFaces);
  RenderDifference noPicture = forgedcc::compareRenders(good, good);
  noPicture.picture.clear();
  const coredcc::Status picture = noPicture.writePicture("scene_compare_none.png");
  printf("%d of %d refused as expected; without faces in both: %s, same %s; a picture without pictures: %s\n", right,
         int(sizeof(cases) / sizeof(cases[0])), message(fewer).c_str(), fewer.same ? "yes" : "no",
         picture.message());
  CHECK(right == int(sizeof(cases) / sizeof(cases[0])) && !failed.status.ok() && fewer.status.ok() && fewer.same);
  CHECK(!picture.ok() && std::string(picture.message()) ==
                             "The renders compared have no picture. Set `picture = true` for both.");
}

} // namespace sceneTests
