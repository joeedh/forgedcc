#pragma once

/** \file
 * What a plugin of the spike includes: how it replaces a command that an earlier load of it registered. coredcc has no
 * such call yet, so the definition in the registry is overwritten in place, which its records' pointers survive.
 */

#include "coredcc/base/kit.h"
#include "coredcc/command/command.h"
#include "coredcc/command/last_used.h"

#include <string>

namespace forgedcc::spike {

/** Counts the undo calls that ran the code of this image. */
inline int undos = 0;

/** Registers Impl as command @p def, or puts it in the place of the one there is. @p load numbers the loads. */
template <class Impl> coredcc::Status putCommand(coredcc::Runtime &rt, int load, coredcc::CommandDef def)
{
  using namespace coredcc;
  const std::string impl = std::string(def.name().c_str()) + "#impl@" + std::to_string(load);
  CDCC_TRY((registerImpl<Command, Impl>(rt, impl)));
  def.impl(impl, [impl](Runtime &r) { return own<Command>(r, impl, litestl::alloc::New<Impl>("plugin command")); });
  CommandRegistry &reg = rt.ext<CommandRegistry>();
  if (const CommandDef *old = reg.find(def.id())) {
    /* The store of last-used inputs has bags of the old definition's shape: out as text, and in again by name. */
    LastUsedStore &store = rt.ext<LastUsedStore>();
    const std::string used = store.serialize();
    store.clear();
    const_cast<CommandDef &>(*old) = std::move(def);
    return store.load(used);
  }
  return reg.add(std::move(def)).status();
}

} // namespace forgedcc::spike

#define FORGEDCC_PLUGIN(fn)                                                                                          \
  extern "C" __declspec(dllexport) void forgedcc_plugin(coredcc::Runtime *rt, int load, coredcc::Status *out)        \
  {                                                                                                                  \
    *out = fn(*rt, load);                                                                                            \
  }                                                                                                                  \
  extern "C" __declspec(dllexport) int forgedcc_plugin_undos()                                                       \
  {                                                                                                                  \
    return forgedcc::spike::undos;                                                                                   \
  }
