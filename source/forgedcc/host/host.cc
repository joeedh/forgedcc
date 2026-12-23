#include "forgedcc/host/host.h"

#include "coredcc/bind/foreign_command.h"
#include "coredcc/api/struct.h"
#include "coredcc/base/kit.h"
#include "coredcc/bind/manager.h"
#include "coredcc/command/executor.h"
#include "coredcc/command/last_used.h"
#include "coredcc/drive/drive.h"
#include "coredcc/drive/driver_list.h"
#include "coredcc/graph/commands.h"
#include "coredcc/lib/library.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/evaluated.h"
#include "coredcc/scene/object.h"
#include "coredcc/scene/scene.h"
#include "coredcc/scene/scene_bvh.h"
#include "coredcc/tool/builtins.h"
#include "coredcc/tool/manager.h"
#include "coredcc/tool/settings.h"

#include "renderkit/renderkit.h"

#include "ubertopo/dcc/complex_api.h"
#include "ubertopo/topo/schema.h"

#include "litestl/binding/manager.h"
#include "litestl/util/alloc.h"

#include <functional>

#ifdef FORGEDCC_GPU
#  include "forgedcc/host/render_api.h"
#  include "gpu_probe.h"
#else
namespace forgedcc {
static void destroyRenderState(RenderState *) {}
} // namespace forgedcc
#endif

namespace forgedcc {

using namespace coredcc;
namespace dcc = ubertopo::dcc;

namespace {

constexpr const char *kDocumentStruct = "forgedcc.Document";
constexpr const char *kDocumentOwner = "document";
constexpr const char *kHostKit = "forgedcc";

/* The root's members reach everything through the Context; the owner needs an instance. */
struct Root {
  int unused = 0;
};

bool isComplex(const Library &lib, BlockHandle h)
{
  const Datablock *b = lib.get(h);
  return b && b->type() == dcc::complex_type<double>() && lib.data(h);
}

/* Not one that was deleted and is kept for undo. */
bool isScene(const Library &lib, BlockHandle h)
{
  const Datablock *b = lib.get(h);
  return b && b->type() == TypeId::of(kSceneType) && b->state() == BlockState::Live;
}

PointerRef complexRoot(Context &ctx, BlockHandle h)
{
  return dcc::complex_ref(*ctx.library(), h);
}

/* The blocks that @p is accepts, in the Library's order, by name: of two with one name, the name gives the first.
 * @p root points to a block's data, an @p item. */
CollectionAccessor blocksAccessor(StructId item, bool (*is)(const Library &, BlockHandle),
                                  PointerRef (*root)(Context &, BlockHandle))
{
  auto find = [is, root](Context &ctx, const std::function<bool(const Datablock &)> &want) {
    PointerRef r;
    const Library &lib = *ctx.library();
    lib.forEach([&](BlockHandle h, const Datablock &b) {
      if (!r.data && is(lib, h) && want(b)) {
        r = root(ctx, h);
      }
    });
    return r;
  };
  CollectionAccessor c;
  c.itemStruct = item;
  c.length = [is](const PointerRef &, Context &ctx) {
    int64_t n = 0;
    const Library &lib = *ctx.library();
    lib.forEach([&](BlockHandle h, const Datablock &) { n += is(lib, h); });
    return n;
  };
  c.at = [find](const PointerRef &, Context &ctx, int64_t i) {
    return find(ctx, [i](const Datablock &) mutable { return i-- == 0; });
  };
  c.lookup = [find](const PointerRef &, Context &ctx, const KeySegment &key) {
    return find(ctx, [&key](const Datablock &b) { return b.name() == key.text; });
  };
  c.keyOf = [](const PointerRef &, Context &ctx, const PointerRef &item) {
    const Library &lib = *ctx.library();
    return KeySegment::stringKey(lib.get(lib.find(item.owner.block))->name().c_str());
  };
  return c;
}

/* The kit `forgedcc`: the document's root struct and owner. coredcc's register* calls open
 * `core` scopes of their own, so what they add stays coredcc's. */
Status registerHost(Runtime &rt, Root &root)
{
  CDCC_TRY(registerSceneCommands(rt));
  CDCC_TRY(registerGraphCommands(rt));
  CDCC_TRY(registerDriveTypes(rt));
  CDCC_TRY(registerToolBuiltins(rt));
  ApiRegistry &reg = rt.ext<ApiRegistry>();
  ApiStruct s(kDocumentStruct);
  PointerAccessor scene;
  scene.target = StructId::of(kSceneType);
  scene.get = [](const PointerRef &, Context &ctx) {
    return coredcc::detail::blockRoot(ctx, ctx.scene());
  };
  s.addPointer(PropertyDef::pointerProp("scene", scene.target).access(PropAccess::Optional), std::move(scene));
  s.addCollection(PropertyDef::collectionProp("complexes", StructId::of(dcc::kComplexStruct)),
                  blocksAccessor(StructId::of(dcc::kComplexStruct), isComplex, complexRoot));
  s.addCollection(PropertyDef::collectionProp("scenes", StructId::of(kSceneType)),
                  blocksAccessor(StructId::of(kSceneType), isScene, coredcc::detail::blockRoot));
  rt.ext<LastUsedStore>().addCollectionTo(s);
  rt.ext<ToolSettingsStore>().addCollectionTo(s);
  addEvaluated(s);
  addDriverGraphsMember(s);
  renderkit::addRootMembers(s);
  CDCC_TRY(reg.add(std::move(s)).status());
  Root *data = &root;
  return reg
      .addRuntimeOwner(kDocumentOwner, StructId::of(kDocumentStruct), [data]() { return static_cast<void *>(data); })
      .status();
}

/* Kits in dependency order, then strict: from here on a registration outside a kit is refused. */
Context makeContext(Runtime &rt, Library &lib, Root &root)
{
#ifndef NDEBUG
  /* Debug builds check each patched scene lookup against a full one, as coredcc's test documents do:
   * a block whose answers change with nothing naming it fails with Internal. */
  rt.ext<SceneSettings>().auditLookups = true;
#endif
  ubertopo::topo::register_column_types(); /* process-wide, outside the Runtime's registries */
  CDCC_CHECK(rt.kits().add(dcc::ubertopo_kit()).ok(), "forgedcc: loading the kit ubertopo");
  CDCC_CHECK(rt.kits().add(renderkit::kit()).ok(), "forgedcc: loading the kit render");
  KitDef def(kHostKit);
  def.version(1)
      .uiName("forgedcc")
      .description("The document: its scene, its complexes and what forgedcc adds to them.")
      .dependency("ubertopo", 1)
      .dependency(renderkit::kKitId, 1)
      .registerFn([&root](Runtime &r) { return registerHost(r, root); });
  CDCC_CHECK(rt.kits().add(std::move(def)).ok(), "forgedcc: loading the kit forgedcc");
  CDCC_CHECK(rt.kits().unownedCount() == 0, "forgedcc: something was registered outside every kit");
  rt.kits().setStrict();
  return Context(&rt, &lib, rt.ext<ApiRegistry>().runtimeOwner(kDocumentOwner));
}

} // namespace

/* Members in construction order; they go in the reverse one. */
class HostParts {
public:
  explicit HostParts(bool withScene) : lib(&rt), ctx(makeContext(rt, lib, root))
  {
    ctx.setExecutor(&ex);
    ctx.setTools(&tools);
    if (withScene) {
      Result<BlockHandle> scene = newScene(lib, "Scene");
      CDCC_CHECK(scene.ok(), "forgedcc: making the document's scene");
      ctx.setScene(*scene);
    }
  }
  ~HostParts()
  {
    destroyRenderState(render);
    tools.shutdown(ctx);
    ctx.setTools(nullptr);
    history.clear();
    rt.takeStickyError().ignore(); /* a script discard that threw during clear() */
  }

  Runtime rt;
  Library lib;
  Root root;
  LinearHistory history;
  CommandExecutor ex{&rt, &history};
  Context ctx;
  ToolManager tools{rt};
  /* Goes first: its GPU resources don't depend on the rest. */
  RenderState *render = nullptr;
};

Host::Host(bool withScene) : parts_(litestl::alloc::New<HostParts>("forgedcc::HostParts", withScene)) {}

Host::~Host()
{
  litestl::alloc::Delete(parts_);
}

Context &Host::context()
{
  return parts_->ctx;
}

RenderState *&Host::renderState()
{
  return parts_->render;
}

const litestl::binding::types::Struct<Host> *Host::defineBindings()
{
  static litestl::binding::types::Struct<Host> *st = nullptr;
  if (!st) {
    litestl::alloc::PermanentGuard guard;
    st = new litestl::binding::types::Struct<Host>("forgedcc::Host", sizeof(Host));
  }
  return st;
}

Host *newDocument()
{
  return litestl::alloc::New<Host>("forgedcc::Host");
}

Host *newEmptyDocument()
{
  return litestl::alloc::New<Host>("forgedcc::Host", false);
}

Status useFirstScene(Host &h)
{
  Context &ctx = h.context();
  CDCC_TRY(script::hostGate(ctx, "forgedcc::useFirstScene", script::HostGate::Write));
  BlockHandle first;
  ctx.library()->forEach([&](BlockHandle b, const Datablock &d) {
    if (!first && d.type() == TypeId::of(kSceneType) && d.state() == BlockState::Live) {
      first = b;
    }
  });
  if (!first) {
    return Status::error(StatusCode::NotFound, "The document has no scene. Load a file that has one first.");
  }
  ctx.setScene(first);
  return Status();
}

Context *context(Host &h)
{
  return &h.context();
}

litestl::binding::BindingManager *manager()
{
  static litestl::binding::BindingManager *mgr = nullptr;
  if (!mgr) {
    litestl::alloc::PermanentGuard guard;
    mgr = litestl::alloc::New<litestl::binding::BindingManager>("forgedcc BindingManager");
    script::addBindings(mgr);
    mgr->add(litestl::binding::Bind<Host>());
    BIND_FUNCTION(mgr, "forgedcc::newDocument", forgedcc::newDocument, MARGS()).returnsOwned();
    BIND_FUNCTION(mgr, "forgedcc::newEmptyDocument", forgedcc::newEmptyDocument, MARGS()).returnsOwned();
    BIND_FUNCTION(mgr, "forgedcc::useFirstScene", forgedcc::useFirstScene, MARGS("h"));
    BIND_FUNCTION(mgr, "forgedcc::context", forgedcc::context, MARGS("h"));
    BIND_FUNCTION(mgr, "forgedcc::addBox", forgedcc::addBox, MARGS("h", "name", "size"));
    BIND_FUNCTION(mgr, "forgedcc::addBoxAt", forgedcc::addBoxAt, MARGS("h", "name", "size", "x", "y", "z"));
    BIND_FUNCTION(mgr, "forgedcc::addSolid", forgedcc::addSolid,
                  MARGS("h", "name", "xyz", "loops", "sizes", "x", "y", "z"));
#ifdef FORGEDCC_GPU
    addGpuBindings(mgr);
    addRenderBindings(mgr);
#endif
    mgr->validate();
  }
  return mgr;
}

} // namespace forgedcc
