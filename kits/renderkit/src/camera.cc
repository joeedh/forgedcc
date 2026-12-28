/* render.Camera, render.SceneView, `render.camera.newObject` and `render.scene.setCamera` (C3 step 5, the plan's
 * §3.5 and §3.6). */
#include "renderkit/renderkit.h"

#include "fields.h"
#include "kit_parts.h"

#include "coredcc/base/iface/owned.h"
#include "coredcc/base/iface/registry.h"
#include "coredcc/command/attachment_commands.h"
#include "coredcc/command/block_commands.h"
#include "coredcc/command/executor.h"
#include "coredcc/lib/attachment.h"
#include "coredcc/lib/registry.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/object.h"
#include "coredcc/scene/scene.h"

#include "litestl/binding/binding.h"
#include "litestl/util/alloc.h"

#include <cstddef>
#include <string>

namespace renderkit {

using namespace coredcc;
namespace lbt = litestl::binding::types;

namespace {

const TypeId kType = TypeId::of(kCameraType);
const StructId kStruct = StructId::of(kCameraStruct);
const TypeId kViewType = TypeId::of(kSceneViewType);
const StructId kViewStruct = StructId::of(kSceneViewStruct);
constexpr double kDegree = 3.14159265358979323846 / 180.0;

detail::Fields cameraFields()
{
  using detail::FieldType;
  detail::Fields f;
  f.append({PropertyDef::enumProp("projection")
                .item("perspective", int64_t(CameraProjection::Perspective), "Perspective",
                      "Far things look smaller, as through a lens.")
                .item("orthographic", int64_t(CameraProjection::Orthographic), "Orthographic",
                      "Things keep their size at any distance, as in a technical drawing.")
                .defaultValue(PropValue::ofEnum(int64_t(CameraProjection::Perspective)))
                .uiName("Projection"),
            FieldType::Enum, offsetof(Camera, projection)});
  f.append({PropertyDef::floatProp("fieldOfView")
                .subtype(PropSubtype::Angle)
                .unit(UnitFamily::Angle)
                .range(1.0 * kDegree, 179.0 * kDegree)
                .defaultValue(PropValue::ofFloat(0.8))
                .uiName("Field of View")
                .description("How much of the scene the picture shows, top to bottom, for a perspective camera. In radians: "
                             "0.8 is about 46 degrees."),
            FieldType::Float, offsetof(Camera, fieldOfView)});
  f.append({PropertyDef::floatProp("orthographicHeight")
                .subtype(PropSubtype::Distance)
                .unit(UnitFamily::Length)
                .range(1e-6, 1e9)
                .defaultValue(PropValue::ofFloat(10.0))
                .uiName("Orthographic Height")
                .description("How tall the picture is in the scene, for an orthographic camera."),
            FieldType::Float, offsetof(Camera, orthographicHeight)});
  f.append({PropertyDef::floatProp("nearClip")
                .subtype(PropSubtype::Distance)
                .unit(UnitFamily::Length)
                .range(1e-6, 1e9)
                .defaultValue(PropValue::ofFloat(0.1))
                .uiName("Near Clip")
                .description("Nothing nearer the camera than this is drawn. Less than the far clip."),
            FieldType::Float, offsetof(Camera, nearClip)});
  f.append({PropertyDef::floatProp("farClip")
                .subtype(PropSubtype::Distance)
                .unit(UnitFamily::Length)
                .range(1e-6, 1e9)
                .defaultValue(PropValue::ofFloat(1000.0))
                .uiName("Far Clip")
                .description("Nothing farther from the camera than this is drawn."),
            FieldType::Float, offsetof(Camera, farClip)});
  f.append({PropertyDef::floatProp("exposure")
                .range(-10.0, 30.0)
                .defaultValue(PropValue::ofFloat(15.0))
                .uiName("Exposure (EV100)")
                .description("15 suits daylight, 8 a lit room, 3 a night street. Each step lower makes the picture twice as "
                             "bright."),
            FieldType::Float, offsetof(Camera, exposure)});
  return f;
}

struct CameraProvider {
  void *data(const Datablock &b) const
  {
    return b.clientData();
  }
  void forEachRef(const Datablock &b, RefVisitor &v) const
  {
    if (Camera *c = static_cast<Camera *>(b.clientData())) {
      for (BlockEntry &e : c->unread) {
        for (RefCell &cell : e.refs) {
          v.visit(cell);
        }
      }
    }
  }
  void destroy(const Datablock &b)
  {
    litestl::alloc::Delete(static_cast<Camera *>(b.clientData()));
  }
  Status serialize(const Datablock &b, BlockWriter &out) const
  {
    const Camera *c = static_cast<const Camera *>(b.clientData());
    detail::writeFields(cameraFields(), c, out, c->unread);
    return Status();
  }
  Status deserialize(const Datablock &, BlockReader &in)
  {
    Camera *c = litestl::alloc::New<Camera>("renderkit::Camera");
    in.setData(c);
    detail::readFields(cameraFields(), c, in, c->unread);
    return Status();
  }
  Status duplicate(const Datablock &src, BlockCopy &out)
  {
    out.setData(litestl::alloc::New<Camera>("renderkit::Camera", *static_cast<const Camera *>(src.clientData())));
    return Status();
  }
  static lbt::Struct<CameraProvider> *defineBindings()
  {
    auto *st = new lbt::Struct<CameraProvider>("renderkit::CameraProvider", sizeof(CameraProvider));
    BIND_STRUCT_METHOD(st, data, MARGS("block"));
    BIND_STRUCT_METHOD(st, forEachRef, MARGS("block", "visitor"));
    BIND_STRUCT_METHOD(st, destroy, MARGS("block"));
    BIND_STRUCT_METHOD(st, serialize, MARGS("block", "out"));
    BIND_STRUCT_METHOD(st, deserialize, MARGS("block", "in"));
    BIND_STRUCT_METHOD(st, duplicate, MARGS("src", "out"));
    return st;
  }
};

struct ViewProvider {
  void destroy(void *data)
  {
    litestl::alloc::Delete(static_cast<SceneView *>(data));
  }
  void *create(const Datablock &)
  {
    return litestl::alloc::New<SceneView>("renderkit::SceneView");
  }
  void *copy(const Datablock &, const void *data, const Datablock &)
  {
    return litestl::alloc::New<SceneView>("renderkit::SceneView", *static_cast<const SceneView *>(data));
  }
  /* Payload version 1: one reference. */
  Status serialize(const Datablock &, const void *data, BlockWriter &out) const
  {
    out.ref(static_cast<const SceneView *>(data)->camera);
    return Status();
  }
  Status deserialize(const Datablock &, BlockReader &in)
  {
    SceneView *v = litestl::alloc::New<SceneView>("renderkit::SceneView");
    in.setData(v);
    in.ref(v->camera);
    return Status();
  }
  void forEachRef(const Datablock &, const void *data, RefVisitor &v) const
  {
    v.visit(const_cast<SceneView *>(static_cast<const SceneView *>(data))->camera);
  }
  static lbt::Struct<ViewProvider> *defineBindings()
  {
    auto *st = new lbt::Struct<ViewProvider>("renderkit::ViewProvider", sizeof(ViewProvider));
    BIND_STRUCT_METHOD(st, destroy, MARGS("data"));
    BIND_STRUCT_METHOD(st, create, MARGS("block"));
    BIND_STRUCT_METHOD(st, copy, MARGS("from", "data", "to"));
    BIND_STRUCT_METHOD(st, serialize, MARGS("block", "data", "out"));
    BIND_STRUCT_METHOD(st, deserialize, MARGS("block", "in"));
    BIND_STRUCT_METHOD(st, forEachRef, MARGS("block", "data", "visitor"));
    return st;
  }
};

Status refused(const std::string &text)
{
  return Status::error(StatusCode::FailedPrecondition, text.c_str());
}

/* Whether the scene's camera is an object in it whose data is a camera; evaluates the scene. */
Result<bool> hasCamera(Context &ctx)
{
  const BlockHandle object = sceneCamera(*ctx.library(), ctx.scene());
  if (!object) {
    return false;
  }
  Result<const ObjectEval *> e = detail::evaluatedMember(ctx, object);
  CDCC_TRY(e.status());
  return *e != nullptr && cameraOf(*ctx.library(), (*e)->data) != nullptr;
}

/*
 * `render.scene.setCamera`. With no SceneView on the scene, it attaches one through `core.block.attachData`, whose
 * undo and redo are the whole of it. With one, it writes the reference itself and keeps the old and new ids.
 */
struct SetCamera {
  BlockId scene;
  BlockId before;
  BlockId after;
  bool wrote = false;

  Status canRun(Context &ctx) const
  {
    return ctx.library() && ctx.scene() ? Status() : refused("There is no scene to set the camera of.");
  }
  Status exec(Context &ctx)
  {
    Library &lib = *ctx.library();
    Result<BlockHandle> h = coredcc::detail::blockOf(ctx, "camera");
    CDCC_TRY(h.status());
    if (*h) {
      const std::string name = lib.get(*h)->name().c_str();
      if (lib.get(*h)->type() != TypeId::of(kObjectType)) {
        return refused("'" + name + "' isn't an object. Choose a camera object in this scene.");
      }
      Result<const ObjectEval *> e = detail::evaluatedMember(ctx, *h);
      CDCC_TRY(e.status());
      if (*e == nullptr) {
        return refused("'" + name + "' isn't in this scene. Add it to the scene first, or choose a camera that is.");
      }
      if (cameraOf(lib, (*e)->data) == nullptr) {
        return refused("'" + name + "' isn't a camera. Choose an object whose data is a camera.");
      }
    }
    const BlockId id = *h ? lib.get(*h)->id() : BlockId();
    SceneView *view = static_cast<SceneView *>(lib.attachment(ctx.scene(), kViewType));
    if ((view ? view->camera.target : BlockId()) == id) {
      ctx.setChangedNothing(true); /* a scene without a view has no camera */
      return Status();
    }
    if (view == nullptr) {
      SceneView *made = litestl::alloc::New<SceneView>("renderkit::SceneView");
      made->camera.target = id;
      return attachUndo(ctx, ctx.scene(), kViewType, made);
    }
    scene = lib.get(ctx.scene())->id();
    before = view->camera.target;
    after = id;
    wrote = true;
    return lib.writeRef(view->camera, after);
  }
  Status write(Context &ctx, BlockId to)
  {
    Library &lib = *ctx.library();
    SceneView *view = static_cast<SceneView *>(lib.attachment(lib.find(scene), kViewType));
    if (view == nullptr) {
      return Status::error(StatusCode::Internal, "render.scene.setCamera: the scene view it changed is gone");
    }
    return lib.writeRef(view->camera, to);
  }
  void undo(Context &ctx)
  {
    if (wrote) {
      write(ctx, before).ignore();
    }
  }
  Status redo(Context &ctx)
  {
    return wrote ? write(ctx, after) : Status();
  }
  uint64_t byteSize() const
  {
    return sizeof(*this);
  }
  void discard()
  {
  }
  static lbt::Struct<SetCamera> *defineBindings()
  {
    auto *st = new lbt::Struct<SetCamera>("renderkit::SetCamera", sizeof(SetCamera));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, redo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

/*
 * `render.camera.newObject`: a camera block, its object through `core.object.new`, and, when the scene has no
 * camera, `render.scene.setCamera` with it. Both sub-commands undo and redo themselves; the block is this one's.
 */
struct NewCameraObject {
  LibraryRef lib;
  CreatedBlocks created;

  Status canRun(Context &ctx) const
  {
    return ctx.library() && ctx.scene() ? Status() : refused("There is no scene to add a camera to.");
  }
  Status exec(Context &ctx)
  {
    Library &l = *ctx.library();
    lib = l.ref();
    const PropertyBag &in = *ctx.inputs();
    Result<bool> had = hasCamera(ctx);
    CDCC_TRY(had.status());
    Camera *camera = litestl::alloc::New<Camera>("renderkit::Camera");
    Result<BlockHandle> h = l.create(kType, in.get("name")->asString().c_str(), camera);
    if (!h.ok()) {
      litestl::alloc::Delete(camera);
      return h.status();
    }
    created.add(l, *h);
    Result<PropValue> object = detail::newObjectFor(ctx, *h, *in.get("name"), *in.get("location"));
    CDCC_TRY(object.status());
    if (!*had) {
      const CommandDef *def = ctx.runtime().ext<CommandRegistry>().find(kSetCameraCommand);
      PropertyBag sub = def->newInputs();
      CDCC_TRY(sub.set("camera", *object));
      CDCC_TRY(ctx.executor()->runSub(ctx, *def, std::move(sub)).status());
    }
    return ctx.outputs()->set("object", *object);
  }
  void undo(Context &ctx)
  {
    created.undo(*ctx.library());
  }
  Status redo(Context &ctx)
  {
    return created.redo(*ctx.library());
  }
  uint64_t byteSize() const
  {
    return sizeof(*this) + created.byteSize();
  }
  void discard()
  {
    if (Library *l = lib.get()) {
      created.discard(*l);
    }
  }
  static lbt::Struct<NewCameraObject> *defineBindings()
  {
    auto *st = new lbt::Struct<NewCameraObject>("renderkit::NewCameraObject", sizeof(NewCameraObject));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, redo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

} // namespace

const Camera *cameraOf(const Library &lib, BlockHandle h)
{
  const Datablock *b = lib.get(h);
  return b && b->type() == kType && b->state() == BlockState::Live ? static_cast<const Camera *>(b->clientData())
                                                                     : nullptr;
}

BlockHandle sceneCamera(const Library &lib, BlockHandle scene)
{
  if (!scene) {
    return BlockHandle();
  }
  const SceneView *view = static_cast<const SceneView *>(lib.attachment(scene, kViewType));
  const BlockHandle h = view ? lib.resolveRef(view->camera) : BlockHandle();
  const Datablock *b = lib.get(h);
  return b && b->state() == BlockState::Live ? h : BlockHandle();
}

namespace detail {

Status registerCamera(Runtime &rt)
{
  const char *impl = "render.Camera#provider";
  CDCC_TRY((registerImpl<BlockProvider, CameraProvider>(rt, impl)));
  Result<Owned<BlockProvider>> p =
      own<BlockProvider>(rt, impl, litestl::alloc::New<CameraProvider>("renderkit::CameraProvider"));
  CDCC_TRY(p.status());
  BlockTypeInfo info;
  info.name = kCameraType;
  info.client = ClientId::of(kClient);
  info.dataStruct = kStruct;
  info.payloadVersion = 1;
  info.storage = BlockStorage::Payload;
  CDCC_TRY(rt.ext<BlockTypeRegistry>().add(info, std::move(p).value()).status());

  ApiStruct s(kCameraStruct);
  s.parent(StructId::of(kObjectDataStruct))
      .uiName("Camera")
      .description("A point of view to render from. It looks down its object's −z, with +y up.");
  CDCC_TRY(addNameMember(s));
  const Fields fields = cameraFields();
  s.addField(fields[0].def, &Camera::projection);
  s.addField(fields[1].def, &Camera::fieldOfView);
  s.addField(fields[2].def, &Camera::orthographicHeight);
  s.addField(fields[3].def, &Camera::nearClip);
  s.addField(fields[4].def, &Camera::farClip);
  s.addField(fields[5].def, &Camera::exposure);
  CDCC_TRY(rt.ext<ApiRegistry>().add(std::move(s)).status());

  const char *viewImpl = "render.SceneView#provider";
  CDCC_TRY((registerImpl<AttachmentProvider, ViewProvider>(rt, viewImpl)));
  Result<Owned<AttachmentProvider>> vp =
      own<AttachmentProvider>(rt, viewImpl, litestl::alloc::New<ViewProvider>("renderkit::ViewProvider"));
  CDCC_TRY(vp.status());
  AttachmentTypeInfo view;
  view.name = kSceneViewType;
  view.dataStruct = kViewStruct;
  view.payloadVersion = 1;
  view.onDuplicate = DuplicatePolicy::Copy;
  view.storage = BlockStorage::Payload;
  CDCC_TRY(rt.ext<AttachmentTypeRegistry>().add(view, std::move(vp).value()).status());

  /* The struct, for when coredcc puts attachments on the datapath (the plan's §9). */
  ApiStruct v(kSceneViewStruct);
  v.uiName("Scene View").description("What the scene is rendered from.");
  PointerAccessor camera;
  camera.target = StructId::of(kObjectType);
  camera.get = [](const PointerRef &self, Context &ctx) {
    const BlockHandle h = ctx.library()->resolveRef(static_cast<SceneView *>(self.data)->camera);
    return h ? coredcc::detail::blockRoot(ctx, h) : PointerRef();
  };
  camera.cell = [](const PointerRef &self, Context &) { return &static_cast<SceneView *>(self.data)->camera; };
  v.addPointer(PropertyDef::pointerProp("camera", StructId::of(kObjectType))
                   .access(PropAccess::ReadOnly | PropAccess::Optional)
                   .uiName("Camera")
                   .description("The camera object the scene is rendered from; set it with render.scene.setCamera. "
                                "Empty means the render's own camera."),
               std::move(camera));
  CDCC_TRY(rt.ext<ApiRegistry>().add(std::move(v)).status());

  CommandDef set(kSetCameraCommand);
  set.uiName("Set Scene Camera")
      .description("Renders the scene from a camera object in it. Leave the camera empty to render from the "
                   "render's own camera.")
      .input(PropertyDef::pointerProp("camera", StructId()).access(PropAccess::Optional).uiName("Camera"));
  CDCC_TRY(addNativeCommand<SetCamera>(rt, std::move(set)).status());

  CommandDef cmd(kNewCameraObjectCommand);
  cmd.uiName("Add Camera")
      .description("Adds a camera to the scene. If the scene has no camera yet, it renders from this one. Aim it "
                   "with render.lookAt.")
      .input(PropertyDef::stringProp("name")
                 .defaultValue(PropValue::ofString("Camera"))
                 .uiName("Name")
                 .access(PropAccess::NotRemembered))
      .input(PropertyDef::vecProp("location", 3)
                 .subtype(PropSubtype::Distance)
                 .unit(UnitFamily::Length)
                 .defaultValue(PropValue::ofVec3(0.0, 0.0, 0.0))
                 .uiName("Location")
                 .access(PropAccess::NotRemembered))
      .output(PropertyDef::pointerProp("object", StructId()).uiName("Object"));
  return addNativeCommand<NewCameraObject>(rt, std::move(cmd)).status();
}

} // namespace detail

} // namespace renderkit
