#include "forgedcc/host/generated.h"

#include "ubertopo/dcc/proc/generated_faces.h"

#include "coredcc/api/ref_text.h"
#include "coredcc/base/json_writer.h"
#include "coredcc/bind/foreign_command.h"
#include "coredcc/lib/library.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/object.h"
#include "coredcc/scene/pick.h"
#include "coredcc/scene/scene.h"

#include "litestl/binding/manager.h"
#include "litestl/util/map.h"

#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifdef FORGEDCC_GPU
#  include "forgedcc/host/render/frame.h"
#endif

namespace forgedcc {

using namespace coredcc;
namespace dcc = ubertopo::dcc;
using litestl::util::string;
using litestl::util::Vector;
using script::StringResult;

namespace {

/* A warning names this many objects, as the cut's do. */
constexpr size_t kNamesAWarning = 3;

/* Whether a script may ask for it now. A render reads the blocks' meshes, so it mustn't get new ones meanwhile. */
Status mayRun(Context &ctx, const char *what)
{
  CDCC_TRY(script::hostGate(ctx, what, script::HostGate::Read));
#ifdef FORGEDCC_GPU
  if (RenderCall::running()) {
    return Status::error(StatusCode::Busy, (string(what) + " can't run while a render reads the scene.").c_str());
  }
#endif
  return Status();
}

StringResult answer(Status status, JsonWriter *json = nullptr)
{
  StringResult r;
  r.status = std::move(status);
  if (r.status.ok() && json != nullptr) {
    r.value = string(json->take().c_str());
  }
  return r;
}

std::string_view view(const string &s)
{
  return std::string_view(s.c_str(), s.size());
}

/* What is wrong with a block, as the end of a sentence about the objects that show it; empty if nothing is. */
string trouble(const Library &lib, const dcc::Generated &block, bool many)
{
  const char *isnt = many ? " aren't drawn: " : " isn't drawn: ";
  switch (dcc::generated_state(lib, block)) {
  case dcc::GeneratedState::NotRun:
    return string(isnt) + "the graph hasn't run yet. Call updateGenerated.";
  case dcc::GeneratedState::NoGraph:
    return string(isnt) + "the generated block has no graph, or the graph was deleted.";
  case dcc::GeneratedState::Failed:
    return string(isnt) + "graph " + dcc::generated_error(lib, block).describe() + ".";
  case dcc::GeneratedState::Stale:
  case dcc::GeneratedState::Ready:
    break;
  }
  return string();
}

/* The generated block that @p text points to, for the function @p what, and its handle. */
Result<const dcc::Generated *> blockAt(Context &ctx, const char *what, const string &text, BlockHandle *data)
{
  const Library &lib = *ctx.library();
  const Result<StableRef> ref = parseRef(ctx.runtime(), view(text));
  CDCC_TRY(ref.status());
  *data = ref->owner.kind == OwnerKey::Kind::Block ? lib.find(ref->owner.block) : BlockHandle();
  const dcc::Generated *generated = dcc::generated_of(lib, *data);
  if (generated == nullptr) {
    return Status::error(StatusCode::InvalidArgument, (string(what) + ": " + text + " isn't a generated block").c_str());
  }
  return generated;
}

/* "'A'", "'A' and 'B'", "'A', 'B', 'C' and 4 more". */
string listed(const Vector<string> &names)
{
  const size_t shown = names.size() < kNamesAWarning ? names.size() : kNamesAWarning;
  string text;
  for (size_t i = 0; i < shown; i++) {
    text = text + (i == 0 ? "'" : i + 1 == names.size() ? " and '" : ", '") + names[int(i)] + "'";
  }
  if (names.size() > shown) {
    text = text + " and " + std::to_string(names.size() - shown).c_str() + " more";
  }
  return text;
}

} // namespace

bool isGenerated(const Library &lib, BlockHandle data)
{
  return dcc::generated_of(lib, data) != nullptr;
}

Status bringGeneratedUpToDate(Context &ctx, GeneratedRuns *runs)
{
  dcc::Generators *generators = ctx.runtime().ext<DocumentGenerators>().generators;
  if (generators == nullptr) {
    return Status::error(StatusCode::FailedPrecondition, "The document has no generators: it isn't one of forgedcc's.");
  }
  Result<GeneratedRuns> ran = generators->update(ctx);
  if (ran.ok() && runs != nullptr) {
    *runs = std::move(*ran);
  }
  return ran.status();
}

Vector<string> generatedWarnings(Context &ctx)
{
  Vector<string> out;
  const Library &lib = *ctx.library();
  const Scene *scene = activeScene(ctx);
  bool any = false;
  lib.forEachOfType(TypeId::of(dcc::kGeneratedType), [&](BlockHandle) { any = true; });
  if (!any || scene == nullptr) {
    return out;
  }
  /* The objects of one reason, in the scene's order. Many houses of one broken graph get one sentence. */
  struct Reason {
    string one, many;
    Vector<string> objects;
  };
  std::vector<Reason> reasons;
  litestl::util::Map<string, int> places;
  const auto add = [&](const string &one, const string &many, BlockHandle object) {
    if (one.size() == 0) {
      return;
    }
    const int *known = places.lookup_ptr(one);
    const int at = known != nullptr ? *known : int(reasons.size());
    if (known == nullptr) {
      places.insert(one, at);
      reasons.push_back({one, many, {}});
    }
    reasons[size_t(at)].objects.append(string(lib.get(object)->name()));
  };
  const std::span<const ObjectEval> results = scene->results();
  const Vector<BlockHandle> &handles = scene->evaluatedObjects();
  for (size_t i = 0; i < results.size(); i++) {
    const ObjectEval &e = results[i];
    const bool hidden = (e.flags & uint32_t(ObjectFlags::Hidden)) != 0;
    const dcc::Generated *block = e.member && !hidden ? dcc::generated_of(lib, e.data) : nullptr;
    if (block != nullptr) {
      add(trouble(lib, *block, false), trouble(lib, *block, true), handles[int(i)]);
    }
  }
  for (const Reason &r : reasons) {
    const bool one = r.objects.size() == 1;
    out.append(string(one ? "Object " : "Objects ") + listed(r.objects) + (one ? r.one : r.many));
  }
  for (const dcc::UnshownError &e : dcc::generated_unshown_errors(lib)) {
    const bool one = e.outputs.size() == 1;
    out.append(string("Graph ") + e.error.describe() + ". No object shows the " + (one ? "output " : "outputs ") +
               listed(e.outputs) + (one ? ", which has" : ", which have") + " no value because of this.");
  }
  return out;
}

StringResult updateGenerated(Context &ctx)
{
  GeneratedRuns runs;
  Status s = mayRun(ctx, "forgedcc::updateGenerated");
  if (s.ok()) {
    s = bringGeneratedUpToDate(ctx, &runs);
  }
  if (!s.ok()) {
    return answer(std::move(s));
  }
  const Library &lib = *ctx.library();
  JsonWriter out;
  out.beginArray();
  for (const dcc::GeneratedRun &run : runs) {
    const PropValue at = detail::pointerTo(lib, lib.find(run.block));
    const string error = run.state == dcc::GeneratedState::Failed ? run.error.describe() : string();
    out.beginObject();
    out.key("block").string(formatRef(ctx.runtime(), *at.tryPointer()).c_str());
    out.key("name").string(view(run.name));
    out.key("state").string(dcc::generated_state_name(run.state));
    out.key("error").string(view(error));
    out.key("changed").boolean(run.changed);
    out.key("wires").number(double(run.wires));
    out.key("bodyCopies").number(double(run.body_copies));
    out.key("kindsWithRooms").number(double(run.kinds_with_rooms));
    out.key("opRuns").number(double(run.op_runs));
    out.key("cacheHits").number(double(run.cache_hits));
    out.key("translateMs").number(run.translate_ms);
    out.key("runMs").number(run.run_ms);
    out.key("meshMs").number(run.mesh_ms);
    out.endObject();
  }
  out.endArray();
  return answer(Status(), &out);
}

StringResult generatedProblems(Context &ctx)
{
  Status s = mayRun(ctx, "forgedcc::generatedProblems");
  if (s.ok()) {
    s = bringGeneratedUpToDate(ctx);
  }
  if (s.ok() && ctx.scene()) {
    s = evaluateScene(ctx);
  }
  if (!s.ok()) {
    return answer(std::move(s));
  }
  JsonWriter out;
  out.beginArray();
  if (ctx.scene()) {
    for (const string &w : generatedWarnings(ctx)) {
      out.string(view(w));
    }
  }
  out.endArray();
  return answer(Status(), &out);
}

StringResult generatedHitKey(Context &ctx, const string &block, int32_t instance, int32_t element)
{
  const char *what = "forgedcc::generatedHitKey";
  if (Status s = script::hostGate(ctx, what, script::HostGate::Read); !s.ok()) {
    return answer(std::move(s));
  }
  BlockHandle data;
  const Result<const dcc::Generated *> generated = blockAt(ctx, what, block, &data);
  if (!generated.ok()) {
    return answer(generated.status());
  }
  PickHit hit;
  hit.domain = ElementDomain::Face;
  hit.instance = instance;
  hit.element = element;
  const StableRef face = dcc::generated_hit_ref(*ctx.library(), data, (*generated)->version(), hit);
  StringResult r;
  if (!face.isNull()) {
    r.value = face.key[int(face.key.size()) - 1].text;
  }
  return r;
}

StringResult generatedCopies(Context &ctx, const string &block)
{
  const char *what = "forgedcc::generatedCopies";
  if (Status s = script::hostGate(ctx, what, script::HostGate::Read); !s.ok()) {
    return answer(std::move(s));
  }
  BlockHandle data;
  const Result<const dcc::Generated *> generated = blockAt(ctx, what, block, &data);
  if (!generated.ok()) {
    return answer(generated.status());
  }
  const auto &shown = (*generated)->shown;
  const bool any = shown && shown->mesh;
  JsonWriter out;
  out.beginObject();
  out.key("bodyCopies").number(any ? double(shown->mesh->copies.size()) : 0.0);
  out.key("kindsWithRooms").number(any ? double(shown->mesh->kinds_with_rooms) : 0.0);
  out.endObject();
  return answer(Status(), &out);
}

Status listGeneratedBodies(Context &ctx, bool on)
{
  CDCC_TRY(mayRun(ctx, "forgedcc::listGeneratedBodies"));
  dcc::Generators *generators = ctx.runtime().ext<DocumentGenerators>().generators;
  if (generators == nullptr) {
    return Status::error(StatusCode::FailedPrecondition, "The document has no generators: it isn't one of forgedcc's.");
  }
  generators->set_list_bodies(on);
  return Status();
}

void addGeneratedBindings(litestl::binding::BindingManager *mgr)
{
  BIND_FUNCTION(mgr, "forgedcc::updateGenerated", forgedcc::updateGenerated, MARGS("ctx"));
  BIND_FUNCTION(mgr, "forgedcc::generatedProblems", forgedcc::generatedProblems, MARGS("ctx"));
  BIND_FUNCTION(mgr, "forgedcc::generatedHitKey", forgedcc::generatedHitKey, MARGS("ctx", "block", "instance", "element"));
  BIND_FUNCTION(mgr, "forgedcc::generatedCopies", forgedcc::generatedCopies, MARGS("ctx", "block"));
  BIND_FUNCTION(mgr, "forgedcc::listGeneratedBodies", forgedcc::listGeneratedBodies, MARGS("ctx", "on"));
}

} // namespace forgedcc
