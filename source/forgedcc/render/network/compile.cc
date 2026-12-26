/* The shading network compiler (C4 §5): the entry point, which picks the output to draw, flattens the network
 * (coredcc graph/flat.h) and checks the view. layout.cc lays out the values, emit.cc writes the code, and
 * common.cc holds what they share. */
#include "forgedcc/render/network/internal.h"

#include "coredcc/graph/def.h"

#include <cstring>

namespace forgedcc::render::network {

using coredcc::NodeId;
using namespace detail;

namespace {

/* The network's output to draw: the active one; with none or several, the first added among them (§5). Node ids
 * are random, so node order (the order nodes were added in) is the rule, not the lowest id. */
Result<NodeId> activeOutput(const coredcc::GraphDef &def, Vector<string> *notes)
{
  NodeId firstActive, first;
  int active = 0, outputs = 0;
  def.forEachNode([&](const coredcc::GraphNode &n) {
    if (strcmp(n.typeName().c_str(), renderkit::kShaderOutputNode) != 0) {
      return;
    }
    outputs++;
    first = first.isNull() ? n.id() : first;
    const coredcc::NodeValue *p = n.param("isActive");
    if (p != nullptr && p->value.asBool()) {
      active++;
      firstActive = firstActive.isNull() ? n.id() : firstActive;
    }
  });
  if (outputs == 0) {
    return refused(string("its network has no Material Output node"));
  }
  if (active == 1 || (active == 0 && outputs == 1)) {
    return active == 1 ? firstActive : first;
  }
  const NodeId chosen = active > 1 ? firstActive : first;
  notes->append(format(active > 1 ? "%d of its network's outputs are active; drew node %lld, the first added."
                                  : "none of its network's %d outputs is active; drew node %lld, the first added.",
                       active > 1 ? active : outputs, (long long)chosen.value));
  return chosen;
}

/* The whole compile of @p view: its checks, values and text. */
Status compileView(const FlatGraph &view, CompiledNetwork *out)
{
  if (view.errors.size() > 0) {
    return refused(format("its network can't be evaluated: %s", view.errors[0].status.message()));
  }
  for (const FlatNode &n : view.nodes) {
    if (n.unknownType) {
      return refused(format("%s is of a type that isn't loaded", describe(n).c_str()));
    }
    if (n.otherKind) {
      return refused(format("%s isn't a shader node", describe(n).c_str()));
    }
  }
  Layout layout;
  CDCC_TRY(layOut(view, &layout, out));
  Result<string> body = emitBody(view, layout, out->images);
  CDCC_TRY(body.status());
  string uvs;
  for (int i = 0; i < int(out->uvSets.size()); i++) {
    uvs += format("static float2 uv%d;\n", i);
  }
  out->source = format("// A shading network, compiled by forgedcc's compiler %d (render/network/compile.cc).\n"
                       "import %s;\n\n",
                       kCompilerVersion, viewHasRelief(view) ? "relief" : "nodes") +
                uvs +
                "Lit litAt(FragmentIn i, Shading shading)\n"
                "{\n"
                "    uint b = objects[i.slot].id.y;\n" +
                *body + "}\n";
  out->scatters = viewScatters(view);
  return Status();
}

} // namespace

NetworkUpdate updateNetwork(const coredcc::GraphDef &def, KeptNetwork *kept)
{
  if (kept->hasView && kept->view.current(def)) {
    return NetworkUpdate::Kept;
  }
  Vector<string> rootNotes;
  Result<NodeId> root = activeOutput(def, &rootNotes);
  if (!root.ok()) {
    kept->hasView = false;
    kept->error = root.status();
    kept->compiled = CompiledNetwork();
    return NetworkUpdate::Compiled;
  }
  const NodeId roots[] = {*root};
  Result<FlatGraph> view = coredcc::flattenGraph(def, roots);
  if (!view.ok()) {
    kept->hasView = false;
    kept->error = view.status();
    kept->compiled = CompiledNetwork();
    return NetworkUpdate::Compiled;
  }
  CompiledNetwork out;
  out.notes = rootNotes;
  const coredcc::Hash128 hash = view->structureHash();
  /* The same structure is the same program (flat.h): only the values, and the notes they give, are made again.
   * A structure that failed is compiled again, which refuses it again. */
  /* Whether it scatters is in the text too (a Subsurface of 0 is a literal), so a change of it compiles again. */
  if (kept->hasView && kept->error.ok() && hash == kept->hash && viewScatters(*view) == kept->compiled.scatters) {
    Layout layout;
    if (layOut(*view, &layout, &out).ok()) {
      out.source = std::move(kept->compiled.source);
      out.scatters = kept->compiled.scatters;
      kept->compiled = std::move(out);
      kept->view = std::move(*view);
      return NetworkUpdate::Refilled;
    }
    out = CompiledNetwork();
    out.notes = rootNotes;
  }
  kept->error = compileView(*view, &out);
  kept->compiled = kept->error.ok() ? std::move(out) : CompiledNetwork();
  kept->hasView = true;
  kept->hash = hash;
  kept->view = std::move(*view);
  return NetworkUpdate::Compiled;
}

Result<CompiledNetwork> compileNetwork(const coredcc::GraphDef &def)
{
  KeptNetwork kept;
  updateNetwork(def, &kept);
  CDCC_TRY(kept.error);
  return std::move(kept.compiled);
}

} // namespace forgedcc::render::network
