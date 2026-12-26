#pragma once

/* A document with objects in materials made of a folder of texture sets, for the programs run by hand: pictures.cc, times.cc. */
#include "../instances/scenes.h"

#include "renderkit/renderkit.h"

#include "coredcc/api/resolve.h"
#include "coredcc/graph/def.h"
#include "coredcc/graph/provider.h"

#include <cmath>

using namespace instancescenes;
using coredcc::GraphDef;
using coredcc::NodeId;

enum class Relief { None, Map, Heights };

struct Look {
  Relief relief = Relief::None;
  /* Bump's Distance. */
  double distance = 0.005;
  /* The UV set of the images, or null for Box projection with @p blend. */
  const char *uv = nullptr;
  double blend = 0.0;
  /* The set's albedo and roughness, or the plain material. */
  bool colors = true;
  /* False: what the map's mipmaps average away doesn't make the surface rougher. */
  bool rougher = true;
};

struct Gallery : Document {
  std::string sets;
  int materials = 0;

  BlockHandle named(const char *type, const std::string &name)
  {
    BlockHandle found;
    host.context().library()->forEach([&](BlockHandle b, const coredcc::Datablock &d) {
      found = d.type() == coredcc::TypeId::of(type) && name == d.name().c_str() ? b : found;
    });
    return found;
  }
  PropValue pointer(BlockHandle b)
  {
    return coredcc::detail::pointerTo(*host.context().library(), b);
  }
  void runWith(const char *id, std::initializer_list<std::pair<const char *, BlockHandle>> pointers)
  {
    coredcc::Context &ctx = host.context();
    const coredcc::CommandDef *def = ctx.runtime().ext<coredcc::CommandRegistry>().find(id);
    coredcc::PropertyBag in = def->newInputs();
    for (const auto &[name, b] : pointers) {
      CHECK(in.set(name, pointer(b)).ok());
    }
    checkOk(ctx.executor()->run(ctx, *def, std::move(in)).status(), id);
  }

  /* A new material's network, and its Principled BSDF. */
  GraphDef *network(const std::string &name, NodeId *principled)
  {
    run("render.material.new(name='" + name + "')");
    const BlockHandle m = named(renderkit::kMaterialType, name);
    runWith(renderkit::kNewNetworkCommand, {{"material", m}});
    GraphDef *net = coredcc::graphDefOf(*host.context().library(), renderkit::materialNetwork(*host.context().library(), m));
    net->forEachNode([&](const coredcc::GraphNode &n) {
      *principled = strcmp(n.typeName().c_str(), renderkit::kShaderPrincipledNode) == 0 ? n.id() : *principled;
    });
    return net;
  }

  /* A material of the set @p set. With @p uv, its images lie by that UV set, else by Box projection. */
  std::string material(const std::string &set, const Look &look)
  {
    const char *uv = look.uv;
    const std::string name = set + "_" + std::to_string(++materials);
    NodeId principled;
    GraphDef *net = network(name, &principled);
    const auto link = [&](NodeId from, const char *out, NodeId to, const char *in) {
      checkOk(net->link({from, out}, {to, in}).status(), in);
    };
    const auto image = [&](const char *map, const char *space) {
      const std::string block = name + "_" + map;
      run("render.image.open(path='" + sets + "/" + set + "/" + map + ".png' name='" + block + "' colorSpace='" + space + "')");
      const NodeId n = *net->addNode(renderkit::kShaderImageTextureNode);
      checkOk(net->setParam(n, "image", pointer(named(renderkit::kImageType, block))), "image");
      checkOk(net->setParam(n, "blend", PropValue::ofFloat(look.blend)), "blend");
      if (uv != nullptr) {
        const NodeId place = *net->addNode(renderkit::kShaderUvMapNode);
        checkOk(net->setParam(place, "set", PropValue::ofString(uv)), "set");
        checkOk(net->setParam(n, "projection", PropValue::ofEnum(1)), "projection");
        link(place, "uv", n, "vector");
      }
      return n;
    };
    if (look.colors) {
      link(image("albedo", "srgb"), "color", principled, "baseColor");
      link(image("roughness", "data"), "color", principled, "roughness");
    }
    if (look.relief == Relief::Heights) {
      const NodeId bump = *net->addNode(renderkit::kShaderBumpNode);
      checkOk(net->setLiteral(bump, "distance", PropValue::ofFloat(look.distance)), "distance");
      link(image("height", "data"), "color", bump, "height");
      link(bump, "normal", principled, "normal");
    }
    if (look.relief == Relief::Map) {
      const NodeId map = *net->addNode(renderkit::kShaderNormalMapNode), from = image("normal", "data");
      if (look.rougher) {
        link(from, "color", map, "color");
      }
      else { /* the color isn't straight from the image */
        const NodeId same = *net->addNode(renderkit::kShaderMixColorNode);
        checkOk(net->setLiteral(same, "factor", PropValue::ofFloat(0.0)), "factor");
        link(from, "color", same, "a");
        link(same, "color", map, "color");
      }
      link(map, "normal", principled, "normal");
    }
    return name;
  }

  copiesblock::Shape &object(const char *name, const std::string &material, double x)
  {
    BlockHandle data;
    copiesblock::Copies *c = copiesblock::addCopies(host, copiesblock::kBoth, name, &data);
    c->ownNames = {material};
    place(name, x, 0.0);
    return c->own;
  }
};
