/* forgedcc.node: coredcc's bindings and forgedcc's in one image with UberTopo
 * (docs/plans/2026-12-01-s3-one-native-image.md). */
#include "coredcc/bind/napi/addon.h"
#include "forgedcc/host/host.h"

namespace {

napi_value init(napi_env env, napi_value exports)
{
  return coredcc::script::napi::install(env, exports, forgedcc::manager());
}

} // namespace

NAPI_MODULE(forgedcc, init)
