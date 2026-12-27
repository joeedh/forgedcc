#pragma once

/** \file
 * What forgedcc::render gives back (host/render_api.h): its status, counts, times, and the pixels asked for.
 */

#include "coredcc/base/status.h"

#include "litestl/binding/binding.h"
#include "litestl/math/vector.h"
#include "litestl/util/string.h"
#include "litestl/util/vector.h"

namespace forgedcc {

/** What a render did. A failed one has only its status (and the adapter, once there is one). */
struct RenderResult {
  coredcc::Status status;
  /** The adapter, as gpu::AdapterIdentity says it. */
  litestl::util::string adapter;
  int32_t width = 0;
  int32_t height = 0;

  /* The counts (render/renderer.h, FrameCounts; render/extract/extract.h, ExtractCounts). */
  int32_t objectsDrawn = 0;
  int32_t objectsWritten = 0;
  int32_t meshesUploaded = 0;
  /** Image Texture nodes' images made into textures. */
  int32_t imagesUploaded = 0;
  double bytesUploaded = 0.0;
  int32_t lists = 0;
  int32_t listsCulled = 0;
  int32_t bundlesEncoded = 0;
  /** The groups of casters (stage 4a), the casters drawn times the maps and cube faces that drew them, and the shadow
   * maps drawn: the sun's and each point light's cube (stage 4b). */
  int32_t castGroups = 0;
  int32_t castersDrawn = 0;
  int32_t shadowMaps = 0;
  /** The sun's: 0 without a shadow from it, 1, or 4 with its map split (RenderSettings::sunShadowSplit). In a sheet, the
   * most that a tile has. */
  int32_t sunShadowMaps = 0;
  /** Point lights that cast shadows (stage 4b): those whose castShadows is on, with something to cast them. */
  int32_t shadowedLights = 0;
  /** The samples averaged into the picture (RenderSettings::accumulate; stage 5). */
  int32_t samples = 1;
  int32_t programsPending = 0;
  int32_t programsFailed = 0;
  /** Material programs compiled from Slang (a shading network's text not seen before). */
  int32_t programsCompiled = 0;
  /** Objects drawn again for subsurface scattering: 0 with scatter.on means no material drawn scatters. */
  int32_t scatterObjects = 0;
  /** Shading networks drawn: unchanged since the last render, given new values only, and compiled to new text. */
  int32_t networksKept = 0;
  int32_t networksRefilled = 0;
  int32_t networksCompiled = 0;
  int32_t meshesBuilt = 0;
  int32_t objectsSkipped = 0;
  int32_t facesSkipped = 0;
  /** Objects whose data is a light, or a camera, of the kit `render`. */
  int32_t lights = 0;
  int32_t cameras = 0;
  /** Whose lights were drawn: "scene" or "settings". */
  litestl::util::string lightsFrom;
  /** Whose camera was used: "scene" or "settings". */
  litestl::util::string cameraFrom;

  /* The camera that was used (from the scene or the settings). cameraTarget is the point on the view axis at the
   * depth of the scene's centre; cameraUp is the camera's own up. RenderSettings::useCameraOf takes them all. */
  litestl::math::double3 cameraEye;
  litestl::math::double3 cameraTarget;
  litestl::math::double3 cameraUp;
  bool orthographic = false;
  /** Vertical, in radians. */
  double fovY = 0.0;
  double orthoHeight = 0.0;
  double nearClip = 0.0;
  double farClip = 0.0;
  /** The exposure that was used: the scene camera's EV100, else the settings'. */
  double ev100 = 0.0;
  /** With RenderSettings::hdrPath under the scene's lights: a value of the .hdr file times this is nits, as the file's
   * values are exposed by ev100 (it is 1.2 · 2^ev100). 0 otherwise: the settings' and inspection lights have relative
   * units. */
  double hdrToNits = 0.0;
  /** With RenderSettings::backFaces "marked": the pixels drawn magenta, where a back face is nearer than every front
   * face. */
  double backFacePixels = 0.0;
  /** With RenderSettings::ao on: the AO radius used, in scene units (the automatic one when ao.radius is 0); else 0. */
  double aoRadius = 0.0;
  /** The depths of white and black in the depth PNG (RenderSettings::depthPngPath), in scene units; 0 without it. */
  double depthPngNear = 0.0;
  double depthPngFar = 0.0;

  /* In milliseconds: starting the renderer (the GPU DLLs, the device and its pipelines; 0 after the first render),
   * the extractor (with the scene's evaluation), the renderer (with readback), writing the files, and all of it. */
  double startMs = 0.0;
  /** Running the procedural graphs that had changed, before the rest (host/generated.h); within totalMs. */
  double generateMs = 0.0;
  double extractMs = 0.0;
  double renderMs = 0.0;
  double writeMs = 0.0;
  double totalMs = 0.0;
  /** With RenderSettings::cut on: the objects the plane cuts, and the pairs whose cut faces overlap, also those that
   * cut.most leaves out of cutAreas and overlaps. */
  int32_t cutAreaCount = 0;
  int32_t overlapCount = 0;
  /** Cutting the scene (RenderSettings::cut), within totalMs; 0 without it. */
  double cutMs = 0.0;
  /** Gathering bounced light (RenderSettings::bouncedLight), within renderMs, and the rays it followed. Both are 0
   * without it, and when nothing had changed since the light was last gathered. A sheet has its views' sums. */
  double gatherMs = 0.0;
  double gatherRays = 0.0;
  /** Compiling those programs, within renderMs; their pipelines are made afterwards, also within it. */
  double compileMs = 0.0;

  litestl::util::Vector<litestl::util::string> passList;
  litestl::util::Vector<int32_t> idList;
  litestl::util::Vector<litestl::util::string> objectList;
  litestl::util::Vector<litestl::util::string> warningList;
  litestl::util::Vector<uint32_t> idPixels;
  litestl::util::Vector<float> depthPixels;
  /** The picture: RGBA, 8 bits each, sRGB, rows from the top. The alpha is 255, but with RenderSettings::transparent
   * the pixel's coverage, not multiplied into the color. */
  litestl::util::Vector<uint32_t> displayPixels;
  /** World normals, three floats a pixel, when RenderSettings::normals asked for them. */
  litestl::util::Vector<float> normalPixels;
  /* Not for scripts: each pixel's face number plus 1 (0 for none), and the path of every (id, face) seen, by
   * faceKey(), sorted by key. The paths are looked up when the result is made: a number names a face only in the
   * version of the geometry it was drawn from. */
  litestl::util::Vector<uint32_t> facePixels;
  /* Not for scripts: with RenderSettings::cut on, what each pixel shows: 0 no cut face, 1 a cut face, 2 an overlap. */
  litestl::util::Vector<uint8_t> cutPixels;
  litestl::util::Vector<litestl::util::string> cutAreaList, overlapList;
  litestl::util::Vector<uint64_t> faceKeys;
  litestl::util::Vector<litestl::util::string> facePathList;
  /* Not for scripts: which copy each pixel shows, 0 for none, else 1 + its place in instanceKeys, which has each copy's key
   * once. All are empty without RenderSettings::faces, and in a scene without copies.
   * instanceIsBody, for each key: 1 for a body that a generated block lists as a copy (docs/renderer/copies.md). Its faces
   * have paths, and the block could as well have it in its mesh, so its key isn't compared (compare.h). */
  litestl::util::Vector<uint32_t> instancePixels;
  litestl::util::Vector<litestl::util::string> instanceKeys;
  litestl::util::Vector<uint8_t> instanceIsBody;
  static uint64_t faceKey(uint32_t id, uint32_t facePlusOne)
  {
    return (uint64_t(id) << 32) | facePlusOne;
  }
  /* Not for scripts: the camera's exact frame (column by column), for useCameraOf, and whether there is one. */
  double cameraWorld[16] = {};
  bool hasCamera = false;
  /* Not for scripts: a sheet's tiles (forgedcc::renderSheet), each a view with its own camera, in the sheet's pixels. */
  struct Tile {
    litestl::util::string view;
    int32_t x = 0, y = 0, width = 0, height = 0;
    double cameraWorld[16] = {};
    bool orthographic = true;
    double fovY = 0.0, orthoHeight = 0.0;
  };
  litestl::util::Vector<Tile> tiles;

  /** The id table's ids, in the order drawn; objectOf names each one's object. */
  litestl::util::Vector<int32_t> ids() const
  {
    return idList;
  }
  /** The names of the passes that ran, in order: "sun_shadow", "prepass", "main", "tone_map". */
  litestl::util::Vector<litestl::util::string> passes() const
  {
    return passList;
  }
  /** The frame's problems and what Dawn logged during it, one sentence each. */
  int32_t warningCount() const
  {
    return int32_t(warningList.size());
  }
  /** "" out of range. */
  litestl::util::string warning(int32_t i) const
  {
    return i >= 0 && i < warningCount() ? warningList[i] : litestl::util::string();
  }
  /** The id at pixel (@p x, @p y) from the top left; -1 outside the image or when ids weren't made. */
  int32_t idAt(int32_t x, int32_t y) const;
  /** The linear view depth there; 0 for the background, -1 outside or when depth wasn't made. */
  double depthAt(int32_t x, int32_t y) const;
  /** The picture's pixel as 0xAABBGGRR (red in the low byte; AA is ff unless the background is transparent); -1
   * outside it, or without the picture. */
  double colorAt(int32_t x, int32_t y) const;
  /** The object of id @p id as pointer text; "" for an id not in the table. */
  litestl::util::string objectOf(int32_t id) const;
  /** The color of id @p id in the id colors PNG (RenderSettings::idColorsPath), as "#rrggbb"; it depends only on
   * the id, and the background (0) is "#000000". */
  litestl::util::string idColor(int32_t id) const;
  /** One line for each object in the picture, in the id table's order: its color, its id and its object, as
   * "#1253f3 1 <object>". Empty when ids weren't made. */
  litestl::util::Vector<litestl::util::string> legend() const;
  /** The world normal at pixel (@p x, @p y), unit length; zero for the background, outside the image, or when
   * normals weren't kept (RenderSettings::normals). */
  litestl::math::double3 normalAt(int32_t x, int32_t y) const;
  /** The world position at the pixel's centre, from the depth and the camera, in doubles; zero for the background
   * (see hit), outside the image, or when depth wasn't made (RenderSettings::depth). */
  litestl::math::double3 positionAt(int32_t x, int32_t y) const;
  /** Whether something is drawn at the pixel, from the ids, else the depth, else the normals; false when none of
   * them was made. */
  bool hit(int32_t x, int32_t y) const;
  /** The view of the sheet's tile at (@p x, @p y), as "top"; "" outside the tiles, or for a result that isn't a sheet.
   */
  litestl::util::string tileAt(int32_t x, int32_t y) const;
  /** The face at pixel (@p x, @p y) as pointer text, as `<data>.faces["<id>"] : ubertopo.Face`, or for a generated
   * object `<data>.faces["<placement>/<face>"] : ubertopo.GeneratedFace`. "" for the background, an object without
   * faces, a wire or another copy from a list of copies (instanceAt says which), a generated face whose key others have, outside the image,
   * or without RenderSettings::faces. */
  litestl::util::string faceAt(int32_t x, int32_t y) const;
  /** The key of the copy at pixel (@p x, @p y), when its object draws a list of copies: 32 hexadecimal digits, as coredcc's
   * `pick` gives it in `instanceKey`. It stays with the copy when others come or go. A detailed body of a generated block is
   * a copy too when the block has 8 or more of it, and it has faces beside its key. "" for what isn't a copy, the background, outside the image, or without RenderSettings::faces. */
  litestl::util::string instanceAt(int32_t x, int32_t y) const;

  /** Whether the pixel shows a cut face (RenderSettings::cut), an overlap's too; false without the cut. */
  bool isCut(int32_t x, int32_t y) const;
  /** One line for each object the plane cuts: the whole area of its cut face, in scene units squared, and the object, as
   * "6.5 <object>". 0 for one that isn't filled. What several copies of an object fill counts once. An object has no line
   * when the cut leaves out some of its copies because there are too many; a warning says so. */
  litestl::util::Vector<litestl::util::string> cutAreas() const
  {
    return cutAreaList;
  }
  /** One line for each two objects whose cut faces overlap: the area, in scene units squared, and both objects, as
   * "0.25 <object> and <object>". When copies of one object overlap, both are that object, and the area is that of what two
   * or more of them fill. */
  litestl::util::Vector<litestl::util::string> overlaps() const
  {
    return overlapList;
  }

  static const litestl::binding::types::Struct<RenderResult> *defineBindings();
};

} // namespace forgedcc
