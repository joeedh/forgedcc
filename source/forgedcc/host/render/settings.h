#pragma once

/** \file
 * forgedcc::render's settings (host/render_api.h): what a script can ask for, and their check.
 */

#include "forgedcc/host/render/result.h"

#include "coredcc/base/status.h"

#include "litestl/binding/binding.h"
#include "litestl/math/vector.h"
#include "litestl/util/string.h"

namespace forgedcc {

namespace render {
struct FrameSettings;
}

/**
 * Ambient occlusion, RenderSettings::ao (docs/renderer/frame.md): it
 * darkens the environment's light where the surroundings hide the sky, never the sun's, a point light's or
 * emission. result.aoRadius is the radius used.
 */
struct RenderAoSettings {
  bool on = false;
  /** How far it looks, in scene units; 0 is 5% of the diagonal of the drawn objects' bounds. Set it when two
   * renders will be compared, as moving an object changes the automatic one. */
  double radius = 0.0;
  /** From 0 (none) to 1. */
  double strength = 1.0;

  static const litestl::binding::types::Struct<RenderAoSettings> *defineBindings();
};

/**
 * Bounced light, RenderSettings::bouncedLight (docs/rendering/bounced-light.md): the light that reaches a surface from
 * other surfaces, and the light of the sky with what stands in its way. It is gathered by rays before the picture is
 * drawn, in about a second for a furnished house at 512 by 512, and kept while nothing in the scene or the camera
 * changes (result.gatherMs, result.gatherRays). A scene with more than 8 million triangles is drawn without it, with a
 * warning.
 */
struct RenderBouncedLightSettings {
  bool on = false;
  /** Rays from each point where light is gathered, from 4 to 256. More are smoother, and take longer. */
  int32_t rays = 32;

  static const litestl::binding::types::Struct<RenderBouncedLightSettings> *defineBindings();
};

/**
 * Outlines, RenderSettings::outline (stage 3b): dark lines where the object or the face changes, or where a surface
 * passes in front of another. They draw face numbers, so outlines on an object without faces fall only at its
 * silhouette and where it meets other objects.
 */
struct RenderOutlineSettings {
  bool on = false;
  /** From 0 (no line) to 1 (black). */
  double strength = 0.85;
  /** In pixels at a picture height of 512, scaled with the height: from 0.25 to 8. */
  double width = 1.0;
  /** In radians, from 0 to π/2 (0.35 is 20°): between faces that meet at less, the line fades, and is gone at half
   * of it, so the facets of a curved surface don't get lines. */
  double smoothAngle = 0.35;

  static const litestl::binding::types::Struct<RenderOutlineSettings> *defineBindings();
};

/** Cavity, RenderSettings::cavity (stage 3b): convex edges lightened, concave ones darkened. */
struct RenderCavitySettings {
  bool on = false;
  /** From 0 to 1: how much convex edges are lightened. */
  double ridge = 0.5;
  /** From 0 to 1: how much concave edges are darkened. */
  double valley = 0.7;
  /** In pixels at a picture height of 512, scaled with the height: from 0.25 to 8. */
  double width = 1.0;

  static const litestl::binding::types::Struct<RenderCavitySettings> *defineBindings();
};

/** Sharpening of the picture, RenderSettings::sharpen (stage 3b): never past the range of a pixel's neighbours. */
struct RenderSharpenSettings {
  bool on = false;
  /** From 0 to 1. */
  double strength = 0.5;

  static const litestl::binding::types::Struct<RenderSharpenSettings> *defineBindings();
};

/**
 * Subsurface scattering, RenderSettings::scatter (docs/plans/2026-12-21-subsurface-scattering.md): materials whose
 * Subsurface is above 0 spread their diffuse light under the surface, over Subsurface Radius times Subsurface Scale,
 * as skin, wax or marble do. Off, or on with no such material, nothing changes and nothing costs more.
 */
struct RenderScatterSettings {
  bool on = false;
  /** Multiply by the base color after the light is spread, so texture stays sharp (the default, owner 2026-12-22, from
   * B16); false spreads the color with the light. */
  bool colorAfter = true;

  static const litestl::binding::types::Struct<RenderScatterSettings> *defineBindings();
};

/**
 * The cut view, RenderSettings::cut (docs/plans/2026-12-19-cut-view.md): a plane cuts the scene for one render. What is
 * on one side is left out, also of the shadows, and closed solids show a filled face where they are cut. The camera's
 * framing and AO's automatic radius stay those of the whole scene. RenderSettings::cutAt sets the plane by a view's name.
 */
struct RenderCutSettings {
  /** Turns the ids on too (result.isCut reads them). */
  bool on = false;
  /** A point of the plane, in scene units. */
  litestl::math::double3 point{0.0, 0.0, 0.0};
  /** Points to the side that is left out. Needn't be unit length; zero is refused. */
  litestl::math::double3 normal{0.0, -1.0, 0.0};
  /** "settings": every cut face has `color`. "object": each has its object's own base color, and a copy's cut face that of
   * the copy's own materials. */
  litestl::util::string colorFrom = "settings";
  /** The cut faces' color with colorFrom "settings": linear, from 0 to 1, matte. */
  litestl::math::double3 color{0.8, 0.25, 0.1};
  /** The color where the cut faces of two or more objects overlap, with either colorFrom. */
  litestl::math::double3 overlapColor{1.0, 0.8, 0.0};
  /**
   * The most lines in each of the result's lists cutAreas and overlaps; 0 for all of them. A list with more has its
   * largest areas, the largest first. The picture, cutAreaCount and overlapCount are those of the whole cut.
   */
  int32_t most = 0;

  static const litestl::binding::types::Struct<RenderCutSettings> *defineBindings();
};

/** How to render. Made with `construct('forgedcc::RenderSettings')`; every member has a default. */
struct RenderSettings {
  int32_t width = 512;
  int32_t height = 512;
  /**
   * Draw the picture. False skips the main pass, the material programs and the environment: for ids, depth or
   * normals alone, which are then the same as with the picture. A picture file can't be asked for then, and
   * colorAt gives -1.
   */
  bool picture = true;

  /**
   * An orthographic view that frames the scene (or `frameOn`'s object): "front", "back", "left", "right", "top",
   * "bottom" or "iso"; "" uses the other camera fields. z is up and the front faces −y. It uses these settings'
   * camera over the scene's, and can't be used with lookFrom or useCameraOf (which turn frameAll off).
   */
  litestl::util::string view;
  /** An object to frame instead of the whole scene, as pointer text (coredcc::sceneObjects's); "" for the scene. */
  litestl::util::string frameOn;
  /** "hidden", or "marked": back faces nearer than every front face are drawn pure magenta (result.backFacePixels).
   */
  litestl::util::string backFaces = "hidden";
  /** Ambient occlusion: `ao.on`, `ao.radius`, `ao.strength`. */
  RenderAoSettings ao;
  /** Light from other surfaces: `bouncedLight.on`, `bouncedLight.rays`. */
  RenderBouncedLightSettings bouncedLight;
  /** Cuts the scene by a plane: see RenderCutSettings. */
  RenderCutSettings cut;
  /**
   * Shadows from the environment (stage 7), with accumulate above 1: objects keep each other's diffuse light from the
   * sky, at any distance, where AO only guesses it from what is near. AO then darkens the sky's highlights alone. Each
   * sample draws the shadows from one direction, so take 64 samples or more. A single frame ignores it. So does a
   * picture with bounced light, which has these shadows already, with any number of samples.
   */
  bool environmentShadows = false;
  /**
   * How the sun's shadow map is shared out: "auto", "always" or "never" split. Split, it is four maps, each for a part
   * of the view's depth, so near ground gets fine shadows where the ground reaches far. "auto" splits it where one map
   * would be coarse. RenderResult::sunShadowMaps says what was done. In an animation "always" or "never" keeps the
   * shadows from changing their look at the frame where "auto" changes its mind.
   */
  litestl::util::string sunShadowSplit = "auto";
  /** Outlines, cavity and sharpening (stage 3b). usePreset("inspect") and usePreset("studio") set them together. */
  RenderOutlineSettings outline;
  RenderCavitySettings cavity;
  RenderSharpenSettings sharpen;
  /** Subsurface scattering; usePreset("studio") turns it on. RenderResult::scatterObjects counts what it drew. */
  RenderScatterSettings scatter;
  /**
   * Leave the background out (stage 6d): the picture then has straight alpha, the share of each pixel that surfaces
   * cover, in steps of 1/4 with samples 4 and 1/N with accumulate N. An environment's picture is hidden, and its light
   * stays.
   */
  bool transparent = false;

  /** Place the camera so the whole scene fills the image (render/view.h, frameAll), from the front, right and
   * above; the eye, target and up below are then ignored. */
  bool frameAll = true;
  litestl::math::double3 eye{6.0, -8.0, 5.0};
  litestl::math::double3 target{0.0, 0.0, 0.0};
  litestl::math::double3 up{0.0, 0.0, 1.0};
  bool orthographic = false;
  /** Vertical, in radians. */
  double fovY = 0.8;
  /** For an orthographic camera, the view's height in world units; frameAll sets it. */
  double orthoHeight = 10.0;
  /** frameAll sets both. */
  double nearClip = 0.1;
  double farClip = 1000.0;

  /** The direction the sunlight travels. */
  litestl::math::double3 sunDirection{-0.4, 0.3, -1.0};
  litestl::math::double3 sunColor{1.0, 1.0, 1.0};
  double sunIntensity = 3.0;
  bool sunShadowed = true;
  /** The environment's radiance in every direction, unless an image is given. */
  litestl::math::double3 environmentColor{0.05, 0.05, 0.05};
  /** A Radiance `.hdr` file, equirectangular with +z at the top; "" for the constant color. */
  litestl::util::string environmentPath;
  /** Where Image Texture nodes' relative paths start. Empty refuses them, with a warning: a document doesn't know its
   * own folder. */
  litestl::util::string imageFolder;
  double environmentIntensity = 1.0;

  /** Multiplies the picture after it is lit, in the settings' relative light units (as in C2). */
  double exposure = 1.0;
  /**
   * The exposure, as EV100, for photometric values from the document: an emissive material's nits (C3). 15 is a
   * sunny day. They are multiplied by `1 / (1.2 · 2^ev100)` before they reach the GPU.
   */
  double ev100 = 15.0;
  /** Take the scene camera's EV100 also when the picture's camera isn't the scene's, as with `view` or lookFrom. */
  bool sceneExposure = false;
  /** `ev100` counts also when the picture's camera is the scene's. useCameraOf turns both of these off. */
  bool forceEv100 = false;
  /**
   * Whose lights: "auto" (the scene's when it has a visible light of the kit `render`, else these settings'),
   * "scene", "settings" or "inspection". The scene's are photometric and pre-exposed by `ev100`, and `exposure` isn't
   * used. "inspection" is for looking at shapes: an even white environment and a light from the camera, without
   * shadows, in relative units like the settings' (so `exposure` applies).
   */
  litestl::util::string lightsFrom = "auto";
  /**
   * Whose camera: "auto" (the scene's when it has one, else these settings'), "scene" (an error without one) or
   * "settings". The scene's camera's EV100 then replaces `ev100`. lookFrom sets "settings".
   */
  litestl::util::string cameraFrom = "auto";
  /** "aces", "reinhard", or "plain": the exposed color clipped to 1, so a color comes back as it was given. */
  litestl::util::string toneMap = "aces";
  /** Samples a pixel in the main pass: 1 or 4. With accumulate above 1, the main pass has one. */
  int32_t samples = 4;
  /**
   * Samples averaged into the picture (stage 5), from 1 to 4096: each moves the picture by less than a pixel and
   * turns AO's directions, which smooths edges, lines and AO. It replaces `samples`, and costs about one frame a
   * sample. The shadows of lights with a size, and of a sun with an angle, are soft only with it (stage 6c). Ids, depth,
   * normals and face numbers are the same for any value. 1 is the ordinary frame.
   */
  int32_t accumulate = 1;
  /** A point light's shadow cube has faces this many texels square, from 128 to 2048. Larger is sharper and slower;
   * a warning says when small parts need more. */
  int32_t pointShadowSize = 512;

  /** Outputs: each is made when its path is given or it's asked for here (to read from the result). */
  litestl::util::string displayPath;
  /**
   * The picture's linear radiance before `exposure`, the tone map, the lines and the sharpening, as a Radiance `.hdr`
   * (stage 6d). Under the scene's lights the values are nits already multiplied by the exposure of result.ev100;
   * result.hdrToNits turns them back. Under the settings' or inspection lights they are in those lights' relative
   * units. A `.hdr` file stores no alpha, so with `transparent` forgedcc writes a black background and adds a
   * warning.
   */
  litestl::util::string hdrPath;
  litestl::util::string depthPath;
  litestl::util::string normalPath;
  /** Raw little-endian uint32, rows from the top. */
  litestl::util::string idPath;
  /** The raw ids as a PNG, the low 24 bits as RGB: dark and hard to tell apart. For people, idColorsPath is better.
   */
  litestl::util::string idPngPath;
  /** The ids as a PNG, each in a color of its own (result.idColor, result.legend); the background is black. */
  litestl::util::string idColorsPath;
  /** The depth as a grey PNG: near light, far dark, the background transparent. result.depthPngNear and
   * depthPngFar are the depths of white and black. */
  litestl::util::string depthPngPath;
  bool depth = false;
  bool ids = false;
  /** Keep the world normals, for result.normalAt. */
  bool normals = false;
  /** Keep each pixel's face, for result.faceAt, and which copy it shows, for result.instanceAt. Turns the ids on too. */
  bool faces = false;
  /** The faces as a PNG, each face of each object in a color of its own; the background is black. */
  litestl::util::string faceColorsPath;

  /** Looks from (@p ex, @p ey, @p ez) at (@p tx, @p ty, @p tz), with z up; turns frameAll off and uses these
   * settings' camera over the scene's. */
  void lookFrom(double ex, double ey, double ez, double tx, double ty, double tz)
  {
    eye = litestl::math::double3(ex, ey, ez);
    target = litestl::math::double3(tx, ty, tz);
    frameAll = false;
    cameraFrom = "settings";
  }

  /**
   * Takes the camera @p r was rendered with, and its EV100, so that the next render has the same view: the eye,
   * target, up, projection, field of view, height and clip planes. Sets cameraFrom to "settings" and frameAll to
   * false. An error when @p r has no camera (its render failed).
   */
  coredcc::Status useCameraOf(const RenderResult &r);

  /**
   * Turns the cut on, with the plane at @p at across the axis that the view @p side looks along, and leaves out what is
   * in front of it there: cutAt("front", 0.5) leaves out y below 0.5, so the view `front` looks straight at the cut.
   * @p side is front, back, left, right, top or bottom; anything else is an error and changes nothing.
   */
  coredcc::Status cutAt(const litestl::util::string &side, double at);

  /** Leaves @p object (pointer text) out of this render: the picture, the ids, the framing and the shadows. */
  void hide(const litestl::util::string &object)
  {
    hidden.append(object);
  }
  /** Draws only the objects isolated so far, @p object among them. */
  void isolate(const litestl::util::string &object)
  {
    isolated.append(object);
  }
  /**
   * Sets several fields at once, and nothing else:
   * - "inspect", for looking at a part's shape: ao, outline, cavity, faces and ids on, toneMap "plain" and
   *   lightsFrom "inspection". Give idColorsPath or faceColorsPath yourself for their pictures.
   * - "studio", for a picture to show: ao on, light sharpening (sharpen.on, strength 0.3), scattering (scatter.on),
   *   bouncedLight.on, and environmentShadows, for a scene too large for bounced light: it needs accumulate above 1.
   *   For scenes without lights also a light: environmentColor 0.3, and sunDirection (0.45, 0.7, -0.9), from the front
   *   left. To use others, set them after.
   * Any other name is an error.
   */
  coredcc::Status usePreset(const litestl::util::string &name);

  /** Undoes hide and isolate. */
  void showAll()
  {
    hidden.clear();
    isolated.clear();
  }
  /* Not for scripts: environmentShadows came from a preset, so a single frame needs no note that it does nothing. */
  bool environmentShadowsFromPreset = false;
  /* Not for scripts: what hide and isolate gathered. */
  litestl::util::Vector<litestl::util::string> hidden, isolated;

  /* Not for scripts: the exact camera frame useCameraOf copied, used while eye, target and up are still the ones it
   * set (render/view.h, lookAt, can differ from it in its last bits). Column by column. */
  bool hasExactCamera = false;
  double exactCamera[16] = {};
  litestl::math::double3 exactEye, exactTarget, exactUp;

  static const litestl::binding::types::Struct<RenderSettings> *defineBindings();
};

/**
 * Checks @p s, and gives the renderer's frame settings from it. A returned error describes the problem and tells the
 * caller how to fix it. The lights, the camera and the exposure are filled in later, from the document.
 */
coredcc::Status toFrameSettings(const RenderSettings &s, render::FrameSettings *fs);

} // namespace forgedcc
