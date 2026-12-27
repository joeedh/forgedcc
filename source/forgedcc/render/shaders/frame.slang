// The data a frame hands its shaders (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md). The C++
// mirrors are in render/gpu_data.h; their sizes are checked there. Positions are relative to the
// camera's origin. Matrices are stored row by row and applied as mul(M, v).
module frame;

public static const uint kMaxPointLights = 16;
public static const uint kSunQuarters = 4;

// LightData's position.w.
public static const float kLightPoint = 0.0;
public static const float kLightRectangle = 1.0;
public static const float kLightDisc = 2.0;
public static const float kLightSphere = 3.0;

// A light (render/gpu_data.h, GpuLight, says what each field holds in full).
public struct LightData
{
    public float4 position;     // xyz, relative to the camera's origin; w: kLightPoint or another shape
    public float4 radiance;     // rgb: candela, or nits for a light with a size; w: its cube, or -1 for no shadow
    public float4 right;        // half its width; a spot: its direction; w: a spot's inner cosine, -1 for none
    public float4 up;           // half its height; a sphere: x its radius, y and z soft.slang's; w: a spot's outer cosine, -2 for none
    public float4 toShadow[3];  // the cube's matrix M by rows; w: near, 2 / (N k), 1 / (N k)
    public float4 shadowOrigin; // the cube's origin, relative to the camera's: the centre, or the sample's point; w: 2 / N
};

// Group 0, binding 0: the view and its lights.
public struct ViewData
{
    public float4x4 viewProj;    // relative world to clip, reversed depth
    public float4x4 invViewProj; // clip to relative world
    public float4 eye;           // xyz, relative to the camera's origin
    public float4 forward;       // xyz: the camera's view direction, unit
    public float4x4 shadowViewProj; // relative world to the sun's shadow map, reversed depth
    public float4 shadow;        // x: 1 when the sun is shadowed; y: a texel's width in the map's uv;
                                 // z: 1 / the samples, in a frame with soft shadows (stage 6c);
                                 // w: 0, or with the map split into quarters a quarter's share of its side
    public float4 sunToward;     // xyz towards the sun, unit
    public float4 sunRadiance;   // rgb: color times intensity
    public float4 environment;   // x: the environment's intensity; y: the prefiltered cube's last level; zw: with
                                 // bounced light, how far the sample shifts the picture, in pixels
    public float4 irradiance[9]; // rgb: the irradiance's harmonics times the intensity (render/environment.h);
                                 // [0].w and [1].w: with bounced light, the picture's width and height
    public uint4 counts;         // x: point lights
    public LightData points[kMaxPointLights];
    public float4 origin;        // xyz: the camera's origin in the world, which positions here are relative to
    public float4 shading;       // x: the materials' exposure; yzw: the luminance weights over their sum
    public float4 ao;            // x: the radius in scene units; y: the strength; z: 1 when on; w: the sample's turn
    public float4 aoSize;        // xy: the AO texture's width and height in use; zw: one over the texture's
    public float4x4 environmentViewProj; // stage 7: relative world to the map of environmentToward, reversed depth
    public float4 environmentToward;     // xyz: the sample's direction into the environment, unit; w: 1 with a map
    public float4 environmentLight;      // rgb: the irradiance on a surface facing it, the intensity included
    public float4 scatter;      // x: 1 when the main pass leaves out the light that scatters; y: 1 for the base
                                // color after the blur; z: the sample's offset of the blur's radii; w: its turn
    public float4 scatterPixel; // x, y: a pixel's height at linear depth z is x z + y; z: the taps; w: offsets by pixel
    public float4x4 sunQuarters[kSunQuarters]; // relative world to each quarter of the sun's map, nearest first
};

// AO's texels (half size) whose linear depth differs from the point's by more than this fraction are left out, by the
// blur and by the main pass's upsampling (docs/renderer/frame.md).
public static const float kAoDepthTolerance = 0.02;

// Group 2, binding 0: one per object, indexed by the instance index (firstInstance is the slot).
public struct ObjectData
{
    public float4x4 model;             // local to relative world
    public float4x4 normalMatrix;      // the inverse transpose of model's 3×3. For a clump whose copies are shaded in the
                                       // object's space, [3][3] is 1 and the last column the clump's centre there
    public float4 baseColorMetallic;
    public float4 emissionRoughness;
    public uint4 id;                   // x: the object's id; y: its material's first float4 in materialValues;
                                       // z: 1 when the fixed material scatters, its row (d, w) at y;
                                       // w: 0, or for a clump of copies 1 + the place of its first transform
};

// The instance index is the slot of an object's data times this, plus the copy (render/world.h, kMaxClumpCopies).
public static const uint kCopiesPerSlot = 256;

// One copy's transform (render/world.h, RenderPlacements::rows): its mesh's space to its clump's, by rows.
public struct CopyData
{
    public float4 x;
    public float4 y;
    public float4 z;
};

// Whether a slot's copies have the object's space for patterns, not their mesh's (RenderPlacements::Group::objectSpace).
public bool copiesInObjectSpace(ObjectData o)
{
    return o.id.w != 0 && o.normalMatrix[3][3] != 0.0;
}

// The place of a copy's transform; only for a slot whose id.w isn't 0.
public uint copyTransformAt(ObjectData o, uint copy)
{
    return o.id.w - 1 + copy;
}

public float3 placeCopy(CopyData c, float3 p)
{
    float4 q = float4(p, 1.0);
    return float3(dot(c.x, q), dot(c.y, q), dot(c.z, q));
}

// @p n through the cofactors of the copy's 3×3, which carry normals also where it flattens. For a mirrored copy they
// point the other way, which its slot's normal matrix undoes. The largest element is made 1 first, so that small copies
// keep their digits; it is the same for all of a copy's vertices, so normals between them stay as an object's.
public float3 turnCopyNormal(CopyData c, float3 n)
{
    float3 most = max(abs(c.x.xyz), max(abs(c.y.xyz), abs(c.z.xyz)));
    float k = 1.0 / max(max(most.x, max(most.y, most.z)), 1e-30);
    float3 a = c.x.xyz * k;
    float3 b = c.y.xyz * k;
    float3 d = c.z.xyz * k;
    return float3(dot(cross(b, d), n), dot(cross(d, a), n), dot(cross(a, b), n));
}
