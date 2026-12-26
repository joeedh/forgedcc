#pragma once

/** \file
 * The cut view in a render (RenderSettings::cut; docs/plans/2026-12-19-cut-view.md, stage 2): the document's world is cut
 * for one frame, drawn, and put back. render/cut/ has the geometry. Not for scripts.
 */

#include "forgedcc/host/render_api.h"
#include "forgedcc/render/cut/cut.h"
#include "forgedcc/render/renderer.h"

#include <functional>

namespace forgedcc {

/**
 * In the ids of a frame: a cut face is a second object, with its object's id and this bit, since each object drawn needs
 * an id of its own. The extractor counts ids up from 1, so they never get here.
 */
constexpr uint32_t kCutFaceBit = uint32_t(1) << 31;
/** With kCutFaceBit: the overlaps whose first object has the id. */
constexpr uint32_t kCutOverlapBit = uint32_t(1) << 30;

/** The plane of @p s, or what is wrong with it: the message names the field and says what to give. */
coredcc::Result<render::cut::CutPlane> cutPlane(const RenderCutSettings &s);
/** Checks every field of @p s, also while it is off. */
coredcc::Status checkCut(const RenderCutSettings &s);

/** The name of an object for a warning, by its place in the world's objects. */
using CutNames = std::function<litestl::util::string(int)>;
/**
 * The warnings about a cut: at most one for each thing that can be wrong, naming up to 3 objects. @p bounds holds the
 * scene before the cut, and @p marked says that back faces are marked already.
 */
litestl::util::Vector<litestl::util::string> cutWarnings(const render::cut::CutResult &cut,
                                                         const render::cut::CutPlane &plane,
                                                         const render::Bounds3d &bounds, bool marked,
                                                         const CutNames &name);

/**
 * A document's cut: the geometry kept from the last call, so that the same cut again makes and uploads nothing, and what
 * apply() changed in the world.
 */
class SceneCut {
public:
  /** Cuts @p w as @p s says: other meshes, and the cut faces as objects of their own. On an error @p w is unchanged. */
  coredcc::Status apply(const RenderCutSettings &s, render::RenderWorld *w);
  /** Puts @p w back as it was before apply(). Needed before the extractor runs again, and before the next apply(). */
  void restore(render::RenderWorld *w);

  /** The last cut. Its places are those of the world's objects. */
  render::cut::CutResult result;
  render::cut::CutPlane plane;
  /** The placements that the last cut made for copies, for after restore(): a frame names the copies it shows by them. */
  const litestl::util::Vector<render::RenderPlacements> &lists() const
  {
    return kept_.copies.lists;
  }

private:
  /* An object as it was. */
  struct Changed {
    int object = 0;
    render::RenderObject before;
  };
  /* A kept mesh that is in the world now, and its place there: once, however many objects are drawn with it. */
  struct Lent {
    int kept = 0, world = 0;
  };
  render::cut::WorldCut kept_;
  litestl::util::Vector<Changed> changed_;
  litestl::util::Vector<Lent> lent_;
  /* How many of each the world has itself. */
  int objects_ = 0, meshes_ = 0, placements_ = 0, partMaterials_ = 0;
  bool applied_ = false;
};

/**
 * Takes the cut's bits off @p out's ids and its id table, which then has each object once, and returns what each pixel
 * shows (RenderResult::cutPixels). Before files are written and faces named. @p extra is how many rows went.
 */
litestl::util::Vector<uint8_t> takeCutBits(render::FrameOutputs *out, int *extra);

} // namespace forgedcc
