/* Shading networks' data (C4, docs/plans/2026-12-13-c4-shading-networks.md §2): the kind and the closure. */
#include "renderkit/renderkit.h"

#include "kit_parts.h"

#include "coredcc/graph/commands.h"
#include "coredcc/graph/kind.h"
#include "coredcc/graph/socket_type.h"

namespace renderkit::detail {

using namespace coredcc;

Status registerNetwork(Runtime &rt)
{
  /* coredcc's graph block and commands, in a scope of coredcc's own; a host may have registered them already. */
  CDCC_TRY(registerGraphCommands(rt));
  CDCC_TRY(rt.ext<GraphKindRegistry>().add(kShaderKind));
  return rt.ext<SocketTypeRegistry>().addPayloadType<Closure>().status();
}

} // namespace renderkit::detail
