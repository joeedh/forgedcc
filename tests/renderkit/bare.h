#pragma once

/* What the tests of the kit `render` share: the checks, the least host, a bare coredcc Runtime with the kit, and
 * documents read and written. */
#include "renderkit/renderkit.h"

#include "coredcc/api/library_io.h"
#include "coredcc/api/ref_text.h"
#include "coredcc/api/resolve.h"
#include "coredcc/command/block_commands.h"
#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"
#include "coredcc/command/snapshot_audit.h"
#include "coredcc/graph/kind.h"
#include "coredcc/graph/node_type.h"
#include "coredcc/graph/provider.h"
#include "coredcc/graph/socket_type.h"
#include "coredcc/lib/block_list.h"
#include "coredcc/lib/io/library_io.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/object.h"
#include "coredcc/scene/scene.h"
#include "coredcc/scene/scene_bvh.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace renderkitTests {

using namespace coredcc;

inline int failures = 0;

inline void check(bool ok, const char *what, int line)
{
  if (!ok) {
    printf("FAILED (line %d): %s\n", line, what);
    failures++;
  }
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

/* An invocation's list of one block: `["ref"]`. */
inline std::string refList(const Runtime &rt, const BlockId &id)
{
  const PropValue list = blockList(std::span<const BlockId>(&id, 1));
  return "[\"" + formatRef(rt, list.listItem(0).asPointer()) + "\"]";
}

struct Root {
  int unused = 0;
};

/* The least host: a Runtime, a Library and an executor, a root struct with the kit's members, strict kits. */
struct Bare {
  Runtime rt;
  Library lib{&rt};
  Root root;
  LinearHistory history;
  CommandExecutor ex{&rt, &history};
  Context ctx{load()};

  /* Without a scene, the library is empty: a load needs that. */
  explicit Bare(bool withScene = true)
  {
    ctx.setExecutor(&ex);
    if (withScene) {
      Result<BlockHandle> scene = newScene(lib, "Scene");
      CDCC_CHECK(scene.ok(), "a scene");
      ctx.setScene(*scene);
    }
  }

  /* The kits, in order, then strict; the Context's root is the kit `bare`'s. */
  Context load()
  {
#ifndef NDEBUG
    rt.ext<SceneSettings>().auditLookups = true; /* as forgedcc's host does in debug builds */
#endif
    const Status added = rt.kits().add(renderkit::kit()).status();
    if (!added.ok()) {
      printf("the kit render: %s\n", added.message());
    }
    CDCC_CHECK(added.ok(), "the kit render");
    KitDef host("bare");
    host.dependency(renderkit::kKitId, 1).registerFn([this](Runtime &r) {
      CDCC_TRY(registerSceneCommands(r));
      ApiStruct s("bare.Root");
      renderkit::addRootMembers(s);
      PointerAccessor scene;
      scene.target = StructId::of(kSceneType);
      scene.get = [](const PointerRef &, Context &c) { return coredcc::detail::blockRoot(c, c.scene()); };
      s.addPointer(PropertyDef::pointerProp("scene", scene.target), std::move(scene));
      CDCC_TRY(r.ext<ApiRegistry>().add(std::move(s)).status());
      Root *data = &root;
      return r.ext<ApiRegistry>()
          .addRuntimeOwner("bare", StructId::of("bare.Root"), [data]() { return static_cast<void *>(data); })
          .status();
    });
    CDCC_CHECK(rt.kits().add(std::move(host)).ok(), "the kit bare");
    rt.kits().setStrict();
    return Context(&rt, &lib, rt.ext<ApiRegistry>().runtimeOwner("bare"));
  }

  /* The first Live block of `type` named `name`. */
  BlockHandle named(const char *type, const char *name)
  {
    BlockHandle found;
    lib.forEach([&](BlockHandle h, const Datablock &d) {
      if (!found && d.type() == TypeId::of(type) && d.state() == BlockState::Live &&
          strcmp(d.name().c_str(), name) == 0)
      {
        found = h;
      }
    });
    return found;
  }
  /* Runs `id` with pointer inputs, each a block or null. */
  Status run(const char *id, std::initializer_list<std::pair<const char *, BlockHandle>> pointers)
  {
    const CommandDef *def = rt.ext<CommandRegistry>().find(id);
    PropertyBag in = def->newInputs();
    for (const auto &[name, h] : pointers) {
      CDCC_TRY(in.set(name, h ? coredcc::detail::pointerTo(lib, h) : PropValue()));
    }
    return ex.run(ctx, *def, std::move(in)).status();
  }

  BlockHandle only()
  {
    BlockHandle found;
    lib.forEach([&](BlockHandle h, const Datablock &) {
      if (renderkit::materialOf(lib, h)) {
        found = h;
      }
    });
    return found;
  }
  double number(const char *path)
  {
    Result<PropValue> v = getValue(ctx, path);
    return v.ok() ? v->asFloat() : -1.0;
  }
};

inline bool near(double a, double b)
{
  return std::fabs(a - b) < 1e-6;
}

inline bool readFile(const char *path, std::vector<uint8_t> *out)
{
  FILE *f = fopen(path, "rb");
  if (f == nullptr) {
    return false;
  }
  for (int c = fgetc(f); c != EOF; c = fgetc(f)) {
    out->push_back(uint8_t(c));
  }
  fclose(f);
  return true;
}

/** A bare Runtime with @p bytes loaded; null, counting a failure, if they don't load cleanly. */
inline std::unique_ptr<Bare> loaded(std::span<const uint8_t> bytes, const char *what)
{
  auto b = std::make_unique<Bare>(false);
  Result<LoadReport> r = loadLibrary(b->ctx, bytes);
  if (!checkOk(r.status(), what)) {
    return nullptr;
  }
  printf("%s: %lld records, %lld issues, %lld placeholders\n", what, (long long)r->records,
         (long long)r->issues.total, (long long)r->missingType);
  CHECK(r->issues.total == 0 && r->missingType == 0);
  return b;
}

inline litestl::util::Vector<uint8_t> saved(Bare &b)
{
  Result<litestl::util::Vector<uint8_t>> s = saveLibrary(b.lib);
  checkOk(s.status(), "saving");
  return s.ok() ? std::move(s).value() : litestl::util::Vector<uint8_t>();
}

/** Runs @p nothing, a command that finds everything as it asks, and checks that it adds no undo step: the history is the
 * same, a step that was undone before it can still be redone, the saved file is the same, and coredcc's audit finds no
 * changed block. That undone step stays undone, so what could be redone before this call can't be any more. */
template <typename Fn> void checkNothingToDo(Bare &b, const char *what, Fn nothing)
{
  checkOk(invoke(b.ctx, "core.object.new(name='Undone')").status(), "a step to undo");
  checkOk(b.history.undo(b.ctx), "undoing it");
  SnapshotAudit &audit = b.rt.ext<SnapshotAudit>();
  const int findings = audit.findings();
  const HistoryState before = b.history.state();
  const litestl::util::Vector<uint8_t> file = saved(b);
  audit.setEnabled(true);
  const Status ran = nothing();
  audit.setEnabled(false);
  checkOk(ran, what);
  const HistoryState after = b.history.state();
  const litestl::util::Vector<uint8_t> now = saved(b);
  const bool same = after.serial == before.serial && after.undoId == before.undoId && after.redoId == before.redoId;
  if (!same || !b.history.canRedo()) {
    printf("FAILED: %s added an undo step\n", what);
    failures++;
  }
  if (now.size() != file.size() || memcmp(now.data(), file.data(), size_t(file.size())) != 0) {
    printf("FAILED: %s changed the saved file\n", what);
    failures++;
  }
  CHECK(audit.findings() == findings);
  checkOk(b.history.redo(b.ctx), "redoing the undone step");
  checkOk(b.history.undo(b.ctx), "undoing it again");
}

/** test_nothing_to_do.cc: the kit's commands, called again with what is there already. */
void testNothingToDo();

} // namespace renderkitTests
