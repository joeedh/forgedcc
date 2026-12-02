#include "networks.h"

#include <cstdio>

namespace s2 {

using litestl::util::string;
using litestl::util::Vector;

namespace {

/* What every network module starts with: its inputs and a full-screen vertex stage. */
const char *kPrologue = R"(import nodes;
import pbr;

ParameterBlock<Camera> camera;
ParameterBlock<Lights> lights;

struct NetworkInputs
{
    ColorRamp ramp;
    float4 constants;
    Texture2D image;
    SamplerState imageSampler;
};
ParameterBlock<NetworkInputs> network;

struct VertexOut
{
    float4 position : SV_Position;
    float2 ndc : NDC;
};

[shader("vertex")]
VertexOut networkVertex(uint id : SV_VertexID)
{
    float2 p = float2(float((id << 1) & 2), float(id & 2)) * 2.0 - 1.0;
    VertexOut o;
    o.position = float4(p, 0.0, 1.0);
    o.ndc = p;
    return o;
}

[shader("fragment")]
float4 networkFragment(VertexOut i) : SV_Target
{
    float4 nearW = mul(camera.invViewProj, float4(i.ndc, 0.0, 1.0));
    float4 farW = mul(camera.invViewProj, float4(i.ndc, 1.0, 1.0));
    float3 origin = nearW.xyz / nearW.w;
    float3 dir = normalize(farW.xyz / farW.w - origin);
    Hit hit = traceScene(origin, dir);
    float3 v = -dir;
    float2 uv = planarUv(hit.position, 2.0);
    float4 k = network.constants;
)";

/* Shades with the network's output; a miss is black, chosen at the end, not returned early. */
const char *kEpilogue = R"(
    Material m;
    m.baseColor = surface.baseColor;
    m.metallic = surface.metallic;
    m.roughness = surface.roughness;
    m.padding = float3(0.0);
    float3 radiance = shade(lights, m, camera.position, hit.position, hit.normal);
    float3 color = select(hit.found, toneMap(radiance, camera.exposure), float3(0.0));
    return float4(color, 1.0);
}
)";

/** A tiny deterministic generator, so the networks are the same in every run. */
struct Rng {
  uint64_t s;
  uint32_t below(uint32_t n)
  {
    s = s * 6364136223846793005ull + 1442695040888963407ull;
    return uint32_t((s >> 33) % n);
  }
};

string line(const char *format, int a = 0, int b = 0, int c = 0)
{
  char buf[256];
  snprintf(buf, sizeof(buf), format, a, b, c);
  return string("    ") + buf + "\n";
}

/* A scalar chain of `depth` math nodes over uv and the constants; returns the last variable. */
string scalarChain(string &body, Rng &rng, int depth, int &next)
{
  body += line("float s%d = mathMultiply(uv.x + uv.y, k.x);", next);
  int last = next++;
  for (int d = 0; d < depth; d++) {
    switch (rng.below(4)) {
      case 0:
        body += line("float s%d = mathSine(s%d);", next, last);
        break;
      case 1:
        body += line("float s%d = mathAdd(s%d, k.y);", next, last);
        break;
      case 2:
        body += line("float s%d = mathPower(abs(s%d), k.z + 1.0);", next, last);
        break;
      default:
        body += line("float s%d = mathMultiply(s%d, fresnelFactor(hit.normal, v, 5.0));", next, last);
        break;
    }
    last = next++;
  }
  char name[16];
  snprintf(name, sizeof(name), "s%d", last);
  return string(name);
}

NetworkSource assemble(const char *name, const string &body)
{
  return NetworkSource{string(name), string(kPrologue) + body.c_str() + kEpilogue};
}

} // namespace

Vector<NetworkSource> generatedNetworks()
{
  Vector<NetworkSource> out;
  for (int n = 0; n < 12; n++) {
    Rng rng{uint64_t(n) * 7919 + 17};
    int next = 0;
    string body;
    const string t = scalarChain(body, rng, 1 + int(rng.below(5)), next);
    body += string("    float3 ramped = colorRamp(network.ramp, frac(") + t + "));\n";
    switch (n % 3) {
      case 0:
        body += "    float3 base = ramped;\n";
        break;
      case 1:
        body += "    float4 texel = textureSample(network.image, network.imageSampler, uv);\n";
        body += "    float3 base = mixColor(ramped, texel.rgb, k.w);\n";
        break;
      default:
        body += "    float4 texel = textureSample(network.image, network.imageSampler, uv * 0.5);\n";
        body += "    float3 base = mixColor(texel.rgb, ramped, fresnelFactor(hit.normal, v, 2.0));\n";
        break;
    }
    const string r = scalarChain(body, rng, int(rng.below(3)), next);
    body += string("    SurfaceOut surface = materialOutput(base, k.z, saturate(abs(") + r + ")));\n";
    char name[32];
    snprintf(name, sizeof(name), "net_%02d", n);
    out.append(assemble(name, body));
  }
  return out;
}

NetworkSource conditionalNetwork()
{
  const string body = R"(    float4 texel = textureSample(network.image, network.imageSampler, uv);
    float3 ramped = colorRamp(network.ramp, frac(uv.x));
    float3 base = switchColor(mathGreater(uv.y, k.x), ramped, texel.rgb);
    SurfaceOut surface = materialOutput(base, 0.0, 0.5);
)";
  return assemble("net_conditional", body);
}

NetworkSource coverageNetwork()
{
  const string body = R"(    float a = mathAdd(uv.x, k.x);
    float b = mathMultiply(a, k.y);
    float c = mathSine(b);
    float d = mathPower(abs(c), 2.0);
    float e = mathGreater(d, 0.25);
    float f = fresnelFactor(hit.normal, v, 5.0);
    float4 texel = textureSample(network.image, network.imageSampler, uv);
    float3 ramped = colorRamp(network.ramp, frac(d + f));
    float3 mixed = mixColor(ramped, texel.rgb, f);
    float3 base = switchColor(e, mixed, ramped);
    SurfaceOut surface = materialOutput(base, k.z, saturate(d + 0.1));
)";
  return assemble("net_coverage", body);
}

NetworkSource branchingNetwork()
{
  const string body = R"(    float3 base = colorRamp(network.ramp, frac(uv.x));
    if (uv.y > k.x)
    {
        base = network.image.Sample(network.imageSampler, uv).rgb;
    }
    SurfaceOut surface = materialOutput(base, 0.0, 0.5);
)";
  return assemble("net_branching", body);
}

string withNonce(const string &source, uint64_t nonce)
{
  char buf[48];
  snprintf(buf, sizeof(buf), "// nonce %llu\n", (unsigned long long)nonce);
  return string(buf) + source.c_str();
}

} // namespace s2
