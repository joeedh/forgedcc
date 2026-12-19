#pragma once

/** \file
 * The kit `render`: neutral material, light and camera blocks (forgedcc's C3,
 * docs/plans/2026-12-03-c3-neutral-blocks.md).
 *
 * It needs only coredcc, so any host can load it: forgedcc reads its blocks into its renderer, and an
 * Unreal host would map them to its own types. Nothing here may include forgedcc or UberTopo headers
 * (a test scans for it).
 *
 * A host loads it with `rt.kits().add(renderkit::kit())`, and adds the collections to its root struct
 * with `addRootMembers` before registering the root.
 */

#include "coredcc/api/struct.h"
#include "coredcc/base/kit.h"
#include "coredcc/graph/payload.h"
#include "coredcc/lib/bag_refs.h"
#include "coredcc/lib/block_io.h"
#include "coredcc/lib/library.h"

namespace renderkit {

inline constexpr const char *kKitId = "render";
inline constexpr const char *kClient = "render";

inline constexpr const char *kMaterialType = "render.Material";
inline constexpr const char *kMaterialStruct = "render.Material";
inline constexpr const char *kNewMaterialCommand = "render.material.new";
inline constexpr const char *kMaterialSlotType = "render.MaterialSlot";
inline constexpr const char *kMaterialSlotStruct = "render.MaterialSlot";
inline constexpr const char *kAssignMaterialCommand = "render.material.assign";
inline constexpr const char *kObjectShadowsType = "render.ObjectShadows";
inline constexpr const char *kObjectShadowsStruct = "render.ObjectShadows";
inline constexpr const char *kSetCastShadowsCommand = "render.object.setCastShadows";
inline constexpr const char *kLightType = "render.Light";
inline constexpr const char *kLightStruct = "render.Light";
inline constexpr const char *kNewLightObjectCommand = "render.light.newObject";
inline constexpr const char *kLookAtCommand = "render.lookAt";
inline constexpr const char *kCameraType = "render.Camera";
inline constexpr const char *kCameraStruct = "render.Camera";
inline constexpr const char *kSceneViewType = "render.SceneView";
inline constexpr const char *kSceneViewStruct = "render.SceneView";
inline constexpr const char *kNewCameraObjectCommand = "render.camera.newObject";
inline constexpr const char *kSetCameraCommand = "render.scene.setCamera";
/** The kind of a shading network: a coredcc graph that a host compiles, never evaluates (C4). */
inline constexpr const char *kShaderKind = "render.shader";
inline constexpr const char *kClosureType = "render.Closure";
/* The shader node types (C4 §2). */
inline constexpr const char *kShaderOutputNode = "render.shader.output";
inline constexpr const char *kShaderPrincipledNode = "render.shader.principled";
inline constexpr const char *kShaderMixNode = "render.shader.mixShader";
inline constexpr const char *kShaderMathNode = "render.shader.math";
inline constexpr const char *kShaderVectorMathNode = "render.shader.vectorMath";
inline constexpr const char *kShaderMixColorNode = "render.shader.mixColor";
inline constexpr const char *kShaderColorRampNode = "render.shader.colorRamp";
inline constexpr const char *kShaderGeometryNode = "render.shader.geometry";
inline constexpr const char *kShaderNoiseNode = "render.shader.noise";
inline constexpr const char *kShaderValueNode = "render.shader.value";
inline constexpr const char *kShaderRgbNode = "render.shader.rgb";
/** A Color Ramp's most stops. */
inline constexpr int kMaxRampStops = 32;
inline constexpr const char *kNewNetworkCommand = "render.material.newNetwork";
inline constexpr const char *kSetActiveOutputCommand = "render.shader.setActiveOutput";

/**
 * A material's values: the metallic-roughness core that glTF, Unreal and forgedcc's renderer share.
 * Colors are linear. Emission is luminance in nits: `emission * emissionStrength`.
 */
struct Material {
  float baseColor[3] = {0.8f, 0.8f, 0.8f};
  /** 0 to 1. */
  float metallic = 0.0f;
  /** 0 to 1, perceptual. */
  float roughness = 0.5f;
  float emission[3] = {1.0f, 1.0f, 1.0f};
  /** Nits, 0 and up. Emission is off at 0. */
  float emissionStrength = 0.0f;
  /**
   * The cell `network`: the shading network the material is drawn with, a graph of kind kShaderKind. Empty means
   * the values above. Read it with materialNetwork(); the datapath member writes it.
   */
  coredcc::BagRefs refs{coredcc::RefKind::OptStrong};

  /** Entries a file had that this build doesn't know: kept and written back. */
  litestl::util::Vector<coredcc::BlockEntry> unread;
};

/**
 * An attachment on an object, or on object data: the material it is drawn with. The reference is OptStrong, so it
 * reads empty while the material is deleted and comes back with an undo. One material per slot until per-face
 * materials (the plan's §3.4).
 */
struct MaterialSlot {
  coredcc::RefCell material{coredcc::RefKind::OptStrong};
};

/**
 * An attachment on an object: false leaves it out of every light's shadows, the sun's too; it still receives them.
 * An object without one casts. Set it with `render.object.setCastShadows`.
 */
struct ObjectShadows {
  bool castShadows = true;
};

enum class LightKind : int32_t { Sun = 0, Point = 1, Environment = 2 };

/**
 * A light, as object data: its object places it. Photometric (the plan's §3.2): a sun's strength is its
 * illuminance in lux, a point's its luminous intensity in candela, an environment's its luminance in nits. Each
 * kind has a member of its own, so changing the kind keeps the other two. A sun shines along its object's −z; a
 * point sits at its object's origin; an environment is everywhere and ignores its object's transform.
 *
 * Payload version 2 (stage 6a of docs/plans/2026-12-17-renderer-pipeline-implementation.md). Version 1 had one
 * `intensity` for every kind; reading it puts that value into the member for the light's kind. Scripts still
 * read and write `intensity`, a member without storage that stands for the kind's own.
 */
struct Light {
  int32_t kind = int32_t(LightKind::Point);
  /** Linear, 0 to 1. */
  float color[3] = {1.0f, 1.0f, 1.0f};
  /** A sun's, in lux. 0 and up. */
  float illuminance = 100000.0f;
  /** A point light's, in candela. 0 and up. */
  float luminousIntensity = 1000.0f;
  /** An environment's, in nits (cd/m²). 0 and up. */
  float luminance = 5000.0f;
  /** Whether things in its light cast shadows: a sun or a point light, in forgedcc's renderer. */
  bool castShadows = true;
  /** An environment only: an equirectangular `.hdr`; empty means a constant color. */
  litestl::util::string image;

  litestl::util::Vector<coredcc::BlockEntry> unread;
};

enum class CameraProjection : int32_t { Perspective = 0, Orthographic = 1 };

/**
 * A camera, as object data. It looks down its object's −z with +y up, as glTF's does; its frame is the object's
 * world position and rotation (no scale). The picture's aspect is the render's.
 */
struct Camera {
  int32_t projection = int32_t(CameraProjection::Perspective);
  /** Vertical, in radians: 1° to 179°. */
  float fieldOfView = 0.8f;
  /** An orthographic view's height, in scene units. */
  float orthographicHeight = 10.0f;
  float nearClip = 0.1f;
  float farClip = 1000.0f;
  /** EV100: 15 is daylight; each step down doubles the brightness. */
  float exposure = 15.0f;

  litestl::util::Vector<coredcc::BlockEntry> unread;
};

/** The scene's camera: an attachment on the scene block. */
struct SceneView {
  /** An object whose data is a render.Camera; may be empty. */
  coredcc::RefCell camera{coredcc::RefKind::OptStrong};
};

/** The member that holds a light's strength for its kind: illuminance, luminousIntensity or luminance. */
float lightIntensity(const Light &light);

/** The kit's manifest. */
coredcc::KitDef kit();

/** Adds `materials` (by name) to a host's root struct. Call before registering the root. */
void addRootMembers(coredcc::ApiStruct &root);

/** The material of a Live block of type render.Material, or null for any other block. */
const Material *materialOf(const coredcc::Library &lib, coredcc::BlockHandle h);

/** What materialNetwork() found. */
enum class NetworkState {
  /** The material has no network: draw its values. */
  None,
  /** A Live graph of kind kShaderKind. */
  Network,
  /** A graph of another kind, or a block that isn't a graph: draw the values, and say so. */
  WrongKind,
};

/** The network of material block @p material (a null handle unless the state is Network). */
coredcc::BlockHandle materialNetwork(const coredcc::Library &lib, coredcc::BlockHandle material,
                                     NetworkState *state = nullptr);

/** A closure, a shading network's surface: it has no value of its own, and links only to a closure (C4). */
struct Closure {};

/** The camera of a Live block of type render.Camera, or null for any other block. */
const Camera *cameraOf(const coredcc::Library &lib, coredcc::BlockHandle h);

/**
 * The scene's camera object, as its SceneView names it: null without one, or when the object isn't Live. Whether
 * its data is a camera, and whether it is in the scene, is the reader's to check (it may have changed since).
 */
coredcc::BlockHandle sceneCamera(const coredcc::Library &lib, coredcc::BlockHandle scene);

/** The light of a Live block of type render.Light, or null for any other block. */
const Light *lightOf(const coredcc::Library &lib, coredcc::BlockHandle h);

/**
 * The material block an object is drawn with: its own slot's, else its data block's (`data` may be null), else a
 * null handle, which means the host's default. A slot whose material was deleted counts as empty.
 */
coredcc::BlockHandle assignedMaterial(const coredcc::Library &lib, coredcc::BlockHandle object,
                                      coredcc::BlockHandle data);

/** Whether an object casts shadows: true unless its render.ObjectShadows says otherwise. */
bool castsShadows(const coredcc::Library &lib, coredcc::BlockHandle object);

} // namespace renderkit

template <> struct coredcc::PayloadTraits<renderkit::Closure> {
  static constexpr const char *name = "render.Closure";
};
