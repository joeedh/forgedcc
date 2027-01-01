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

#include "litestl/util/string.h"
#include "litestl/util/vector.h"

#include <string_view>

namespace renderkit {

inline constexpr const char *kKitId = "render";
inline constexpr const char *kClient = "render";

inline constexpr const char *kMaterialType = "render.Material";
inline constexpr const char *kMaterialStruct = "render.Material";
inline constexpr const char *kNewMaterialCommand = "render.material.new";
inline constexpr const char *kMaterialSlotType = "render.MaterialSlot";
inline constexpr const char *kMaterialSlotStruct = "render.MaterialSlot";
inline constexpr const char *kNamedMaterialStruct = "render.NamedMaterial";
inline constexpr const char *kAssignMaterialCommand = "render.material.assign";
inline constexpr const char *kObjectShadowsType = "render.ObjectShadows";
inline constexpr const char *kObjectShadowsStruct = "render.ObjectShadows";
inline constexpr const char *kSetCastShadowsCommand = "render.object.setCastShadows";
inline constexpr const char *kSmoothNormalsType = "render.SmoothNormals";
inline constexpr const char *kSmoothNormalsStruct = "render.SmoothNormals";
inline constexpr const char *kSetSmoothNormalsCommand = "render.object.setSmoothNormals";
inline constexpr const char *kImageType = "render.Image";
inline constexpr const char *kImageStruct = "render.Image";
inline constexpr const char *kOpenImageCommand = "render.image.open";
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
inline constexpr const char *kShaderUvMapNode = "render.shader.uvMap";
inline constexpr const char *kShaderImageTextureNode = "render.shader.imageTexture";
inline constexpr const char *kShaderNormalMapNode = "render.shader.normalMap";
inline constexpr const char *kShaderBumpNode = "render.shader.bump";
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
  /** 0 to 1: the share of the diffuse light that scatters under the surface. 0 is off. */
  float subsurface = 0.0f;
  /** How far light scatters in each color channel, as a multiple of subsurfaceScale. 0 and up. */
  float subsurfaceRadius[3] = {1.0f, 0.2f, 0.1f};
  /** Metres, 0 and up: subsurfaceRadius times this is each channel's mean free path. */
  float subsurfaceScale = 0.05f;
  /**
   * The cell `network`: the shading network the material is drawn with, a graph of kind kShaderKind. Empty means
   * the values above. Read it with materialNetwork(); the datapath member writes it.
   */
  coredcc::BagRefs refs{coredcc::RefKind::OptStrong};

  /** Entries a file had that this build doesn't know: kept and written back. */
  litestl::util::Vector<coredcc::BlockEntry> unread;
};

/** What an image file's numbers mean. */
enum class ImageColorSpace : int32_t {
  /** Colors with the sRGB curve and primaries. */
  Srgb = 0,
  /** Linear Rec. 709. */
  Linear = 1,
  /** Not colors: roughness, masks. Used as they are. */
  Data = 2,
};

/** An image file (C4b): where it is, not its pixels. A host reads it when it draws. */
struct Image {
  /** UTF-8. A relative path starts at the folder the host is given for images. */
  litestl::util::string path;
  int32_t colorSpace = int32_t(ImageColorSpace::Srgb);

  litestl::util::Vector<coredcc::BlockEntry> unread;
};

/** The material for the parts of a mesh with one name, such as `brick`. */
struct NamedMaterial {
  litestl::util::string name;
  coredcc::RefCell material{coredcc::RefKind::OptStrong};
};

/**
 * An attachment on an object, or on object data: the materials it is drawn with. Every reference is OptStrong, so it
 * reads empty while its material is deleted and comes back with an undo. materialForName says which one a part gets.
 *
 * Payload version 2, which added `named`: an older file reads as a slot without pairs. Set it with
 * `render.material.assign`.
 */
struct MaterialSlot {
  /** For the parts that find no material by their name, and those without a name. */
  coredcc::RefCell material{coredcc::RefKind::OptStrong};
  /** In the order of the names' bytes, each name once and none empty. */
  litestl::util::Vector<NamedMaterial> named;
};

/**
 * An attachment on an object: false leaves it out of every light's shadows, the sun's too; it still receives them.
 * An object without one casts. Set it with `render.object.setCastShadows`.
 */
struct ObjectShadows {
  bool castShadows = true;
};

/** The angle limit when none is given: 25 degrees, in radians. */
inline constexpr float kSmoothNormalsAngle = 0.436332313f;

/**
 * An attachment on an object: its faces that meet at up to `angle` radians are shaded as one smooth surface, with normals
 * averaged where they meet. An object without one is drawn flat. Set it with `render.object.setSmoothNormals`.
 */
struct SmoothNormals {
  float angle = kSmoothNormalsAngle;
};

enum class LightKind : int32_t { Sun = 0, Point = 1, Environment = 2, Area = 3, Spot = 4 };
/** Which member says how bright an area light is. */
enum class BrightnessIn : int32_t { Candela = 0, Nits = 1 };
enum class AreaShape : int32_t { Rectangle = 0, Disc = 1 };

/**
 * A light, as object data: its object places it. Photometric (the plan's §3.2): a sun's strength is its
 * illuminance in lux, a point's and a spot's its luminous intensity in candela, an environment's its luminance in
 * nits. An area light's is one of the last two, as `brightnessIn` says: candela, straight ahead, are nits times the
 * light's area in m² (lightArea), and changing `brightnessIn` converts, so the light stays as bright. Changing the
 * kind keeps every member.
 *
 * A sun, an area light and a spot shine along their object's −z; a point, a spot and an area light's centre are at
 * the object's origin, and an area light's width and height go along its x and y. An environment is everywhere and
 * ignores its object's transform. Sizes are lengths in the scene, which the object's scale doesn't change.
 *
 * Payload version 3 (docs/renderer/lights.md), which added the area
 * lights, the spots and the sizes: an older file gets their defaults. Version 1 had one `intensity` for every kind;
 * reading it puts that value into the member for the light's kind. Scripts still read and write `intensity`, a
 * member without storage that stands for the one that counts.
 */
struct Light {
  int32_t kind = int32_t(LightKind::Point);
  /** Linear, 0 to 1. */
  float color[3] = {1.0f, 1.0f, 1.0f};
  /** A sun's, in lux. 0 and up. */
  float illuminance = 100000.0f;
  /** A point light's, a spot's and, with brightnessIn Candela, an area light's: candela. 0 and up. */
  float luminousIntensity = 1000.0f;
  /** An environment's and, with brightnessIn Nits, an area light's: nits (cd/m²). 0 and up. */
  float luminance = 5000.0f;
  /** Whether things in its light cast shadows: every kind but an environment, in forgedcc's renderer. */
  bool castShadows = true;
  /** An environment only: an equirectangular `.hdr`; empty means a constant color. */
  litestl::util::string image;

  /** An area light's: which of luminousIntensity and luminance counts. */
  int32_t brightnessIn = int32_t(BrightnessIn::Candela);
  int32_t shape = int32_t(AreaShape::Rectangle);
  /** An area light's sides; a disc's diameter is its width. */
  float width = 1.0f;
  float height = 1.0f;
  /** Used by point and spot lights. A radius above 0 makes the light a sphere that emits from its whole surface. */
  float radius = 0.0f;
  /** A spot's whole cone, in radians, up to π, and the share of it, from the edge inwards, where the light fades. */
  float spotAngle = 0.8f;
  float spotBlend = 0.15f;
  /** A sun's width in the sky, in radians, up to 0.17 (10°). */
  float angle = 0.0f;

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

/** The member that holds a light's strength for its kind (and brightnessIn): illuminance, luminousIntensity or
 * luminance. */
float lightIntensity(const Light &light);
/** An area light's area in m², from its shape, width and height. Coredcc stores lengths in metres whatever unit the
 * scene shows them in, so no scene is needed. */
double lightArea(const Light &light);

/** The kit's manifest. */
coredcc::KitDef kit();

/** Adds `materials` (by name) to a host's root struct. Call before registering the root. */
void addRootMembers(coredcc::ApiStruct &root);

/** The image of a Live render.Image block; null for any other handle. */
const Image *imageOf(const coredcc::Library &lib, coredcc::BlockHandle h);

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

/** The slot of an object or of its data; null without one, or for a null handle. */
const MaterialSlot *materialSlotOf(const coredcc::Library &lib, coredcc::BlockHandle h);

/**
 * The document's Live materials by name, built once for many questions. It doesn't follow the document: build it
 * again after a material was made, renamed, deleted or brought back.
 */
class MaterialsByName {
public:
  explicit MaterialsByName(const coredcc::Library &lib);
  /** The material called exactly @p name, if one alone is; `several` says whether more than one is. An empty name
   * finds nothing. */
  coredcc::BlockHandle find(std::string_view name, bool *several = nullptr) const;
  /** How many materials are called exactly @p name. */
  int count(std::string_view name) const;

private:
  struct Entry {
    litestl::util::string name;
    coredcc::BlockHandle material;
  };
  litestl::util::Vector<Entry> entries_; /* sorted by name */
};

/** Where a material came from: the steps of materialForName, in their order. */
enum class MaterialFrom : int32_t {
  /** The object's slot has it for the name. */
  ObjectPair,
  /** The data's slot has it for the name. */
  DataPair,
  /** No other material in the document has this name. */
  Name,
  /** The object's single material. */
  Object,
  /** The data's single material. */
  Data,
  /** Nothing was found: the host's default. */
  None,
};

struct FoundMaterial {
  /** Null for MaterialFrom::None. */
  coredcc::BlockHandle material;
  MaterialFrom from = MaterialFrom::None;
  /** Neither slot has one for the name, and more than one material is called that, so none was taken by its name. */
  bool several = false;
};

/**
 * The material for the parts of an object's mesh called @p name: the first of MaterialFrom's steps that gives a Live
 * material. Parts without a name (an empty @p name) start at the object's single material, so they get what
 * assignedMaterial gives. `data` may be null.
 */
FoundMaterial materialForName(const coredcc::Library &lib, coredcc::BlockHandle object, coredcc::BlockHandle data,
                              std::string_view name, const MaterialsByName &byName);

/** Whether an object casts shadows: true unless its render.ObjectShadows says otherwise. */
bool castsShadows(const coredcc::Library &lib, coredcc::BlockHandle object);

/** The angle limit of an object's render.SmoothNormals in radians, at most pi; 0 without one, which is flat. */
float smoothNormalsAngle(const coredcc::Library &lib, coredcc::BlockHandle object);

} // namespace renderkit

template <> struct coredcc::PayloadTraits<renderkit::Closure> {
  static constexpr const char *name = "render.Closure";
};
