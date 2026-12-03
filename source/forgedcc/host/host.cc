#include "forgedcc/host/host.h"

#include "coredcc/api/struct.h"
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
#include "coredcc/tool/builtins.h"
#include "coredcc/tool/manager.h"
#include "coredcc/tool/settings.h"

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

/* The root's members reach everything through the Context; the owner needs an instance. */
struct Root {
  int unused = 0;
};

bool isComplex(const Library &lib, BlockHandle h)
{
  const Datablock *b = lib.get(h);
  return b && b->type() == dcc::complex_type<double>() && lib.data(h);
}

/* The complex blocks, in the Library's order, by name. */
CollectionAccessor complexesAccessor()
{
  auto find = [](Context &ctx, const std::function<bool(const Datablock &)> &want) {
    PointerRef r;
    const Library &lib = *ctx.library();
    lib.forEach([&](BlockHandle h, const Datablock &b) {
      if (!r.data && isComplex(lib, h) && want(b)) {
        r = dcc::complex_ref(lib, h);
      }
    });
    return r;
  };
  CollectionAccessor c;
  c.itemStruct = StructId::of(dcc::kComplexStruct);
  c.length = [](const PointerRef &, Context &ctx) {
    int64_t n = 0;
    const Library &lib = *ctx.library();
    lib.forEach([&](BlockHandle h, const Datablock &) { n += isComplex(lib, h); });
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

Context makeContext(Runtime &rt, Library &lib, Root &root)
{
  ubertopo::topo::register_column_types();
  CDCC_CHECK(registerSceneCommands(rt).ok(), "forgedcc: registering scenes");
  CDCC_CHECK(registerGraphCommands(rt).ok(), "forgedcc: registering graphs");
  CDCC_CHECK(registerDriveTypes(rt).ok(), "forgedcc: registering drivers");
  CDCC_CHECK(registerToolBuiltins(rt).ok(), "forgedcc: registering tools");
  CDCC_CHECK(dcc::register_complex(rt).ok(), "forgedcc: registering UberTopo's complex");
  ApiRegistry &reg = rt.ext<ApiRegistry>();
  ApiStruct s(kDocumentStruct);
  PointerAccessor scene;
  scene.target = StructId::of(kSceneType);
  scene.get = [](const PointerRef &, Context &ctx) {
    return coredcc::detail::blockRoot(ctx, ctx.scene());
  };
  s.addPointer(PropertyDef::pointerProp("scene", scene.target), std::move(scene));
  s.addCollection(PropertyDef::collectionProp("complexes", StructId::of(dcc::kComplexStruct)),
                  complexesAccessor());
  rt.ext<LastUsedStore>().addCollectionTo(s);
  rt.ext<ToolSettingsStore>().addCollectionTo(s);
  addEvaluated(s);
  addDriverGraphsMember(s);
  CDCC_CHECK(reg.add(std::move(s)).ok(), "forgedcc: registering the root struct");
  Root *data = &root;
  CDCC_CHECK(reg.addRuntimeOwner(kDocumentOwner,
                                 StructId::of(kDocumentStruct),
                                 [data]() { return static_cast<void *>(data); })
                 .ok(),
             "forgedcc: registering the root owner");
  return Context(&rt, &lib, reg.runtimeOwner(kDocumentOwner));
}

} // namespace

/* Members in construction order; they go in the reverse one. */
class HostParts {
public:
  HostParts() : lib(&rt), ctx(makeContext(rt, lib, root))
  {
    ctx.setExecutor(&ex);
    ctx.setTools(&tools);
    Result<BlockHandle> scene = newScene(lib, "Scene");
    CDCC_CHECK(scene.ok(), "forgedcc: making the document's scene");
    ctx.setScene(*scene);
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

Host::Host() : parts_(litestl::alloc::New<HostParts>("forgedcc::HostParts")) {}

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
    BIND_FUNCTION(mgr, "forgedcc::context", forgedcc::context, MARGS("h"));
    BIND_FUNCTION(mgr, "forgedcc::addBox", forgedcc::addBox, MARGS("h", "name", "size"));
    BIND_FUNCTION(mgr, "forgedcc::addBoxAt", forgedcc::addBoxAt, MARGS("h", "name", "size", "x", "y", "z"));
#ifdef FORGEDCC_GPU
    addGpuBindings(mgr);
    addRenderBindings(mgr);
#endif
    mgr->validate();
  }
  return mgr;
}

} // namespace forgedcc
