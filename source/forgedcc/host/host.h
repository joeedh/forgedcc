#pragma once

/** \file
 * forgedcc's document (S3, docs/plans/2026-12-01-s3-one-native-image.md): what coredcc's
 * ScriptDocument is (bind/document.h), plus UberTopo's complex blocks. Scripts make one with
 * `forgedcc::newDocument` and reach it through `forgedcc::context`.
 */

#include "coredcc/api/context.h"
#include "coredcc/base/status.h"

#include "litestl/binding/binding.h"
#include "litestl/util/string.h"

namespace litestl::binding {
struct BindingManager;
}

namespace forgedcc {

class HostParts;

/**
 * One document, owning in destruction order everything it needs:
 * - a Runtime with coredcc's scene types and commands, graph commands, drivers and built-in
 *   tools, and UberTopo's `ubertopo.Complex` block type with its datapath and command;
 * - a Library, a LinearHistory, a CommandExecutor and a ToolManager;
 * - a Context whose root is the runtime owner `document`, of the struct `forgedcc.Document`,
 *   with the members `scene`, `complexes` (the complex blocks, by name), `commandDefaults`,
 *   `toolSettings`, `evaluated` and `driverGraphs`.
 */
class Host {
public:
  Host();
  ~Host();
  Host(const Host &) = delete;
  Host &operator=(const Host &) = delete;

  coredcc::Context &context();

  static const litestl::binding::types::Struct<Host> *defineBindings();

private:
  HostParts *parts_;
};

/** A new document. Scripts own it. */
Host *newDocument();
/** The document's Context. It lives as long as the document. */
coredcc::Context *context(Host &h);
/**
 * Adds a complex block named @p name: an axis-aligned cube of edge @p size with a corner at
 * the origin, its regions built, and the face column `weight` (0) that the datapath exposes.
 * The block is a root, so the collector keeps it. Spike code: primitives are UberTopo's.
 */
coredcc::Status addBox(Host &h, const litestl::util::string &name, double size);

/** coredcc's bindings and forgedcc's, built on first use. */
litestl::binding::BindingManager *manager();

} // namespace forgedcc
