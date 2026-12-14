/* What the compiler's parts share: messages, socket types in Slang, casts and value reads. */
#include "forgedcc/render/network/internal.h"

#include "coredcc/graph/node_type.h"
#include "coredcc/graph/socket_type.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace forgedcc::render::network::detail {

using coredcc::GraphValue;
using coredcc::StatusCode;

string format(const char *fmt, ...)
{
  char text[2048];
  va_list args;
  va_start(args, fmt);
  vsnprintf(text, sizeof(text), fmt, args);
  va_end(args);
  return string(text);
}

Status refused(const string &text)
{
  return Status::error(StatusCode::Unsupported, text);
}

Repr reprOf(const SocketType *t)
{
  if (t == nullptr) {
    return Repr::None;
  }
  switch (t->valueType) {
  case GraphValue::Type::Bool:
  case GraphValue::Type::Int:
  case GraphValue::Type::Float:
    return Repr::Float;
  case GraphValue::Type::Vec3:
    return Repr::Float3;
  case GraphValue::Type::Payload:
    return strcmp(t->name.c_str(), renderkit::kClosureType) == 0 ? Repr::Closure : Repr::None;
  default:
    return Repr::None;
  }
}

static bool isColor(const SocketType *t)
{
  return t->valueType == GraphValue::Type::Vec3 && t->subtype == coredcc::PropSubtype::Color;
}

string describe(const FlatNode &n)
{
  const char *name = n.type ? n.type->uiName.c_str() : n.typeName.c_str();
  return format("node %s (%s)", n.at.toString().c_str(), name);
}

Result<string> cast(const string &e, const SocketType *from, const SocketType *to)
{
  if (from == to) {
    return e;
  }
  const Repr rf = reprOf(from), rt = reprOf(to);
  if (rf == Repr::None || rt == Repr::None || rf == Repr::Closure || rt == Repr::Closure) {
    return refused(format("there's no conversion from %s to %s in a shader", from ? from->name.c_str() : "?",
                          to ? to->name.c_str() : "?"));
  }
  const char *number = rf == Repr::Float3 ? (isColor(from) ? "castLuminance" : "castMean") : "";
  switch (to->valueType) {
  case GraphValue::Type::Bool:
    return format(rf == Repr::Float ? "castBool(%s)" : "castBool3(%s)", e.c_str());
  case GraphValue::Type::Int:
    return rf == Repr::Float ? format("trunc(%s)", e.c_str()) : format("trunc(%s(%s))", number, e.c_str());
  case GraphValue::Type::Float:
    return rf == Repr::Float ? e : format("%s(%s)", number, e.c_str());
  default:
    return rf == Repr::Float ? format("float3(%s)", e.c_str()) : e;
  }
}

string readValues(int offset, int count)
{
  const char *swizzle = "xyzw";
  return format("materialValues[b + %d].%.*s", offset / 4, count, swizzle + offset % 4);
}

int paramIndex(const FlatNode &n, const char *name)
{
  for (int i = 0; i < int(n.params.size()); i++) {
    if (strcmp(n.params[i].name.c_str(), name) == 0) {
      return i;
    }
  }
  return -1;
}

} // namespace forgedcc::render::network::detail
