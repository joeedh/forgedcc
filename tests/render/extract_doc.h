#pragma once

/* A document whose extract the tests look at, without a GPU: materials that are told apart by their colors, and what an object
 * is drawn with as text. */

#include "mesh_block.h"

#include "forgedcc/render/extract/extract.h"

#include "renderkit/renderkit.h"

#include "coredcc/api/resolve.h"
#include "coredcc/command/block_commands.h"
#include "coredcc/command/block_edits.h"
#include "coredcc/command/executor.h"
#include "coredcc/graph/def.h"
#include "coredcc/graph/provider.h"

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace extractdoc {

using namespace forgedcc;
using namespace forgedcc::render;
using coredcc::BlockHandle;
using coredcc::NodeId;
using coredcc::PropValue;
using coredcc::Status;

inline int failures = 0;

inline bool check(bool ok, const char *what, int line)
{
  if (!ok) {
    printf("FAILED (line %d): %s\n", line, what);
    failures++;
  }
  return ok;
}
#define CHECK(expr) check((expr), #expr, __LINE__)

inline bool checkOk(const Status &s, const char *what)
{
  if (!s.ok()) {
    printf("FAILED: %s: %s\n", what, s.toString().c_str());
    failures++;
  }
  return s.ok();
}

inline void checkText(const std::string &got, const std::string &want, const char *what, int line)
{
  if (got != want) {
    printf("FAILED (line %d): %s: '%s', not '%s'\n", line, what, got.c_str(), want.c_str());
    failures++;
  }
}

/* A document with test meshes. Its materials are told apart by their colors, which are in `colors`. */
struct Doc {
  Host host;
  extract::Extractor extractor;
  RenderWorld world;
  extract::ExtractCounts counts;
  std::vector<std::string> colors;

  Doc()
  {
    checkOk(meshblock::addKit(host), "the kit");
  }
  coredcc::Context &ctx()
  {
    return host.context();
  }
  bool extract()
  {
    const bool ok = checkOk(extractor.extract(ctx(), &world, &counts), "extracting") && checkOk(world.validate(), "the world");
    for (const litestl::util::string &w : counts.warnings) {
      printf("warning: %s\n", w.c_str());
    }
    return ok;
  }
  BlockHandle named(const char *type, const char *name)
  {
    BlockHandle found;
    ctx().library()->forEach([&](BlockHandle b, const coredcc::Datablock &d) {
      found = d.type() == coredcc::TypeId::of(type) && strcmp(d.name().c_str(), name) == 0 ? b : found;
    });
    return found;
  }
  BlockHandle object(const char *name)
  {
    return named(coredcc::kObjectType, name);
  }
  PropValue to(BlockHandle b)
  {
    return b ? coredcc::detail::pointerTo(*ctx().library(), b) : PropValue();
  }
  bool run(const char *id, std::initializer_list<std::pair<const char *, PropValue>> inputs)
  {
    const coredcc::CommandDef *def = ctx().runtime().ext<coredcc::CommandRegistry>().find(id);
    coredcc::PropertyBag in = def->newInputs();
    for (const auto &[name, v] : inputs) {
      checkOk(in.set(name, v), name);
    }
    return checkOk(ctx().executor()->run(ctx(), *def, std::move(in)).status(), id);
  }
  /* A material of a color of its own; the newest, when several have the name. */
  BlockHandle material(const char *name)
  {
    colors.push_back(name);
    char call[160];
    snprintf(call, sizeof(call), "render.material.new(name='%s' baseColor=(%g, 0.25, 0.0))", name, double(colors.size()) / 64.0);
    checkOk(coredcc::invoke(ctx(), call).status(), name);
    return named(renderkit::kMaterialType, name);
  }
  /* A material whose emission is placed by the UV set @p set. */
  BlockHandle reads(const char *name, const char *set)
  {
    const BlockHandle uv = material(name);
    run(renderkit::kNewNetworkCommand, {{"material", to(uv)}});
    coredcc::GraphDef *net = coredcc::graphDefOf(*ctx().library(), renderkit::materialNetwork(*ctx().library(), uv));
    NodeId last;
    net->forEachNode([&](const coredcc::GraphNode &n) {
      last = strcmp(n.typeName().c_str(), renderkit::kShaderPrincipledNode) == 0 ? n.id() : last;
    });
    const NodeId map = *net->addNode(renderkit::kShaderUvMapNode);
    checkOk(net->setParam(map, "set", PropValue::ofString(set)), "set");
    checkOk(net->link({map, "uv"}, {last, "emission"}).status(), "the link");
    return uv;
  }
  void assign(BlockHandle target, BlockHandle m, const char *name = "")
  {
    run(renderkit::kAssignMaterialCommand, {{"target", to(target)}, {"material", to(m)}, {"name", PropValue::ofString(name)}});
  }

  std::string nameOf(const RenderMaterial &m) const
  {
    if (m.baseColor[1] != 0.25f) {
      return "-";
    }
    const int at = int(std::lround(double(m.baseColor[0]) * 64.0)) - 1;
    return at >= 0 && at < int(colors.size()) ? colors[size_t(at)] : "?";
  }
  const RenderObject *drawn(const char *name)
  {
    const uint64_t source = object(name).computeHash();
    for (const RenderObject &o : world.objects) {
      if (o.source == source) {
        return &o;
      }
    }
    return nullptr;
  }
  const RenderMesh *mesh(const char *name)
  {
    const RenderObject *o = drawn(name);
    for (const RenderMesh &m : world.meshes) {
      if (o != nullptr && m.id == o->mesh) {
        return &m;
      }
    }
    return nullptr;
  }
  /* What the object is drawn with: "Red" for one draw, or "Red: Red Blue -" with a material for each part. */
  std::string look(const char *name)
  {
    const RenderObject *o = drawn(name);
    if (o == nullptr) {
      return "not drawn";
    }
    std::string text = nameOf(o->material);
    for (int i = 0; o->partMaterials >= 0 && i < int(mesh(name)->parts.size()); i++) {
      text += (i == 0 ? ": " : " ") + nameOf(world.partMaterials[o->partMaterials + i]);
    }
    return text;
  }
  /* All warnings, a line each. */
  std::string said() const
  {
    std::string text;
    for (const litestl::util::string &w : counts.warnings) {
      text += std::string(text.empty() ? "" : "\n") + w.c_str();
    }
    return text;
  }
};
#define LOOK(d, name, want) checkText((d).look(name), want, name, __LINE__)
#define SAID(d, want) checkText((d).said(), want, "the warnings", __LINE__)

} // namespace extractdoc
