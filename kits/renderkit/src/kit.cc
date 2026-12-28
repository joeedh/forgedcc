/* The kit `render` (docs/plans/2026-12-03-c3-neutral-blocks.md §3.1). */
#include "renderkit/renderkit.h"

#include "kit_parts.h"

#include "coredcc/lib/registry.h"

namespace renderkit {

using namespace coredcc;

namespace {

Status registerAll(Runtime &rt)
{
  ClientRegistry &clients = rt.ext<ClientRegistry>();
  if (!clients.isRegistered(ClientId::of(kClient))) {
    CDCC_TRY(clients.add(kClient).status());
  }
  CDCC_TRY(detail::registerImage(rt));
  CDCC_TRY(detail::registerNetwork(rt));
  CDCC_TRY(detail::registerMaterial(rt));
  CDCC_TRY(detail::registerSlot(rt));
  CDCC_TRY(detail::registerObjectShadows(rt));
  CDCC_TRY(detail::registerSmoothNormals(rt));
  CDCC_TRY(detail::registerLight(rt));
  CDCC_TRY(detail::registerLookAt(rt));
  CDCC_TRY(detail::registerCamera(rt));
  return Status();
}

} // namespace

KitDef kit()
{
  KitDef def(kKitId);
  def.version(1)
      .uiName("Materials, Lights and Cameras")
      .description("Materials, lights and cameras that any host can render, and the node networks that shade "
                   "materials. forgedcc draws them; another host maps them to its own.")
      .registerFn([](Runtime &rt) { return registerAll(rt); });
  return def;
}

void addRootMembers(ApiStruct &root)
{
  root.addCollection(PropertyDef::collectionProp("materials", StructId::of(kMaterialStruct))
                         .uiName("Materials")
                         .description("The document's materials, by name."),
                     detail::materialsAccessor());
  root.addCollection(PropertyDef::collectionProp("images", StructId::of(kImageStruct))
                         .uiName("Images")
                         .description("The document's image files, by name."),
                     detail::blocksAccessor(TypeId::of(kImageType), StructId::of(kImageStruct)));
  root.addCollection(PropertyDef::collectionProp("lights", StructId::of(kLightStruct))
                         .uiName("Lights")
                         .description("The document's lights, by name: the data their objects place."),
                     detail::blocksAccessor(TypeId::of(kLightType), StructId::of(kLightStruct)));
  root.addCollection(PropertyDef::collectionProp("cameras", StructId::of(kCameraStruct))
                         .uiName("Cameras")
                         .description("The document's cameras, by name: the data their objects place."),
                     detail::blocksAccessor(TypeId::of(kCameraType), StructId::of(kCameraStruct)));
}

} // namespace renderkit
