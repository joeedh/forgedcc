/* How long a document's list of copies takes to become a picture. Reported, not judged (docs/building.md, "Renderer: pictures
 * and times").
 *
 *   forgedcc_instances_times boxes|poles|whole <count> [warp|hardware] [--repeat N]
 *
 * The lists of forgedcc_copies_times (../placements/copies_times.cc), here from a block of a document. At 512 x 512 with a
 * shadowed sun:
 *   unchanged   the extract, when nothing changed
 *   material    the extract, when the document got another material
 *   changed     one box or pole moved: the extract, and from there to the picture
 *   first       the first extract and picture, with a new extractor and cache; the programs are ready
 * The times are without those of the block: a test's block copies a list that it has. Prints the best and the median. */
#include "../placements/power_line.h"
#include "copies_block.h"

#include "forgedcc/gpu/loader.h"
#include "forgedcc/render/extract/extract.h"
#include "forgedcc/render/testing/meshes.h"

#include "coredcc/api/resolve.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>

using namespace forgedcc;
using namespace copies;

namespace {

using Clock = std::chrono::steady_clock;
double since(const Clock::time_point &start)
{
  return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

struct Times {
  std::vector<double> ms;
  void print(const char *what) const
  {
    std::vector<double> v = ms;
    std::sort(v.begin(), v.end());
    if (!v.empty()) {
      printf("%-28s best %8.3f  median %8.3f ms of %zu\n", what, v[0], v[v.size() / 2], v.size());
    }
  }
};

copiesblock::Shape shapeOf(const RenderMesh &m)
{
  copiesblock::Shape s;
  s.positions.assign(m.positions.begin(), m.positions.end());
  s.normals.assign(m.normals.begin(), m.normals.end());
  s.indices.assign(m.indices.begin(), m.indices.end());
  s.materials.assign(m.triangleCount(), 0u);
  for (int p = 0; p < int(m.parts.size()); p++) {
    for (uint32_t t = 0; t < m.parts[p].indexCount / 3; t++) {
      s.materials[m.parts[p].firstIndex / 3 + t] = uint32_t(p);
    }
  }
  return s;
}

/* The block's list from the model. A mesh's key is its id. */
void giveTo(copiesblock::Copies *c, const CopyModel &m)
{
  const char *const names[4] = {"wood", "steel", "glass", "wire"};
  c->list = coredcc::InstanceList();
  std::vector<int> rowOf(m.meshes.size(), -1);
  for (const CopyModel::Copy &copy : m.copies) {
    int &row = rowOf[size_t(copy.mesh)];
    const uint64_t id = m.meshes[size_t(copy.mesh)].id;
    if (row < 0) {
      if (c->shapes.find(id) == c->shapes.end()) {
        c->shapes[id] = shapeOf(m.meshes[size_t(copy.mesh)]);
      }
      const bool whole = m.materials[size_t(copy.mesh)].size() > 1;
      const char *const one = id == 1000 ? names[0] : id < 1003 ? names[1] : names[3];
      row = int(whole ? c->prototype(id, {names[0], names[1], names[2]}) : c->prototype(id, {one}));
    }
    float rows[12];
    for (int k = 0; k < 12; k++) {
      rows[k] = float(copy.at.at(k / 4, k % 4));
    }
    c->add(uint32_t(row), rows);
  }
  c->changed();
}

} // namespace

int main(int argc, char **argv)
{
  int repeat = 15, count = 0;
  const char *positional[3] = {"", "0", "warp"};
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--repeat") == 0 && i + 1 < argc) {
      repeat = atoi(argv[++i]);
    }
    else if (count < 3) {
      positional[count++] = argv[i];
    }
  }
  const std::string what = positional[0];
  const int many = atoi(positional[1]);
  if ((what != "boxes" && what != "poles" && what != "whole") || many < 2 || repeat < 1) {
    printf("usage: forgedcc_instances_times boxes|poles|whole <count> [warp|hardware] [--repeat N]\n");
    return 1;
  }
  if (!rtest::checkOk(gpu::loadLibraries(), "loading the GPU DLLs")) {
    return 1;
  }
  gpu::Device dev;
  const bool hardware = strcmp(positional[2], "hardware") == 0;
  if (!rtest::checkOk(dev.init(hardware ? gpu::AdapterChoice::Hardware : gpu::AdapterChoice::Warp), "the device")) {
    return 1;
  }
  Renderer renderer(dev);
  if (!rtest::checkOk(renderer.init(), "the renderer")) {
    return 1;
  }

  PowerLine line;
  if (what == "boxes") {
    line.model.addMesh(testing::makeBox(1000, float3(0.4f, 0.4f, 0.4f)), {material(float3(1, 1, 1), 0.0f, 0.5f)});
    const int across = int(std::ceil(std::sqrt(double(many))));
    for (int i = 0; i < many; i++) {
      line.model.add(0, Mat4d::translation(double3(i % across, i / across, 0.4)));
    }
  }
  else {
    line = powerLine(many, what == "whole");
  }
  uint64_t nextMesh = 1000000;
  const auto change = [&](int step) {
    if (what != "boxes") {
      movePole(&line, many / 2, 0.01 * (step + 1), nextMesh);
      nextMesh += 6;
      return;
    }
    CopyModel::Copy &c = line.model.copies[line.model.copies.size() / 2];
    c.at = Mat4d::translation(double3(0, 0, step % 2 == 0 ? 0.01 : -0.01)) * c.at;
  };

  Host host;
  if (!rtest::checkOk(copiesblock::addKit(host), "the kit")) {
    return 1;
  }
  coredcc::Context &ctx = host.context();
  bool ok = true;
  const auto run = [&](const char *call) { ok = ok && rtest::checkOk(coredcc::invoke(ctx, call).status(), call); };
  run("render.material.new(name='wood' baseColor=(0.42, 0.27, 0.15) roughness=0.85)");
  run("render.material.new(name='steel' baseColor=(0.55, 0.57, 0.6) metallic=1.0 roughness=0.45)");
  run("render.material.new(name='glass' baseColor=(0.15, 0.4, 0.35) roughness=0.15)");
  run("render.material.new(name='wire' baseColor=(0.08, 0.08, 0.09) roughness=0.4)");
  coredcc::BlockHandle data;
  copiesblock::Copies *block = copiesblock::addCopies(host, copiesblock::kPlaced, "Line", &data);
  if (block == nullptr) {
    return 1;
  }
  giveTo(block, line.model);

  FrameSettings settings;
  settings.width = settings.height = 512;
  FrameOutputs out;
  struct State {
    extract::Extractor extractor;
    RenderWorld world;
    RenderCache cache;
    extract::ExtractCounts counts;
    explicit State(gpu::Device &d) : cache(d)
    {
    }
  };
  const auto extract = [&](State &s) {
    const Clock::time_point start = Clock::now();
    ok = ok && rtest::checkOk(s.extractor.extract(ctx, &s.world, &s.counts), "extracting");
    return since(start);
  };
  const auto draw = [&](State &s) {
    RenderWorld ground = powerLineWorld(what == "boxes" ? 40 : many, true, 512, 512);
    s.world.camera = ground.camera;
    s.world.lights = ground.lights;
    const Clock::time_point start = Clock::now();
    ok = ok && rtest::checkOk(renderer.render(s.cache, s.world, settings, &out), "rendering");
    return since(start);
  };
  const auto kept = std::make_unique<State>(dev);
  extract(*kept);
  for (int i = 0; ok && (i == 0 || out.counts.programsPending > 0); i++) {
    draw(*kept);
  }
  for (const litestl::util::string &w : kept->counts.warnings) {
    printf("warning: %s\n", w.c_str());
  }
  printf("%s %d: %zu copies of %zu meshes on %s\n", what.c_str(), many, block->list.count(), block->list.prototypes.size(),
         dev.adapter().toString().c_str());

  Times unchanged, recolored, changedExtract, changedAll, firstExtract, firstAll;
  for (int i = 0; ok && i < repeat; i++) {
    extract(*kept);
    unchanged.ms.push_back(extract(*kept));
    char call[96];
    snprintf(call, sizeof(call), "render.material.new(name='other %d')", i);
    run(call);
    recolored.ms.push_back(extract(*kept));
    draw(*kept);

    change(i);
    giveTo(block, line.model);
    const double extracted = extract(*kept);
    changedExtract.ms.push_back(extracted);
    changedAll.ms.push_back(extracted + draw(*kept));

    const auto fresh = std::make_unique<State>(dev);
    const double first = extract(*fresh);
    firstExtract.ms.push_back(first);
    firstAll.ms.push_back(first + draw(*fresh));
  }
  unchanged.print("unchanged, extract");
  recolored.print("another material, extract");
  changedExtract.print("changed, extract");
  changedAll.print("changed, to the picture");
  firstExtract.print("first, extract");
  firstAll.print("first, to the picture");
  ok = ok && rtest::checkOk(dev.takeErrors(), "uncaptured errors");
  return ok ? 0 : 1;
}
