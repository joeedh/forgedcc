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
 * Ambient occlusion, RenderSettings::ao (stage 3a of docs/plans/2026-12-17-renderer-pipeline-implementation.md): it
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
  double environmentIntensity = 1.0;

  /** Multiplies the picture after it is lit, in the settings' relative light units (as in C2). */
  double exposure = 1.0;
  /**
   * The exposure, as EV100, for photometric values from the document: an emissive material's nits (C3). 15 is a
   * sunny day. They are multiplied by `1 / (1.2 · 2^ev100)` before they reach the GPU.
   */
  double ev100 = 15.0;
  /**
   * Whose lights: "auto" (the scene's when it has a visible light of the kit `render`, else these settings'),
   * "scene" or "settings". The scene's are photometric and pre-exposed by `ev100`, and `exposure` isn't used.
   */
  litestl::util::string lightsFrom = "auto";
  /**
   * Whose camera: "auto" (the scene's when it has one, else these settings'), "scene" (an error without one) or
   * "settings". The scene's camera's EV100 then replaces `ev100`. lookFrom sets "settings".
   */
  litestl::util::string cameraFrom = "auto";
  /** "aces" or "reinhard". */
  litestl::util::string toneMap = "aces";
  /** 1 or 4. */
  int32_t samples = 4;

  /** Outputs: each is made when its path is given or it's asked for here (to read from the result). */
  litestl::util::string displayPath;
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
  /** Keep each pixel's face, for result.faceAt (stage 3b). Turns the ids on too. */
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
  /** Undoes hide and isolate. */
  void showAll()
  {
    hidden.clear();
    isolated.clear();
  }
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
 * Checks @p s, and gives the renderer's frame settings from it. An error says what is wrong and what to do. The
 * lights, the camera and the exposure are filled in later, from the document.
 */
coredcc::Status toFrameSettings(const RenderSettings &s, render::FrameSettings *fs);

} // namespace forgedcc
