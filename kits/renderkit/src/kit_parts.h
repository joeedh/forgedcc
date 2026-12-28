#pragma once

/* What the kit's parts give kit.cc: each registers its types, structs and commands. */
#include "renderkit/renderkit.h"

#include "coredcc/scene/evaluated.h"

namespace renderkit::detail {

/** The kind kShaderKind and the closure, with coredcc's graph block, which a material's network points at. */
coredcc::Status registerNetwork(coredcc::Runtime &rt);
/** The shader node types (nodes.cc); registerNetwork calls it. */
coredcc::Status registerNodes(coredcc::Runtime &rt);
/** The image block and its command; before registerNetwork, whose Image Texture node points at one. */
coredcc::Status registerImage(coredcc::Runtime &rt);
coredcc::Status registerMaterial(coredcc::Runtime &rt);
coredcc::Status registerSlot(coredcc::Runtime &rt);
/** The slot's pair for @p name; null when it has none. */
const NamedMaterial *pairOf(const MaterialSlot &slot, std::string_view name);
coredcc::Status registerObjectShadows(coredcc::Runtime &rt);
coredcc::Status registerSmoothNormals(coredcc::Runtime &rt);
coredcc::Status registerLight(coredcc::Runtime &rt);
coredcc::Status registerLookAt(coredcc::Runtime &rt);
coredcc::Status registerCamera(coredcc::Runtime &rt);
coredcc::CollectionAccessor materialsAccessor();
/** A material block as a datapath pointer; a null one for any other block. */
coredcc::PointerRef materialRef(const coredcc::Library &lib, coredcc::BlockHandle h);

/** A Live block of `type` as a datapath pointer to `st`; a null one otherwise. */
coredcc::PointerRef blockRef(const coredcc::Library &lib, coredcc::BlockHandle h, coredcc::TypeId type,
                             coredcc::StructId st);
/** A root collection of the blocks of `type`, by name. */
coredcc::CollectionAccessor blocksAccessor(coredcc::TypeId type, coredcc::StructId st);
/** A `name` member that renames the block. */
coredcc::Status addNameMember(coredcc::ApiStruct &s);
/** Whether @p b is a scene object: coredcc's own, or one of a script's object types, whose struct's parent is
 * `coredcc.SceneObject` (docs/plans/2026-12-22-script-object-geometry.md). */
bool isSceneObject(coredcc::Runtime &rt, const coredcc::Datablock &b);
/** Evaluates the scene and gives @p object's result, or null when it isn't a member of the scene. */
coredcc::Result<const coredcc::ObjectEval *> evaluatedMember(coredcc::Context &ctx, coredcc::BlockHandle object);
/** Runs `core.object.new` as a sub-command for `data`; its `object` output. */
coredcc::Result<coredcc::PropValue> newObjectFor(coredcc::Context &ctx, coredcc::BlockHandle data,
                                                 const coredcc::PropValue &name, const coredcc::PropValue &location);

} // namespace renderkit::detail
