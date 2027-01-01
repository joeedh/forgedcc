#pragma once

/** \file
 * The render world (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md, "The shape", 1): plain data the
 * renderer draws, owned by the renderer, with no reference into a document's Library.
 *
 * Conventions:
 * - The world is right-handed with z up. Front faces are counter-clockwise seen from the side
 *   their normal points to.
 * - Matrices are `Mat4d`, column-major (mat4.h). World positions are double; a mesh's own
 *   positions are float, in its local frame.
 * - Light directions are the direction the light travels.
 * - Colors are linear, not sRGB.
 */

#include "forgedcc/render/mat4.h"

#include "coredcc/base/status.h"
#include "litestl/util/map.h"
#include "litestl/util/string.h"
#include "litestl/util/vector.h"

#include <limits>
#include <cstdint>

namespace forgedcc::render {

/** An axis-aligned box. A new one is empty: `min` above `max`. */
template <typename T> struct Bounds {
  litestl::math::Vec<T, 3> min{std::numeric_limits<T>::max()};
  litestl::math::Vec<T, 3> max{std::numeric_limits<T>::lowest()};

  bool empty() const
  {
    return min[0] > max[0] || min[1] > max[1] || min[2] > max[2];
  }
  void add(const litestl::math::Vec<T, 3> &p)
  {
    for (int i = 0; i < 3; i++) {
      min[i] = p[i] < min[i] ? p[i] : min[i];
      max[i] = p[i] > max[i] ? p[i] : max[i];
    }
  }
  bool contains(const litestl::math::Vec<T, 3> &p) const
  {
    return p[0] >= min[0] && p[1] >= min[1] && p[2] >= min[2] && p[0] <= max[0] && p[1] <= max[1] &&
           p[2] <= max[2];
  }
};
using Bounds3f = Bounds<float>;
using Bounds3d = Bounds<double>;

/** A run of vertices or of indices: [first, first + count). */
struct Range {
  uint32_t first = 0;
  uint32_t count = 0;
};

/** Triangles with a normal per vertex. */
/** The largest face number, coredcc's kGeometryMaxFace: one more is still exact as a float. */
inline constexpr float kMaxFaceNumber = 16777215.0f;

/** The most UV sets one shader may read: a vertex buffer each. */
inline constexpr int kMaxUvSets = 4;

/** One of a mesh's UV sets: u, v per vertex, 0, 0 where the model has none. */
struct RenderUvSet {
  /** The name shaders ask for it by (RenderShader::uvSets). */
  litestl::util::string name;
  litestl::util::Vector<float> uvs;
};

/** What is known of a space. UberTopo's topo::Occupancy has the same values. */
enum class SpaceMark : uint8_t { Unknown = 0, Solid = 1, Empty = 2 };

/** A part of a mesh: a run of whole triangles, which an object can draw with a material of its own. */
struct MeshPart {
  /** Into RenderMesh::indices. */
  uint32_t firstIndex = 0;
  uint32_t indexCount = 0;
};

/** The most parts a mesh may have: each is a draw and a slot for every object that gives its parts materials. */
inline constexpr int kMaxMeshParts = 256;

struct RenderMesh {
  /** Nonzero, unique in the world. */
  uint64_t id = 0;
  /** Grows whenever the data changes. */
  uint64_t version = 0;
  /** x, y, z per vertex. */
  litestl::util::Vector<float> positions;
  /** x, y, z per vertex, unit length. */
  litestl::util::Vector<float> normals;
  /** Three per triangle. */
  litestl::util::Vector<uint32_t> indices;
  /**
   * Empty, or all of `indices` divided in order: each part starts where the one before ends. A part may be without
   * triangles. So a triangle's part, and with it its material, follows from its place in `indices`
   * (RenderObject::partMaterials).
   */
  litestl::util::Vector<MeshPart> parts;
  /**
   * Empty, or one per vertex: the number of the face the vertex belongs to, a whole number from 0 to
   * kMaxFaceNumber, or -1 for none (coredcc's GeometryRole::Face). A triangle's three vertices have one number.
   */
  litestl::util::Vector<float> faces;
  /**
   * Both empty, or which space is behind and in front of each vertex's face (two numbers a vertex), and by number what
   * is known of each space. A space is a closed part of the mesh's surroundings, as UberTopo's regions; 0 is the outside.
   * Front is where the face's normal points to. A triangle's three vertices agree. Only the cut view reads them
   * (docs/plans/2026-12-20-cut-view-open-rooms.md).
   */
  litestl::util::Vector<uint32_t> sides;
  litestl::util::Vector<SpaceMark> spaces;
  /** The UV sets that shaders asked for, and perhaps others; each name once. */
  litestl::util::Vector<RenderUvSet> uvSets;
  /** Something is known of its spaces, but not which ones they are now: `spaces` is empty. */
  bool spacesLost = false;
  /** Of `positions`, in the mesh's frame: computeBounds() sets it. */
  Bounds3f bounds;
  /** What changed since the last version, in vertices and in indices. Both empty means all of it. */
  litestl::util::Vector<Range> changedVertices;
  litestl::util::Vector<Range> changedIndices;

  uint32_t vertexCount() const
  {
    return uint32_t(positions.size() / 3);
  }
  uint32_t triangleCount() const
  {
    return uint32_t(indices.size() / 3);
  }
  float3 position(uint32_t v) const
  {
    return float3(positions[v * 3], positions[v * 3 + 1], positions[v * 3 + 2]);
  }
  float3 normal(uint32_t v) const
  {
    return float3(normals[v * 3], normals[v * 3 + 1], normals[v * 3 + 2]);
  }
  const RenderUvSet *findUvSet(const litestl::util::string &name) const;
  void computeBounds();
  /**
   * Checks the arrays agree: whole vertices and triangles, a normal per position, indices in range, parts that divide the
   * indices, finite unit normals, two finite floats per vertex in each UV set, finite positions inside `bounds`, changed
   * ranges inside the arrays.
   */
  coredcc::Status validate() const;
};

/** The fixed material of C2: metallic-roughness PBR. */
/** Burley's d for each channel from Subsurface Radius and Subsurface Scale: their product over 4π, which matches
 * Cycles' Christensen-Burley (B17), and at least 1 µm. render/shaders/lighting.slang's scatterDistanceOf is the same. */
float3 scatterDistanceOf(const float3 &radius, float scale);

struct RenderMaterial {
  float3 baseColor{0.8f, 0.8f, 0.8f};
  /** 0 to 1. */
  float metallic = 0.0f;
  /** 0 to 1, perceptual (squared for the GGX alpha). */
  float roughness = 0.5f;
  /** Linear radiance added to the result, before the world's exposure (RenderShading), which the GPU applies. */
  float3 emission{0.0f, 0.0f, 0.0f};
  /** 0 to 1: the share of the diffuse light that scatters (docs/plans/2026-12-21-subsurface-scattering.md). */
  float subsurface = 0.0f;
  /** Burley's d for each channel, in world units, from scatterDistanceOf: Blender's defaults. */
  float3 scatterDistance = scatterDistanceOf(float3(1.0f, 0.2f, 0.1f), 0.05f);
  /**
   * The row of the world's `shaders` whose program shades it in the main pass; -1 for the fixed material's.
   * The fixed fields above are still its values for the other passes and for a program that fails, which
   * draws as the fixed material, with the frame saying so.
   */
  int32_t shader = -1;

  coredcc::Status validate() const;
};

/** The most copies that one draw has. The instance index is slot × this + the copy (shaders/frame.slang). */
inline constexpr uint32_t kMaxClumpCopies = 256;
/** The most copies in all the lists that a scene uses: 48 MB of transforms. A list that several objects share counts once.
 * Objects over it aren't drawn. */
inline constexpr uint32_t kMaxCopies = 1048576;

/**
 * Many copies of a few meshes, each with a transform: what an object draws besides its mesh, or instead of it
 * (docs/renderer/copies.md). makePlacements() in placements.h makes one from a list. Objects can share one and give it
 * different materials.
 *
 * The copies are in groups, and each group is cut into clumps of neighbours. A clump is what is drawn at once, and is a
 * caster of its own in the shadow maps.
 */
struct RenderPlacements {
  /** All the copies of one mesh that have the same material of their own. Mirrored and unmirrored copies are in
   * separate groups. */
  struct Group {
    /** Nonzero, and no other group of this list has it. It names the group from version to version, whatever its place
     * is, so that what the GPU has for it is kept. */
    uint64_t key = 0;
    /** A RenderMesh's id. */
    uint64_t mesh = 0;
    /** Its transforms mirror. One that flattens the mesh doesn't count as mirroring. */
    bool mirrored = false;
    /** Where its materials start, from RenderObject::placementMaterials: one for each part of its mesh, or one. */
    uint32_t firstMaterial = 0;
    /** Its copies are shaded as if they were in the object's own mesh: materials get the position and the normal in the
     * object's space, so a pattern runs on from copy to copy. False for copies that all have the pattern of their mesh. */
    bool objectSpace = false;
  };
  /** Up to kMaxClumpCopies neighbouring copies of a group. */
  struct Clump {
    uint32_t group = 0;
    /** Its copies: [first, first + count). */
    uint32_t first = 0;
    uint32_t count = 0;
    /** With the group's key it names the clump from version to version. The numbers rise within a group; a list that the
     * cut view shortened leaves out those of clumps that are gone. */
    uint32_t number = 0;
    /** In the space of the list, which the object's matrix places in the world. */
    double3 centre{0.0, 0.0, 0.0};
    /** Around all its copies, and around the smallest of them, both relative to the centre. */
    Bounds3f box;
    Bounds3f smallest;
  };

  /** Nonzero, unique among the world's placements. */
  uint64_t id = 0;
  /** Grows whenever the list changes: rows, places, groups' keys and clumps. */
  uint64_t version = 0;
  /** Grows whenever only the groups' meshes change, and with them perhaps the clumps' boxes: for example when a material
   * asks for another UV set, or when the cut view's plane moves. */
  uint64_t meshVersion = 0;
  /** Three rows of four for each copy, clump after clump: from the mesh's space to its clump's centre. Relative to the
   * centre, so that a float is enough at any distance. */
  litestl::util::Vector<float> rows;
  /** For each copy its place in the list that it was made from. */
  litestl::util::Vector<uint32_t> places;
  /** The id of the placements whose list `places` counts in, when it isn't their own: the cut view makes lists with some of
   * another's copies (render/cut/copies.h). 0 for its own. */
  uint64_t source = 0;
  /** What the numbers of that list were relative to, in its own space. They were floats, so a copy's place is known to
   * within a float step of its distance from here; the cut view asks, to tell copies that touch from copies that overlap. */
  double3 origin{0.0, 0.0, 0.0};
  /** Its copies are fastened to the mesh of the object that draws them and may stick into it, as wires and insulators do in
   * a power line's poles, and into each other where they are fastened. The cut view doesn't call that an overlap. */
  bool attached = false;
  litestl::util::Vector<Group> groups;
  litestl::util::Vector<Clump> clumps;

  uint32_t copyCount() const
  {
    return uint32_t(places.size());
  }
  /** Checks that the arrays agree: the clumps divide the copies in order, and every number is finite. */
  coredcc::Status validate() const;
};

struct RenderObject {
  /** Nonzero and unique: the value written to the id output (0 is the background). */
  uint32_t id = 0;
  /** A RenderMesh's id; 0 for an object that has only `placements`. */
  uint64_t mesh = 0;
  /** A RenderPlacements' id, or 0. Whatever asks for an object's triangles, bounds or materials goes through
   * forEachPlaced(): `mesh` alone is not the answer. */
  uint64_t placements = 0;
  /** -1 to draw every copy with `material`, or where the materials of its placements start in
   * RenderWorld::partMaterials: for each group in order, one for each part of its mesh, or one for a mesh without. */
  int32_t placementMaterials = -1;
  Mat4d world;
  /**
   * What all of it is drawn with; with `partMaterials`, the material that covers the largest area, for what needs one
   * color for the object (the cut view's faces). forEachMaterial() goes through what it is really drawn with.
   */
  RenderMaterial material;
  /** -1, or where its materials start in RenderWorld::partMaterials: one for each of its mesh's parts, in their order. */
  int32_t partMaterials = -1;
  /** The object it came from, opaque to the renderer: the id table reports it. */
  uint64_t source = 0;
  /**
   * False leaves the object out of the frame: the lists, the id table, the framing (bounds()) and the shadows. It
   * keeps its slot and its mesh, so showing it again uploads nothing (stage 2b of the renderer's pipeline).
   */
  bool visible = true;
  /** False leaves the object out of every light's shadows, the sun's too; it still receives them (stage 4b). */
  bool castsShadows = true;
};

enum class Projection : int32_t { Perspective, Orthographic };

struct RenderCamera {
  Projection projection = Projection::Perspective;
  /** The camera's frame in the world: it looks down its −z, with +y up. Rigid (no scale). */
  Mat4d world;
  /** The vertical field of view, for a perspective camera, in radians: (0, π). */
  double fovY = 0.8;
  /** The view's height in world units, for an orthographic camera. */
  double orthoHeight = 10.0;
  /** 0 < near < far. */
  double nearClip = 0.1;
  double farClip = 1000.0;

  coredcc::Status validate() const;
};

struct SunLight {
  /** The direction the light travels, not zero (normalized by the renderer). */
  float3 direction{0.0f, 0.0f, -1.0f};
  float3 color{1.0f, 1.0f, 1.0f};
  /** Irradiance on a surface facing the sun, in the renderer's units. */
  float intensity = 3.0f;
  bool shadowed = true;
  /** Its whole width in the sky, in radians, up to 1: an accumulated frame's shadow is as soft as that (stage 6c). Its
   * shading is that of its centre, and a single frame's shadow is sharp. */
  float angle = 0.0f;
};

/** What a light other than the sun looks like. A light with a shape other than Point has a size (stage 6b). */
enum class LightShape : int32_t { Point = 0, Rectangle = 1, Disc = 2, Sphere = 3 };

/** A light at a place: a point, a panel, a disc or a sphere, all or part of it through a spot's cone. */
struct PointLight {
  double3 position;
  float3 color{1.0f, 1.0f, 1.0f};
  /** Radiant intensity for a Point; for a light with a size, its radiance, the same all over it. */
  float intensity = 1.0f;
  LightShape shape = LightShape::Point;
  /** A panel's half width and half height, at right angles; a disc's two radii. It shines from one side, the one
   * that cross(right, up) points away from. */
  float3 right{0.5f, 0.0f, 0.0f};
  float3 up{0.0f, 0.5f, 0.0f};
  /** A sphere's. */
  float radius = 0.0f;
  /** A Point's or a Sphere's cone: the whole angle in radians, up to π, or 0 for light in every direction. */
  float spotAngle = 0.0f;
  /** The share of the cone's half angle, from its edge inwards, over which the light fades. 0 to 1. */
  float spotBlend = 0.0f;
  /** Where a spot shines: unit. */
  float3 direction{0.0f, 0.0f, -1.0f};
  /** Whether things in its light cast shadows, through a cube fitted to them (stage 4b). False by default, so
   * worlds made by hand keep their pictures; the extractor sets it from the light's `castShadows`. */
  bool shadowed = false;
  /** For warnings: the light's block's name. */
  litestl::util::string name;

  /** Whether it needs the programs' sized version: it has a size or a cone. */
  bool sized() const
  {
    return shape != LightShape::Point || spotAngle > 0.0f;
  }
  /** Whether an accumulated frame gives it a soft shadow (stage 6c). */
  bool soft() const
  {
    return shape != LightShape::Point && shadowed && intensity > 0.0f;
  }
  /** Its radiant intensity straight ahead: a light's with a size, its radiance times the area seen from there. */
  double radiantIntensity() const;
};

enum class EnvironmentKind : int32_t { Constant, Image };

struct Environment {
  EnvironmentKind kind = EnvironmentKind::Constant;
  /** The radiance in every direction, for a constant environment. */
  float3 color{0.05f, 0.05f, 0.05f};
  /** An equirectangular image, for an image environment: rgb rows, `width * height * 3` floats. */
  litestl::util::Vector<float> image;
  uint32_t width = 0;
  uint32_t height = 0;
  /** Multiplies the radiance. */
  float intensity = 1.0f;
};

constexpr int kMaxPointLights = 16;

struct RenderLights {
  SunLight sun;
  /** At most kMaxPointLights, points and lights with a size together. */
  litestl::util::Vector<PointLight> points;
  Environment environment;

  coredcc::Status validate() const;
};

/** What every material's shading reads besides its own values (C4, docs/plans/2026-12-13-c4-shading-networks.md §6). */
struct RenderShading {
  /**
   * Multiplies every material's emission, on the GPU, so that a shading network's computed emission gets it too.
   * The extractor sets the camera's exposure scale. Lights come already multiplied by it.
   */
  float exposure = 1.0f;
  /** A color's luminance weights (coredcc's, a Runtime setting): relative, divided by their sum on the GPU. */
  float3 luminance{0.2126f, 0.7152f, 0.0722f};
};

/**
 * A material's own program (C4, docs/plans/2026-12-13-c4-shading-networks.md §6): Slang that imports
 * `mesh_interface` and defines `Lit litAt(FragmentIn i, Shading shading)` (render/shaders/mesh_interface.slang). The
 * renderer appends the entry points that call it (render/programs.cc), and finds programs by their text alone, so
 * materials and documents with the same text share one.
 */
namespace images {
struct DecodedImage;
}

/** An image an Image Texture node reads (C4b): its file, and once read, its pixels. */
struct RenderImage {
  /** As the image block has it: UTF-8, relative to the folder the render is given. */
  litestl::util::string path;
  /** renderkit's ImageColorSpace. */
  int32_t colorSpace = 0;
  /** Where the node's two flags start in RenderShader::values: whether the pixels are there (else it is magenta), and
   * whether their color is multiplied by alpha. Set with the pixels (images/world_images.h). */
  uint32_t flagsAt = 0;
  /** The pixels for this call, not owned; null until read, and when the file can't be read. */
  const images::DecodedImage *pixels = nullptr;
  /** ImageFiles' generation of the pixels: a file read again has another. */
  uint64_t generation = 0;
};

/** What a color of a shading network is on average over a surface, for bounced light (render/gather/). */
struct AverageColor {
  /** False where the network works it out from more than one constant or image: then the material's own value counts. */
  bool known = false;
  litestl::math::Vec<float, 3> color{1.0f, 1.0f, 1.0f};
  /** The row of RenderShader::images whose mean `color` is multiplied by, or -1. */
  int32_t image = -1;
};

struct RenderShader {
  litestl::util::string source;
  /**
   * What the program reads from the document's values buffer, from its object's `ObjectData.id.y`: whole
   * `float4`s, so a multiple of 4 floats.
   */
  litestl::util::Vector<float> values;
  /** Whether a surface it draws scatters (network::CompiledNetwork::scatters). */
  bool scatters = false;
  /** One for each Image Texture node that has an image, in the order of their bindings, `image0` on. */
  litestl::util::Vector<RenderImage> images;
  /** The UV sets it reads, at most kMaxUvSets, each name once: its text declares `static float2 uv0;` and on, which its
   * entry points fill. Every mesh drawn with it has them. */
  litestl::util::Vector<litestl::util::string> uvSets;
  /** Its base color, and its emission with the strength. No program reads them. */
  AverageColor averageBaseColor, averageEmission;
};

struct RenderWorld {
  litestl::util::Vector<RenderMesh> meshes;
  litestl::util::Vector<RenderPlacements> placements;
  litestl::util::Vector<RenderObject> objects;
  /** The materials of objects drawn with several, each object's in a row (RenderObject::partMaterials). */
  litestl::util::Vector<RenderMaterial> partMaterials;
  RenderCamera camera;
  RenderLights lights;
  RenderShading shading;
  /** The materials' programs, each referred to by RenderMaterial::shader. */
  litestl::util::Vector<RenderShader> shaders;
  /** The scene's bounds when only a part of it is in the world (the cut view), so that what is sized by them stays as
   * the part changes; else empty. */
  Bounds3d whole;
  /** With `whole`, the tracedTriangles() of the whole scene. */
  uint64_t wholeTriangles = 0;

  /** The mesh with that id, or null. It looks at each mesh in turn: to find many, make a MeshIndex. */
  const RenderMesh *findMesh(uint64_t id) const;
  /**
   * Checks every mesh, list of placements, material, the camera and the lights, and that ids are nonzero and unique
   * and that each object's meshes and placements exist, with the UV sets its shaders read and a material for each part,
   * and its matrix is finite.
   */
  coredcc::Status validate() const;
  /** Whether a surface drawn with @p m, one of this world's, scatters light. */
  bool scatters(const RenderMaterial &m) const
  {
    return m.shader >= 0 ? shaders[m.shader].scatters : m.subsurface > 0.0f;
  }
  /** The union of the visible objects' world bounds; empty when there are none. */
  Bounds3d bounds() const;
  /** `whole`, or bounds() without it. */
  Bounds3d sceneBounds() const;
};

/**
 * A world's meshes and placements by id, for work that looks them up for each object. Make one where the work starts
 * and let it go at the end: it points into the world's two lists, and any change to their length or order leaves it out
 * of date.
 */
class MeshIndex {
public:
  explicit MeshIndex(const RenderWorld &world);
  /** What RenderWorld::findMesh gives: the first mesh with that id, or null. */
  const RenderMesh *find(uint64_t id) const
  {
    const RenderMesh *const *at = meshes_.lookup_ptr(id);
    return at == nullptr ? nullptr : *at;
  }
  /** The first list of placements with that id, or null. */
  const RenderPlacements *placements(uint64_t id) const
  {
    const RenderPlacements *const *at = placements_.lookup_ptr(id);
    return at == nullptr ? nullptr : *at;
  }

private:
  litestl::util::Map<uint64_t, const RenderMesh *> meshes_;
  litestl::util::Map<uint64_t, const RenderPlacements *> placements_;
};

/**
 * Calls @p fn(material, part) for each material that @p o is drawn with: its `material`, with part -1, or with
 * `partMaterials` that of each part that has triangles. @p mesh is its mesh, and is read only with `partMaterials`.
 * Whatever asks what an object is made of goes through here: `material` alone is not the answer.
 */
template <typename Fn>
void forEachMaterial(const RenderWorld &world, const RenderObject &o, const RenderMesh *mesh, Fn &&fn)
{
  if (o.partMaterials < 0) {
    fn(o.material, -1);
    return;
  }
  for (int i = 0; mesh != nullptr && i < int(mesh->parts.size()); i++) {
    if (mesh->parts[i].indexCount > 0) {
      fn(world.partMaterials[o.partMaterials + i], i);
    }
  }
}

/** @p local through @p world: the smallest box holding the transformed box (exact, by Arvo's method). */
Bounds3d worldBounds(const Bounds3f &local, const Mat4d &world);

/** A mesh in the world, once or as a clump of copies: what forEachPlaced() goes through. */
struct Placed {
  /** Null when the world doesn't have it, which validate() refuses. */
  const RenderMesh *mesh = nullptr;
  /** From the mesh's space to the world, or with a clump from the space of its centre. */
  Mat4d world;
  /** All three null for the object's own mesh. */
  const RenderPlacements *placements = nullptr;
  const RenderPlacements::Group *group = nullptr;
  const RenderPlacements::Clump *clump = nullptr;

  uint32_t copies() const
  {
    return clump == nullptr ? 1 : clump->count;
  }
  /** In the world, with all the clump's copies; empty without a mesh. */
  Bounds3d bounds() const
  {
    return mesh == nullptr ? Bounds3d() : worldBounds(clump == nullptr ? mesh->bounds : clump->box, world);
  }
};

/**
 * Calls @p fn(const Placed &) for all that @p o draws: its mesh, then each clump of its placements. @p index is the
 * world's. This is to placements what forEachMaterial() is to parts.
 */
template <typename Fn> void forEachPlaced(const MeshIndex &index, const RenderObject &o, Fn &&fn)
{
  Placed p;
  p.world = o.world;
  if (o.mesh != 0) {
    p.mesh = index.find(o.mesh);
    fn(static_cast<const Placed &>(p));
  }
  p.placements = o.placements != 0 ? index.placements(o.placements) : nullptr;
  if (p.placements == nullptr) {
    return;
  }
  for (const RenderPlacements::Clump &c : p.placements->clumps) {
    const RenderPlacements::Group *group = &p.placements->groups[int(c.group)];
    if (group != p.group) {
      p.group = group;
      p.mesh = index.find(group->mesh);
    }
    p.clump = &c;
    p.world = o.world * Mat4d::translation(c.centre);
    fn(static_cast<const Placed &>(p));
  }
}

/** Calls @p fn(material, part) for each material that the copies of @p group, whose mesh is @p mesh, are drawn with in
 * object @p o. The part is -1 for a mesh drawn as a whole. */
template <typename Fn>
void forEachGroupMaterial(const RenderWorld &world, const RenderObject &o, const RenderPlacements::Group &group,
                          const RenderMesh *mesh, Fn &&fn)
{
  if (o.placementMaterials < 0) {
    fn(o.material, -1);
    return;
  }
  const int first = o.placementMaterials + int(group.firstMaterial);
  if (mesh == nullptr || mesh->parts.size() == 0) {
    fn(world.partMaterials[first], -1);
    return;
  }
  for (int i = 0; i < int(mesh->parts.size()); i++) {
    if (mesh->parts[i].indexCount > 0) {
      fn(world.partMaterials[first + i], i);
    }
  }
}

/** The same for @p placed, a part of what @p o draws: forEachMaterial() for its own mesh. */
template <typename Fn>
void forEachPlacedMaterial(const RenderWorld &world, const RenderObject &o, const Placed &placed, Fn &&fn)
{
  if (placed.clump == nullptr) {
    forEachMaterial(world, o, placed.mesh, fn);
    return;
  }
  forEachGroupMaterial(world, o, *placed.group, placed.mesh, fn);
}

/** The world bounds of all that @p o draws, visible or not. */
Bounds3d objectBounds(const MeshIndex &index, const RenderObject &o);
/** Whether any visible object of @p world has copies. */
bool hasCopies(const RenderWorld &world);
/** The triangles that rays through @p world are tested against (render/gather/): those of its visible objects, and those
 * of each mesh that copies draw, once however many copies there are. @p index is the world's. */
uint64_t tracedTriangles(const RenderWorld &world, const MeshIndex &index);

} // namespace forgedcc::render
