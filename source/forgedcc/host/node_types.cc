#include "forgedcc/host/node_types.h"

#include "ubertopo/dcc/proc/kind.h"
#include "ubertopo/dcc/proc/kit.h"

#include "coredcc/base/json_writer.h"
#include "coredcc/bind/foreign_command.h"
#include "coredcc/bind/meta.h"
#include "coredcc/graph/def.h"
#include "coredcc/graph/node_type.h"
#include "coredcc/graph/provider.h"
#include "coredcc/lib/library.h"

#include "litestl/binding/manager.h"
#include "litestl/util/map.h"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace forgedcc {

using namespace coredcc;
namespace dcc = ubertopo::dcc;
using litestl::util::string;
using script::StringResult;

namespace {

/* How many graphs missingNodeTypes names for a type. */
constexpr size_t kGraphNames = 10;

StringResult answer(Status status, string value = string())
{
  StringResult r;
  r.status = std::move(status);
  r.value = std::move(value);
  return r;
}

std::string_view view(const string &s)
{
  return std::string_view(s.c_str(), s.size());
}

/* The op that the node type was made from, or null for a type that isn't procedural. */
const ubertopo::proc::OpDef *opOf(const Runtime &rt, const NodeType &type)
{
  const std::string_view name = view(type.name), prefix = dcc::kProcPrefix;
  const dcc::ProcOps *ops = dcc::kit_ops(rt);
  if (ops == nullptr || !name.starts_with(prefix)) {
    return nullptr;
  }
  return ops->table.op(ops->table.find_op(name.substr(prefix.size())));
}

bool isOptional(const ubertopo::proc::OpDef *op, const string &input)
{
  if (op != nullptr) {
    for (const ubertopo::proc::InputDef &in : op->inputs) {
      if (in.name == input) {
        return in.optional;
      }
    }
  }
  return false;
}

} // namespace

StringResult nodeTypeInfo(Context &ctx, const string &name)
{
  if (Status s = script::hostGate(ctx, "forgedcc::nodeTypeInfo", script::HostGate::Read); !s.ok()) {
    return answer(std::move(s));
  }
  const Runtime &rt = ctx.runtime();
  const NodeTypeRegistry &types = ctx.runtime().ext<NodeTypeRegistry>();
  const NodeType *type = types.find(view(name));
  if (type == nullptr) {
    return answer(types.unknown(view(name)));
  }
  const ubertopo::proc::OpDef *op = opOf(rt, *type);
  JsonWriter out;
  out.beginObject();
  out.key("type").string(view(type->name));
  out.key("inputs").beginArray();
  for (int i = 0; i < int(type->inputs.size()); i++) {
    const NodeInputDef &in = type->inputs[i];
    out.beginObject();
    out.key("type").string(view(in.type->name));
    if (isOptional(op, in.name)) {
      out.key("optional").boolean(true);
    }
    if (const PropertyDef *literal = type->literal(i)) {
      writePropertyMeta(out, rt, *literal);
    }
    else {
      out.key("name").string(view(in.name));
      out.key("uiName").string(view(in.uiName));
    }
    out.endObject();
  }
  out.endArray().key("outputs").beginArray();
  for (const NodeOutputDef &o : type->outputs) {
    out.beginObject();
    out.key("type").string(view(o.type->name));
    out.key("name").string(view(o.name));
    out.key("uiName").string(view(o.uiName));
    out.endObject();
  }
  out.endArray().key("params").beginArray();
  for (const NodeParamDef &p : type->params) {
    out.beginObject();
    out.key("kind").string(propKindName(p.def.kind()));
    writePropertyMeta(out, rt, p.def);
    out.endObject();
  }
  out.endArray().endObject();
  return answer(Status(), string(out.take().c_str()));
}

StringResult missingNodeTypes(Context &ctx)
{
  if (Status s = script::hostGate(ctx, "forgedcc::missingNodeTypes", script::HostGate::Read); !s.ok()) {
    return answer(std::move(s));
  }
  struct Missing {
    string type;
    int64_t nodes = 0;
    std::vector<string> graphs;
    BlockHandle last;
  };
  std::vector<Missing> found;
  litestl::util::Map<string, int> places;
  const Library &lib = *ctx.library();
  lib.forEachOfType(TypeId::of(kGraphDefType), [&](BlockHandle h) {
    const GraphDef *def = graphDefOf(lib, h);
    if (def == nullptr) {
      return;
    }
    def->forEachNode([&](const GraphNode &node) {
      if (node.type() != nullptr) {
        return;
      }
      const int *known = places.lookup_ptr(node.typeName());
      const int at = known != nullptr ? *known : int(found.size());
      if (known == nullptr) {
        places.insert(node.typeName(), at);
        found.push_back({node.typeName(), 0, {}, BlockHandle()});
      }
      Missing &m = found[size_t(at)];
      m.nodes++;
      if (!(m.last == h) && m.graphs.size() < kGraphNames) {
        m.graphs.push_back(string(lib.get(h)->name()));
      }
      m.last = h;
    });
  });
  JsonWriter out;
  out.beginArray();
  for (const Missing &m : found) {
    out.beginObject();
    out.key("type").string(view(m.type));
    out.key("nodes").integer(m.nodes);
    out.key("graphs").beginArray();
    for (const string &graph : m.graphs) {
      out.string(view(graph));
    }
    out.endArray().endObject();
  }
  out.endArray();
  return answer(Status(), string(out.take().c_str()));
}

StringResult nodeTypesStamp(Context &ctx)
{
  if (Status s = script::hostGate(ctx, "forgedcc::nodeTypesStamp", script::HostGate::Read); !s.ok()) {
    return answer(std::move(s));
  }
  return answer(Status(), string(std::to_string(ctx.runtime().ext<NodeTypeRegistry>().stamp()).c_str()));
}

void addNodeTypeBindings(litestl::binding::BindingManager *mgr)
{
  BIND_FUNCTION(mgr, "forgedcc::nodeTypeInfo", forgedcc::nodeTypeInfo, MARGS("ctx", "type"));
  BIND_FUNCTION(mgr, "forgedcc::missingNodeTypes", forgedcc::missingNodeTypes, MARGS("ctx"));
  BIND_FUNCTION(mgr, "forgedcc::nodeTypesStamp", forgedcc::nodeTypesStamp, MARGS("ctx"));
}

} // namespace forgedcc
