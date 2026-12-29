#pragma once

/** \file
 * Generated objects in forgedcc's document (docs/plans/2026-12-25-generated-output.md): the blocks `ubertopo.Generated`,
 * which show what a procedural graph makes.
 *
 * coredcc has no place where such a graph could run by itself. So each document has a ubertopo::dcc::Generators, and
 * whatever evaluates the scene in forgedcc brings the blocks up to date first. That happens once at the start of a call
 * (a render, a sheet, a list of objects), and never inside a function that a render or an evaluation calls.
 */

#include "ubertopo/dcc/proc/generators.h"

#include "coredcc/api/context.h"
#include "coredcc/base/runtime.h"
#include "coredcc/base/status.h"
#include "coredcc/bind/facades.h"

#include "litestl/util/string.h"
#include "litestl/util/vector.h"

namespace litestl::binding {
struct BindingManager;
}

namespace forgedcc {

/** Finds a document's Generators from its Context. The host sets it, and it goes before the Library. */
struct DocumentGenerators {
  static constexpr const char *kExtName = "forgedcc.DocumentGenerators";
  explicit DocumentGenerators(coredcc::Runtime *) {}
  ubertopo::dcc::Generators *generators = nullptr;
};

using GeneratedRuns = ubertopo::proc::Vector<ubertopo::dcc::GeneratedRun>;

/** Runs the graphs of all blocks that aren't up to date, for forgedcc's own functions: it asks no hostGate. @p runs, when
 * given, gets what ran. An unchanged document costs a few lookups for each block. */
coredcc::Status bringGeneratedUpToDate(coredcc::Context &ctx, GeneratedRuns *runs = nullptr);

/**
 * One sentence for each reason why an object of the evaluated scene isn't drawn because of its generated block: no graph, an
 * error in what the block shows, and a graph that hasn't run. Each names up to 3 of the objects. They come from the blocks'
 * states and errors, so they are the same whatever ran just now. Hidden objects aren't named. It evaluates nothing, so call it
 * after evaluateScene.
 *
 * Then one sentence for each error in outputs of the document's graphs that no block shows (generated_unshown_errors()). No
 * object is missing because of those, and nobody would hear of them otherwise.
 */
litestl::util::Vector<litestl::util::string> generatedWarnings(coredcc::Context &ctx);

/** Whether @p data is a generated block. */
bool isGenerated(const coredcc::Library &lib, coredcc::BlockHandle data);

/**
 * For scripts, `forgedcc::updateGenerated`: brings every generated block up to date, and gives what ran as a JSON list.
 * An item has `block` (pointer text), `name`, `state`, `error` (empty without one), `changed`, `wires`, `bodyCopies`,
 * `kindsWithRooms`, `opRuns`, `cacheHits`, `translateMs`, `runMs` and `meshMs`. ubertopo::dcc::GeneratedRun says what
 * each means. Refused from a model slot (hostGate, Read, as a render is), while a render runs, and while coredcc evaluates.
 */
coredcc::script::StringResult updateGenerated(coredcc::Context &ctx);

/** For the headless mode, `forgedcc::generatedProblems`: updates, evaluates the scene, and gives generatedWarnings() as a
 * JSON list of texts. Refused as updateGenerated is. */
coredcc::script::StringResult generatedProblems(coredcc::Context &ctx);

/**
 * For `pickKey` (ts/pick.ts), `forgedcc::generatedHitKey`: the key `PLACEMENT/FACE` of the face that a pick hit on an
 * object whose data is the generated block @p block, a pointer's text. @p instance and @p element are the pick's. A hit on
 * a body that is drawn as a copy has the key that the face has in the mesh.
 *
 * - They number the faces of what the block shows now, so nothing may run between the pick and this call.
 * - Empty for a hit on a wire, or on anything else that isn't a face, and for a face whose key others have.
 */
coredcc::script::StringResult generatedHitKey(coredcc::Context &ctx, const litestl::util::string &block, int32_t instance,
                                              int32_t element);

/** For the summary of the headless mode, `forgedcc::generatedCopies`: `bodyCopies` and `kindsWithRooms` (as
 * updateGenerated gives them) of what the block @p block shows now, as a JSON object. It runs no graph. */
coredcc::script::StringResult generatedCopies(coredcc::Context &ctx, const litestl::util::string &block);

/**
 * For tests and measurements, `forgedcc::listGeneratedBodies`: whether repeated detailed bodies of this document's
 * generated blocks are drawn as copies of one mesh (Generators::set_list_bodies), as they are in every document that
 * nobody called this for. The next update brings all blocks over.
 * Both ways show the same, so a user has no reason to switch it.
 */
coredcc::Status listGeneratedBodies(coredcc::Context &ctx, bool on);

/** Binds the five. */
void addGeneratedBindings(litestl::binding::BindingManager *mgr);

} // namespace forgedcc
