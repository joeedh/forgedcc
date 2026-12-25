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
#include "litestl/util/vector.h"

namespace litestl::binding {
struct BindingManager;
}

namespace forgedcc {

class HostParts;
struct RenderState;

/**
 * One document, owning in destruction order everything it needs:
 * - a Runtime with coredcc's scene types and commands, graph commands, drivers and built-in
 *   tools, UberTopo's `ubertopo.Complex` block type with its datapath and command, and its procedural
 *   graphs with the block `ubertopo.Generated`;
 * - a Library, a LinearHistory, a CommandExecutor and a ToolManager;
 * - a Context whose root is the runtime owner `document`, of the struct `forgedcc.Document`,
 *   with the members `scene`, `complexes` (the complex blocks, by name), `graphs` (procedural graphs),
 *   `generated` (the blocks that show what such a graph makes), `commandDefaults`,
 *   `toolSettings`, `evaluated` and `driverGraphs`;
 * - unless made empty, a scene named "Scene", the Context's (C2), made outside the history;
 * - Generators, which run those graphs before forgedcc evaluates the scene (host/generated.h);
 * - with the GPU, its render state: the extractor's ids and meshes, and the renderer's cache.
 */
class Host {
public:
  /** With @p withScene false, the library is empty and the Context has no scene: for loading a file into. */
  explicit Host(bool withScene = true);
  ~Host();
  Host(const Host &) = delete;
  Host &operator=(const Host &) = delete;

  coredcc::Context &context();
  /** What forgedcc::render keeps for this document (host/render_api.h); null until the first render. */
  struct RenderState *&renderState();

  static const litestl::binding::types::Struct<Host> *defineBindings();

private:
  HostParts *parts_;
};

/** A new document. Scripts own it. */
Host *newDocument();
/** A new document with no blocks and no scene, to load a file into (coredcc's loadLibrary needs an empty
 * library); then useFirstScene. Scripts own it. */
Host *newEmptyDocument();
/** Makes the first scene in the document's library its Context's: after loading a file into newEmptyDocument.
 * Refused from a model slot (hostGate, Write). */
coredcc::Status useFirstScene(Host &h);
/** The document's Context. It lives as long as the document. */
coredcc::Context *context(Host &h);
/**
 * Adds a complex block named @p name: an axis-aligned cube of edge @p size with a corner at
 * the origin, its regions built, and the face column `weight` (0) that the datapath exposes.
 * It runs `ubertopo.complex.make` with the ids this facade always derived, so the block is FakeUser (the collector
 * keeps it) and its object, of the same name, is in the document's scene; one undoable step, or a sub-command when
 * called from a command's exec. Refused from a model slot (coredcc's hostGate, Write). Spike code: primitives are
 * UberTopo's.
 */
coredcc::Status addBox(Host &h, const litestl::util::string &name, double size);
/**
 * The same, with the complex's frame origin at (@p x, @p y, @p z): the positions stay tile-local, and the object
 * is placed at the origin, so the box's corner is there in the world.
 */
coredcc::Status addBoxAt(Host &h, const litestl::util::string &name, double size, double x, double y, double z);
/**
 * The same for any solid: vertex i at (@p xyz[3i], [3i+1], [3i+2]), tile-local, and @p loops of vertex indices,
 * one face each, counter-clockwise from outside, each @p sizes[f] long. The complex's frame origin is at (@p x,
 * @p y, @p z). Its ids derive from @p name, so two solids of one name and shape have the same ids. For tests,
 * scripts and spikes, like addBox: a face that UberTopo's Builder refuses makes it fail.
 */
coredcc::Status addSolid(Host &h, const litestl::util::string &name, const litestl::util::Vector<double> &xyz,
                         const litestl::util::Vector<uint32_t> &loops, const litestl::util::Vector<uint32_t> &sizes,
                         double x, double y, double z);

/** coredcc's bindings and forgedcc's, built on first use. */
litestl::binding::BindingManager *manager();

} // namespace forgedcc
