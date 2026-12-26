#pragma once

/* What the tests of copies share (RenderPlacements; docs/renderer/copies.md): a list of copies that goes into a world
 * either as one object with placements or as an object for each copy, and the comparison of the two pictures. */

#include "../harness.h"
#include "../scene.h"

#include "forgedcc/render/placements.h"

#include <string>
#include <vector>

namespace copies {

using namespace forgedcc::render;

struct CopyModel {
  struct Copy {
    int mesh = 0;
    Mat4d at;
    /* A row of `own`, or -1 for the mesh's materials. */
    int32_t material = -1;
  };
  std::vector<RenderMesh> meshes;
  /* For each mesh one material for each of its parts, or one. */
  std::vector<std::vector<RenderMaterial>> materials;
  std::vector<RenderMaterial> own;
  std::vector<Copy> copies;
  double3 origin{0.0, 0.0, 0.0};

  /* Returns the mesh's row. */
  int addMesh(const RenderMesh &mesh, const std::vector<RenderMaterial> &drawnWith);
  void add(int mesh, const Mat4d &at, int32_t material = -1)
  {
    copies.push_back({mesh, at, material});
  }
};

/* @p model's list as makePlacements() makes it, with the id @p id. */
bool placementsOf(const CopyModel &model, uint64_t id, RenderPlacements *out,
                  litestl::util::Vector<GroupSource> *sources = nullptr);

/* Adds @p model as one object. Its placements have the object's id. Meshes that the world has aren't added again. */
void addCopies(RenderWorld *w, const CopyModel &model, uint32_t id, const Mat4d &world);
/* Adds an object for each copy, with the ids from @p firstId on. */
void addObjects(RenderWorld *w, const CopyModel &model, uint32_t firstId, const Mat4d &world);

RenderMaterial material(const float3 &color, float metallic, float roughness, int32_t shader = -1);

/* A floor (id 1), a sun and a constant environment, both with shadows, and optionally a point light. */
RenderWorld floorWorld(bool pointLight);

/* 256 x 256 with ids, depth, normals and the sun's map. */
FrameSettings settings();

/* Draws until every program is ready; the second with a new cache. */
bool draw(Renderer &r, RenderCache &cache, const RenderWorld &w, const FrameSettings &s, FrameOutputs *out);
bool drawNew(Renderer &r, const RenderWorld &w, const FrameSettings &s, FrameOutputs *out);

/* The names of the outputs that aren't the same bytes; "" when all are. */
std::string differing(const FrameOutputs &a, const FrameOutputs &b);

/* How the picture with copies differs from the one with objects, in pixels. Where the ids differ nothing else counts. */
struct Difference {
  int pixels = 0; /* that show a copy */
  int ids = 0;
  int depth = 0;   /* by more than 1e-4 of the depth */
  int normals = 0; /* by more than 0.01 */
  int colors = 0;  /* by more than 0.01 */
  int broken = 0;  /* a color or normal in the picture with copies that isn't finite */
  int map = 0;     /* texels of the sun's map, by more than 1e-4 */
  double mostDepth = 0.0;

  /* At most this share of the pixels with copies differ in each way, and nothing is broken. */
  bool within(double share) const;
};
/* The copies are object @p id in @p a and @p count objects from @p firstId on in @p b. */
Difference compare(const FrameOutputs &a, uint32_t id, const FrameOutputs &b, uint32_t firstId, uint32_t count);

uint32_t idAt(const FrameOutputs &out, uint32_t x, uint32_t y);

} // namespace copies
