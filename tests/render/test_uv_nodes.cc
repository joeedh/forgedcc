/* The UV Map node on the GPU (C4b stage 4a, docs/plans/2026-12-20-c4b-image-textures.md §6): the cases `nodes_uv*` of
 * forgedcc_network_tests, through node_bench.h's box seen from above. A layout is linear in the corner's place, so what
 * a point between corners reads is known. */
#include "node_bench.h"
#include "test_nodes.h"
#include "uv_layouts.h"

#include "coredcc/scene/active_attributes.h"

namespace {

using uvtest::float2;

/* Two layouts, by the corner's place in the box, 0 to 2: the top face's x and y give each, inside 0 to 1. */
float2 uvA(double x, double y, double z)
{
  return float2(float(0.1 + 0.2 * x + 0.1 * y + 0.01 * z), float(0.9 - 0.3 * y + 0.05 * x));
}
float2 uvB(double x, double y, double)
{
  return float2(float(0.05 + 0.15 * y), float(0.3 - 0.1 * x));
}

bool addLayouts(Bench &b)
{
  uvtest::Block &box = *uvtest::blockNamed(b.host, "box");
  const bool ok = uvtest::writeLayout(box, "A", uvtest::byPosition(uvA)) &&
                  uvtest::writeLayout(box, "B", uvtest::byPosition(uvB));
  CHECK(ok);
  return ok;
}

NodeId uvMap(Bench &b, const char *set)
{
  const NodeId n = b.add(renderkit::kShaderUvMapNode);
  b.set(n, "set", PropValue::ofString(set));
  return n;
}

/* The bench's top face, whose own place is (x + 1, y + 1, 2). */
V3 at(float2 (*uv)(double, double, double), const V3 &w)
{
  const float2 t = uv(double(w.x) + 1.0, double(w.y) + 1.0, 2.0);
  return V3{t[0], t[1], 0.0f};
}

/* One set, two sets, two nodes on one set and one of them renamed, 4 samples, and a mirrored box. */
void testUv(Bench &b)
{
  if (!addLayouts(b)) {
    return;
  }
  Linear img;
  const NodeId first = uvMap(b, "A");
  b.link(first, "uv", b.principled, "emission");
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [](V3 w) { return at(uvA, w); }, "one set");
    printf("compiled %u programs\n", b.counts.programsCompiled);
  }
  b.set(first, "set", PropValue::ofString("B"));
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [](V3 w) { return at(uvB, w); }, "renamed");
    CHECK(b.counts.programsCompiled == 0 && b.extracted.networksCompiled == 1);
  }
  b.samples = 4;
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [](V3 w) { return at(uvB, w); }, "4 samples");
  }
  b.samples = 1;
  /* a − b/2: which of the two sets each input reads shows. */
  const NodeId second = uvMap(b, "B"), half = b.add(renderkit::kShaderVectorMathNode),
               sum = b.add(renderkit::kShaderVectorMathNode);
  b.set(half, "operation", PropValue::ofEnum(4));
  b.literal(half, "scale", PropValue::ofFloat(0.5));
  b.link(second, "uv", half, "a");
  b.link(first, "uv", sum, "a");
  b.link(half, "vector", sum, "b");
  b.link(sum, "vector", b.principled, "emission");
  const auto mixed = [&](float2 (*p)(double, double, double), float2 (*q)(double, double, double), const char *what) {
    if (b.frame(0.0, &img)) {
      compare(img, 0.0, [&](V3 w) {
        const V3 l = at(p, w), r = at(q, w);
        return V3{l.x + 0.5f * r.x, l.y + 0.5f * r.y, 0.0f};
      }, what);
    }
  };
  mixed(uvB, uvB, "two nodes on one set");
  b.set(first, "set", PropValue::ofString("A"));
  mixed(uvA, uvB, "one of them renamed");
  b.set(second, "set", PropValue::ofString("A"));
  b.set(first, "set", PropValue::ofString("B"));
  mixed(uvB, uvA, "the two names swapped");
  /* As many sets as a program may read, each times its own weight: a sum by three more nodes. */
  uvtest::Block &box = *uvtest::blockNamed(b.host, "box");
  CHECK(uvtest::writeLayout(box, "C", uvtest::byPosition([](double, double, double) { return float2(0.1f, 0.0f); })));
  CHECK(uvtest::writeLayout(box, "D", uvtest::byPosition([](double, double, double) { return float2(0.0f, 0.2f); })));
  const NodeId third = b.add(renderkit::kShaderVectorMathNode), fourth = b.add(renderkit::kShaderVectorMathNode);
  b.link(sum, "vector", third, "a");
  b.link(uvMap(b, "C"), "uv", third, "b");
  b.link(third, "vector", fourth, "a");
  b.link(uvMap(b, "D"), "uv", fourth, "b");
  b.link(fourth, "vector", b.principled, "emission");
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [&](V3 w) {
      const V3 l = at(uvB, w), r = at(uvA, w);
      return V3{l.x + 0.5f * r.x + 0.1f, l.y + 0.5f * r.y + 0.2f, 0.0f};
    }, "four sets");
    CHECK(b.world.shaders[0].uvSets.size() == 4);
  }
  /* Mirrored in x: the box still covers the view, and each place shows the opposite one's UV. */
  b.link(first, "uv", b.principled, "emission");
  b.placed = true;
  b.placement = render::Mat4d::translation(render::double3(1.0, -1.0, -1.0));
  b.placement.m[0] = -1.0;
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [](V3 w) { return at(uvB, V3{-w.x, w.y, w.z}); }, "mirrored");
  }
}

/* Flat through a UV Map reads the image there; without a link, or with a set the model lacks, it says so. */
void testUvImage(Bench &b)
{
  if (!addLayouts(b)) {
    return;
  }
  b.folder = (std::filesystem::temp_directory_path() / ("forgedcc_uv_" + std::to_string(_getpid()))).string();
  std::filesystem::create_directories(b.folder);
  nref::RefImage grid;
  grid.width = grid.height = 4;
  std::vector<uint8_t> px;
  for (int i = 0; i < 16; i++) {
    for (int v : {15 * i, 240 - 15 * i, 128 + 7 * (i % 4)}) {
      px.push_back(uint8_t(v));
    }
    grid.texels.push_back({px[size_t(i * 3)] / 255.0f, px[size_t(i * 3 + 1)] / 255.0f, px[size_t(i * 3 + 2)] / 255.0f, 1.0f});
  }
  const imageTests::Bytes bytes = imageTests::png(4, 4, 3, px.data());
  FILE *f = fopen((b.folder + "/grid.png").c_str(), "wb");
  CHECK(f != nullptr && fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size());
  if (f != nullptr) {
    fclose(f);
  }
  checkOk(coredcc::invoke(b.host.context(), "render.image.open(path='grid.png' name='Grid' colorSpace='data')").status(),
          "the image");
  const NodeId n = b.add(renderkit::kShaderImageTextureNode), map = uvMap(b, "A");
  b.set(n, "image", coredcc::detail::pointerTo(*b.host.context().library(), b.named(renderkit::kImageType, "Grid")));
  b.set(n, "projection", PropValue::ofEnum(1));
  b.set(n, "interpolation", PropValue::ofEnum(1));
  b.link(map, "uv", n, "vector");
  b.link(n, "color", b.principled, "emission");
  Linear img;
  const auto shows = [&](float2 (*uv)(double, double, double), const char *what) {
    if (b.frame(0.0, &img)) {
      compare(img, 0.0, [&](V3 w) {
        const V3 t = at(uv, w);
        bool edge = false;
        const nref::V4 c = nref::imageRead(grid, t.x, t.y, 0, true, true, &edge);
        return edge ? V3{NAN, 0.0f, 0.0f} : V3{c.r, c.g, c.b};
      }, what, 2e-3);
    }
  };
  shows(uvA, "an image by its UVs");
  b.set(map, "set", PropValue::ofString("B"));
  shows(uvB, "by the other set");
  /* A set it lacks: 0, 0 all over, the image's lower left corner, in texel (0, 3). */
  b.allowed = {"has no UV set 'Gone'"};
  b.set(map, "set", PropValue::ofString("Gone"));
  if (b.frame(0.0, &img)) {
    float least = 1e9f, most = -1e9f;
    for (uint32_t i = 0; i < kSize * kSize; i++) {
      least = std::min(least, img.rgb[i * 3]);
      most = std::max(most, img.rgb[i * 3]);
    }
    printf("a set it lacks: red from %g to %g\n", double(least), double(most));
    CHECK(most - least < 2e-3f && b.extracted.warnings.size() == 1);
  }
  /* Nothing linked to Vector: the active set. None at first: one color, with a warning. */
  b.allowed = {"has no active UV set"};
  b.set(map, "set", PropValue::ofString("A"));
  Linear named;
  const bool drawn = b.frame(0.0, &named);
  checkOk(b.unlink(n, "vector"), "nothing linked");
  if (b.frame(0.0, &img)) {
    float least = 1e9f, most = -1e9f;
    for (uint32_t i = 0; i < kSize * kSize; i++) {
      least = std::min(least, img.rgb[i * 3]);
      most = std::max(most, img.rgb[i * 3]);
    }
    printf("no active set: red from %g to %g\n", double(least), double(most));
    CHECK(most - least < 2e-3f && b.extracted.warnings.size() == 1);
  }
  b.allowed = {};
  coredcc::Context &ctx = b.host.context();
  const auto activate = [&](const char *set) {
    BlockHandle data;
    ctx.library()->forEach([&](BlockHandle h, const coredcc::Datablock &d) {
      data = d.type() == uvtest::dcc::complex_type<double>() ? h : data;
    });
    const coredcc::CommandDef *def = ctx.runtime().ext<coredcc::CommandRegistry>().find(coredcc::kSetActiveAttributeCommand);
    coredcc::PropertyBag in = def->newInputs();
    CHECK(in.set("block", coredcc::detail::pointerTo(*ctx.library(), data)).ok() &&
          in.set("set", PropValue::ofString(set)).ok());
    checkOk(ctx.executor()->run(ctx, *def, std::move(in)).status(), set);
  };
  activate("A");
  if (drawn && b.frame(0.0, &img)) {
    CHECK(img.rgb == named.rgb && b.extracted.meshesBuilt == 1 && b.extracted.networksCompiled == 0);
  }
  activate("B");
  shows(uvB, "by the active set, B");
  checkOk(ctx.executor()->undo(ctx), "undo");
  shows(uvA, "by the active set, A again");
}

/* Two materials that differ only in the set's name, on one mesh: one program, two lists, each with its own UVs. */
void testUvShared(Bench &b)
{
  if (!addLayouts(b)) {
    return;
  }
  Linear img;
  const NodeId map = uvMap(b, "A");
  b.link(map, "uv", b.principled, "emission");
  bool ok = b.frame(0.0, &img);
  b.set(map, "set", PropValue::ofString("B")); /* the mesh keeps A */
  ok = ok && b.frame(0.0, &img);
  CHECK(ok && b.world.meshes[0].uvSets.size() == 2 && b.world.objects.size() == 1);
  if (!ok) {
    return;
  }
  /* B on the left half of the view, a copy with A on the right: each half as wide. */
  render::RenderShader other = b.world.shaders[0];
  other.uvSets[0] = "A";
  b.world.shaders.append(other);
  render::RenderObject right = b.world.objects[0];
  right.id = 1000;
  right.material.shader = 1;
  render::Mat4d half = render::Mat4d::translation(render::double3(-1.0, -1.0, -1.0));
  half.m[0] = 0.5;
  b.world.objects[0].world = half;
  half.m[12] = 0.0;
  right.world = half;
  b.world.objects.append(right);
  if (b.draw(0.0, &img)) {
    compare(img, 0.0, [](V3 w) {
      if (std::fabs(w.x) < 0.05f) {
        return V3{NAN, 0.0f, 0.0f};
      }
      return w.x < 0.0f ? at(uvB, V3{2.0f * w.x + 1.0f, w.y, w.z}) : at(uvA, V3{2.0f * w.x - 1.0f, w.y, w.z});
    }, "two materials");
    printf("%u programs compiled, %u lists\n", b.counts.programsCompiled, b.counts.lists);
    CHECK(b.counts.programsCompiled == 0 && b.counts.lists == 2);
  }
  /* The same again encodes and uploads nothing. */
  if (b.draw(0.0, &img)) {
    CHECK(b.counts.bundlesEncoded == 0 && b.counts.meshesUploaded == 0);
  }
  /* A mesh without a set its shader reads is refused before the GPU sees it. */
  b.world.meshes[0].uvSets.remove_at(0);
  const Status s = b.world.validate();
  printf("without the set: %s\n", s.message());
  CHECK(!s.ok());
}

/* An accumulated frame with a soft shadow draws through the program's other entry point. */
void testUvSoft(Bench &b)
{
  if (!addLayouts(b)) {
    return;
  }
  b.link(uvMap(b, "A"), "uv", b.principled, "emission");
  b.accumulate = 4;
  Linear img;
  if (b.frame(0.0, &img)) {
    /* The samples are spread over the pixel; their mean in a linear layout is its middle's, but for how far 4 of them
     * are from balanced: half a pixel, 1/48, times the largest slope, 0.3. */
    compare(img, 0.0, [](V3 w) { return at(uvA, w); }, "soft shadows", 0.3 / kSize);
  }
}

} // namespace

int runUvNodeCase(const char *which, bool hardware)
{
  struct Case {
    const char *name;
    void (*fn)(Bench &);
  };
  const Case cases[] = {{"nodes_uv", testUv},
                        {"nodes_uv_image", testUvImage},
                        {"nodes_uv_shared", testUvShared},
                        {"nodes_uv_soft", testUvSoft}};
  for (const Case &c : cases) {
    if (strcmp(c.name, which) == 0) {
      failures = 0;
      const std::unique_ptr<Bench> b = std::make_unique<Bench>(); /* on the heap, as in test_nodes.cc */
      if (b->start(hardware)) {
        c.fn(*b);
      }
      return failures;
    }
  }
  return -1;
}
