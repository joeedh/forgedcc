/* What the kit's object-data types share: a root collection by name, and an object made for new data. */
#include "kit_parts.h"

#include "coredcc/api/struct.h"
#include "coredcc/command/executor.h"
#include "coredcc/lib/registry.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/scene.h"

#include <cstring>

namespace renderkit::detail {

using namespace coredcc;

bool isSceneObject(Runtime &rt, const Datablock &b)
{
  if (b.type() == TypeId::of(kObjectType)) {
    return true;
  }
  const BlockTypeRegistry::Entry *t = rt.ext<BlockTypeRegistry>().find(b.type());
  return t != nullptr && rt.ext<ApiRegistry>().isA(t->info.dataStruct, StructId::of(kSceneObjectStruct));
}

PointerRef blockRef(const Library &lib, BlockHandle h, TypeId type, StructId st)
{
  const Datablock *b = lib.get(h);
  return b && b->type() == type && b->state() == BlockState::Live ? PointerRef{b->clientData(), st, OwnerKey::ofBlock(b->id())}
                                                                   : PointerRef();
}

namespace {

litestl::util::Vector<BlockHandle> blocksOf(const Library &lib, TypeId type)
{
  litestl::util::Vector<BlockHandle> out;
  lib.forEach([&](BlockHandle h, const Datablock &b) {
    if (b.type() == type && b.state() == BlockState::Live) {
      out.append(h);
    }
  });
  return out;
}

} // namespace

CollectionAccessor blocksAccessor(TypeId type, StructId st)
{
  CollectionAccessor c;
  c.itemStruct = st;
  c.length = [type](const PointerRef &, Context &ctx) { return int64_t(blocksOf(*ctx.library(), type).size()); };
  c.at = [type, st](const PointerRef &, Context &ctx, int64_t i) {
    litestl::util::Vector<BlockHandle> all = blocksOf(*ctx.library(), type);
    return i >= 0 && i < int64_t(all.size()) ? blockRef(*ctx.library(), all[int(i)], type, st) : PointerRef();
  };
  c.lookup = [type, st](const PointerRef &, Context &ctx, const KeySegment &key) {
    const Library &lib = *ctx.library();
    for (BlockHandle h : blocksOf(lib, type)) {
      if (key.kind == KeySegment::Kind::StringKey && strcmp(lib.get(h)->name().c_str(), key.text.c_str()) == 0) {
        return blockRef(lib, h, type, st);
      }
    }
    return PointerRef();
  };
  c.keyOf = [](const PointerRef &, Context &ctx, const PointerRef &item) {
    const Library &lib = *ctx.library();
    return KeySegment::stringKey(lib.get(lib.find(item.owner.block))->name().c_str());
  };
  return c;
}

Status addNameMember(ApiStruct &s)
{
  ValueAccessor name;
  name.get = [](const PointerRef &self, Context &ctx) {
    const Library &lib = *ctx.library();
    return PropValue::ofString(lib.get(lib.find(self.owner.block))->name().c_str());
  };
  name.set = [](const PointerRef &self, Context &ctx, const PropValue &v) {
    return ctx.library()->rename(ctx.library()->find(self.owner.block), v.asString().c_str());
  };
  s.add(PropertyDef::stringProp("name").maxLength(64).uiName("Name"), std::move(name));
  return Status();
}

Result<const ObjectEval *> evaluatedMember(Context &ctx, BlockHandle object)
{
  CDCC_TRY(evaluateScene(ctx));
  const Scene *scene = activeScene(ctx);
  for (int i = 0; scene && i < int(scene->evaluatedObjects().size()); i++) {
    if (scene->evaluatedObjects()[i] == object) {
      const ObjectEval *e = &scene->results()[size_t(i)];
      return e->member ? e : nullptr;
    }
  }
  return static_cast<const ObjectEval *>(nullptr);
}

Result<PropValue> newObjectFor(Context &ctx, BlockHandle data, const PropValue &name, const PropValue &location)
{
  const CommandDef *def = ctx.runtime().ext<CommandRegistry>().find(kNewObjectCommand);
  if (def == nullptr) {
    return Status::error(StatusCode::FailedPrecondition, "This host has no core.object.new, so it can't make objects.");
  }
  PropertyBag sub = def->newInputs();
  CDCC_TRY(sub.set("data", coredcc::detail::pointerTo(*ctx.library(), data)));
  CDCC_TRY(sub.set("name", name));
  CDCC_TRY(sub.set("location", location));
  Result<PropertyBag> out = ctx.executor()->runSub(ctx, *def, std::move(sub));
  CDCC_TRY(out.status());
  return *out->get("object");
}

} // namespace renderkit::detail
