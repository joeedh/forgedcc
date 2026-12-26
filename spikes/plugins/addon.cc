/* forgedcc.node for the spike: napi/addon.cc and three functions that load, unload and ask plugins. */
#include "coredcc/base/kit.h"
#include "coredcc/base/runtime.h"
#include "coredcc/bind/napi/addon.h"
#include "coredcc/command/executor.h"
#include "coredcc/lib/library.h"
#include "forgedcc/host/host.h"

#include "litestl/binding/manager.h"
#include "litestl/util/alloc.h"

#include <string>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace forgedcc {
namespace {
std::vector<HMODULE> loaded;
}

/** Loads the plugin at @p path and lets it register under the kit `spike`. Loads are numbered from 0. */
coredcc::Status spikeLoad(Host &h, const litestl::util::string &path)
{
  using namespace coredcc;
  const HMODULE m = LoadLibraryExA(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
  if (!m) {
    return Status::error(StatusCode::FailedPrecondition, ("LoadLibrary: error " + std::to_string(GetLastError())).c_str());
  }
  const int load = int(loaded.size());
  loaded.push_back(m);
  const auto fn = reinterpret_cast<void (*)(Runtime *, int, Status *)>(GetProcAddress(m, "forgedcc_plugin"));
  Runtime &rt = h.context().runtime();
  if (!rt.kits().find("spike")) {
    KitDef def("spike");
    def.version(1).uiName("Spike").dependency("ubertopo", 1).registerFn([](Runtime &) { return Status(); });
    CDCC_TRY(rt.kits().add(std::move(def)).status());
  }
  Status st;
  KitScope scope(rt, rt.kits().find("spike"));
  fn(&rt, load, &st);
  return st;
}

/** Takes the image of load @p i out of the process. */
bool spikeUnload(int i)
{
  return FreeLibrary(loaded[size_t(i)]) != 0;
}

/** How many undo calls ran the code of load @p i. */
int spikeUndos(int i)
{
  return reinterpret_cast<int (*)()>(GetProcAddress(loaded[size_t(i)], "forgedcc_plugin_undos"))();
}

/** Drops every undo record. */
void spikeClearHistory(Host &h)
{
  h.context().executor()->history()->clear();
}

} // namespace forgedcc

namespace {

napi_value init(napi_env env, napi_value exports)
{
  litestl::binding::BindingManager *mgr = forgedcc::manager();
  {
    litestl::alloc::PermanentGuard guard;
    BIND_FUNCTION(mgr, "forgedcc::spikeLoad", forgedcc::spikeLoad, MARGS("h", "path"));
    BIND_FUNCTION(mgr, "forgedcc::spikeUnload", forgedcc::spikeUnload, MARGS("i"));
    BIND_FUNCTION(mgr, "forgedcc::spikeUndos", forgedcc::spikeUndos, MARGS("i"));
    BIND_FUNCTION(mgr, "forgedcc::spikeClearHistory", forgedcc::spikeClearHistory, MARGS("h"));
  }
  return coredcc::script::napi::install(env, exports, mgr);
}

} // namespace

NAPI_MODULE(forgedcc, init)
