/* The shader node types (C4, docs/plans/2026-12-13-c4-shading-networks.md §2): all of kind `render.shader`, with no
 * kernel. A host compiles them (forgedcc's render/network/). A plain param picks the generated code; a value param
 * and an unlinked input are numbers the program reads, so changing them never recompiles. */
#include "renderkit/renderkit.h"

#include "kit_parts.h"

#include "coredcc/graph/node_type.h"

namespace renderkit::detail {

using namespace coredcc;

namespace {

PropertyDef color(const char *name, const char *ui, double r, double g, double b, const char *description)
{
  return PropertyDef::vecProp(name, 3)
      .subtype(PropSubtype::Color)
      .range(0.0, 1.0)
      .defaultValue(PropValue::ofVec3(r, g, b))
      .uiName(ui)
      .description(description);
}

PropertyDef number(const char *name, const char *ui, double value, const char *description)
{
  return PropertyDef::floatProp(name).defaultValue(PropValue::ofFloat(value)).uiName(ui).description(description);
}

PropertyDef factor(const char *name, const char *ui, double value, const char *description)
{
  return number(name, ui, value, description).subtype(PropSubtype::Factor).range(0.0, 1.0);
}

PropertyDef vector(const char *name, const char *ui, const char *description)
{
  return PropertyDef::vecProp(name, 3).defaultValue(PropValue::ofVec3(0.0, 0.0, 0.0)).uiName(ui).description(description);
}

Status add(Runtime &rt, NodeTypeDef def)
{
  def.kind(kShaderKind);
  return rt.ext<NodeTypeRegistry>().add(std::move(def)).status();
}

PropValue stop(double position, double v)
{
  litestl::util::Vector<PropValue::Field> f;
  f.append({"position", PropValue::ofFloat(position)});
  f.append({"color", PropValue::ofVec3(v, v, v)});
  f.append({"alpha", PropValue::ofFloat(1.0)});
  return PropValue::ofStruct(std::move(f));
}

Status addSurfaceNodes(Runtime &rt)
{
  NodeTypeDef output(kShaderOutputNode);
  output.uiName("Material Output")
      .payloadInput("surface", kClosureType, "Surface")
      .valueParam(PropertyDef::boolProp("isActive")
                      .defaultValue(PropValue::ofBool(false))
                      .uiName("Active")
                      .description("Whether this output draws the material. Set it with render.shader.setActiveOutput, "
                                   "which clears it on the network's other outputs."));
  CDCC_TRY(add(rt, std::move(output)));

  /* Its defaults are render.Material's, so a new Principled node draws like a new material. */
  NodeTypeDef principled(kShaderPrincipledNode);
  principled.uiName("Principled BSDF")
      .input(color("baseColor", "Base Color", 0.8, 0.8, 0.8, "The surface's color, or a metal's tint. Linear."))
      .input(factor("metallic", "Metallic", 0.0, "0 for plastic, wood, stone or paint; 1 for bare metal."))
      .input(factor("roughness", "Roughness", 0.5, "0 is mirror-smooth; 1 is fully matte."))
      .input(color("emission", "Emission Color", 1.0, 1.0, 1.0, "The color of the light the surface gives off. Linear."))
      .input(number("emissionStrength", "Emission (nits)", 0.0, "How bright the surface glows, in nits; 0 is off.")
                 .range(0.0, 1e12)
                 .softRange(0.0, 10000.0))
      .input(factor("subsurface", "Subsurface", 0.0,
                    "How much light spreads under the surface before it leaves; 0 is off."))
      .input(PropertyDef::vecProp("subsurfaceRadius", 3)
                 .defaultValue(PropValue::ofVec3(1.0, 0.2, 0.1))
                 .range(0.0, 1e6)
                 .softRange(0.0, 10.0)
                 .uiName("Subsurface Radius")
                 .description("How far red, green and blue light spread, as multiples of Subsurface Scale."))
      .input(number("subsurfaceScale", "Subsurface Scale", 0.05, "The distance Subsurface Radius is measured in.")
                 .subtype(PropSubtype::Distance)
                 .unit(UnitFamily::Length)
                 .range(0.0, 1e6)
                 .softRange(0.0, 1.0))
      .input(vector("normal", "Normal", "Which way the surface faces for light, in the world's directions. Link a Normal Map to "
                                        "show relief. Unlinked, or without a length, the surface's own normal."))
      .output("bsdf", kClosureType, "BSDF");
  CDCC_TRY(add(rt, std::move(principled)));

  NodeTypeDef mix(kShaderMixNode);
  mix.uiName("Mix Shader")
      .input(factor("factor", "Factor", 0.5, "0 is all A, 1 is all B."))
      .payloadInput("a", kClosureType, "A")
      .payloadInput("b", kClosureType, "B")
      .output("shader", kClosureType, "Shader");
  return add(rt, std::move(mix));
}

Status addConverterNodes(Runtime &rt)
{
  NodeTypeDef math(kShaderMathNode);
  math.uiName("Math")
      .input(number("a", "A", 0.5, ""))
      .input(number("b", "B", 0.5, ""))
      .param(PropertyDef::enumProp("operation")
                 .item("ADD", 0, "Add")
                 .item("SUBTRACT", 1, "Subtract")
                 .item("MULTIPLY", 2, "Multiply")
                 .item("DIVIDE", 3, "Divide", "A over B; 0 where B is 0.")
                 .item("POWER", 4, "Power")
                 .item("MINIMUM", 5, "Minimum")
                 .item("MAXIMUM", 6, "Maximum")
                 .item("ABSOLUTE", 7, "Absolute", "Of A.")
                 .item("FLOOR", 8, "Floor", "Of A.")
                 .item("FRACTION", 9, "Fraction", "A minus its floor.")
                 .item("SINE", 10, "Sine", "Of A, in radians.")
                 .item("COSINE", 11, "Cosine", "Of A, in radians.")
                 .defaultValue(PropValue::ofEnum(0))
                 .uiName("Operation"))
      .output("value", "float", "Value");
  CDCC_TRY(add(rt, std::move(math)));

  NodeTypeDef vectorMath(kShaderVectorMathNode);
  vectorMath.uiName("Vector Math")
      .input(vector("a", "A", ""))
      .input(vector("b", "B", ""))
      .input(number("scale", "Scale", 1.0, "What Scale multiplies A by."))
      .param(PropertyDef::enumProp("operation")
                 .item("ADD", 0, "Add")
                 .item("SUBTRACT", 1, "Subtract")
                 .item("MULTIPLY", 2, "Multiply", "Component by component.")
                 .item("DIVIDE", 3, "Divide", "Component by component; 0 where B's is 0.")
                 .item("SCALE", 4, "Scale", "A times Scale.")
                 .item("DOT", 5, "Dot Product", "Gives a Value.")
                 .item("CROSS", 6, "Cross Product")
                 .item("NORMALIZE", 7, "Normalize", "A at length 1; 0 for a zero vector.")
                 .item("LENGTH", 8, "Length", "Of A. Gives a Value.")
                 .item("DISTANCE", 9, "Distance", "From A to B. Gives a Value.")
                 .defaultValue(PropValue::ofEnum(0))
                 .uiName("Operation"))
      .output("vector", "vec3", "Vector")
      .output("value", "float", "Value");
  CDCC_TRY(add(rt, std::move(vectorMath)));

  NodeTypeDef mixColor(kShaderMixColorNode);
  mixColor.uiName("Mix Color")
      .input(factor("factor", "Factor", 0.5, "0 is all A, 1 is B blended in fully."))
      .input(color("a", "A", 0.5, 0.5, 0.5, ""))
      .input(color("b", "B", 0.5, 0.5, 0.5, ""))
      .param(PropertyDef::enumProp("blend")
                 .item("MIX", 0, "Mix")
                 .item("ADD", 1, "Add")
                 .item("MULTIPLY", 2, "Multiply")
                 .item("SUBTRACT", 3, "Subtract")
                 .item("SCREEN", 4, "Screen")
                 .item("OVERLAY", 5, "Overlay")
                 .item("DARKEN", 6, "Darken")
                 .item("LIGHTEN", 7, "Lighten")
                 .defaultValue(PropValue::ofEnum(0))
                 .uiName("Blend"))
      .param(PropertyDef::boolProp("clamp")
                 .defaultValue(PropValue::ofBool(false))
                 .uiName("Clamp")
                 .description("Keeps the result between 0 and 1."))
      .output("color", "color", "Color");
  CDCC_TRY(add(rt, std::move(mixColor)));

  litestl::util::Vector<PropertyDef> stopFields;
  stopFields.append(factor("position", "Position", 0.0, "Where on the ramp, from 0 to 1."));
  stopFields.append(color("color", "Color", 0.0, 0.0, 0.0, ""));
  stopFields.append(factor("alpha", "Alpha", 1.0, ""));
  litestl::util::Vector<PropValue> stops;
  stops.append(stop(0.0, 0.0));
  stops.append(stop(1.0, 1.0));
  NodeTypeDef ramp(kShaderColorRampNode);
  ramp.uiName("Color Ramp")
      .input(factor("factor", "Factor", 0.5, "Where to read the ramp, from 0 to 1."))
      .valueParam(PropertyDef::listProp("stops", PropertyDef::structProp("stop", std::move(stopFields)))
                      .countRange(1, kMaxRampStops)
                      .defaultValue(PropValue::ofList(std::move(stops)))
                      .uiName("Stops")
                      .description("The ramp's colors and where they sit, at most 32."))
      .param(PropertyDef::enumProp("interpolation")
                 .item("LINEAR", 0, "Linear")
                 .item("CONSTANT", 1, "Constant", "Each stop's color until the next.")
                 .item("EASE", 2, "Ease", "Smooth at each stop.")
                 .defaultValue(PropValue::ofEnum(0))
                 .uiName("Interpolation"))
      .output("color", "color", "Color")
      .output("alpha", "float", "Alpha");
  return add(rt, std::move(ramp));
}

Status addInputNodes(Runtime &rt)
{
  NodeTypeDef geometry(kShaderGeometryNode);
  geometry.uiName("Geometry")
      .output("position", "vec3", "Position")
      .output("normal", "vec3", "Normal")
      .output("objectPosition", "vec3", "Object Position");
  CDCC_TRY(add(rt, std::move(geometry)));

  NodeTypeDef noise(kShaderNoiseNode);
  noise.uiName("Noise Texture")
      .input(vector("vector", "Vector", "Where to read the noise. Unlinked, the surface's Object Position."))
      .input(number("scale", "Scale", 5.0, "How many features fit in one unit."))
      .input(number("detail", "Detail", 2.0, "Layers of finer noise added, up to 15.").range(0.0, 15.0))
      .input(factor("roughness", "Roughness", 0.5, "How strongly each finer layer shows."))
      .output("factor", "float", "Factor")
      .output("color", "color", "Color");
  CDCC_TRY(add(rt, std::move(noise)));

  NodeTypeDef image(kShaderImageTextureNode);
  image.uiName("Image Texture")
      .input(vector("vector", "Vector",
                    "Where to read the image. Unlinked: with Box the surface's Object Position, with Flat the model's "
                    "active UV set. With Box, one image covers 1 unit."))
      .input(vector("normal", "Normal", "For Box: which side a surface faces. Unlinked, its normal in the object's own "
                                        "space. Link Geometry's Normal when Vector is its Position."))
      .param(PropertyDef::pointerProp("image", StructId::of(kImageStruct))
                 .uiName("Image")
                 .description("Open one with render.image.open."))
      .param(PropertyDef::enumProp("projection")
                 .item("BOX", 0, "Box", "From the six sides, so nothing has to be unwrapped.")
                 .item("FLAT", 1, "Flat", "Vector's x and y are the place in the image; (0, 0) is its lower left corner.")
                 .defaultValue(PropValue::ofEnum(0))
                 .uiName("Projection"))
      .param(PropertyDef::enumProp("extension")
                 .item("REPEAT", 0, "Repeat")
                 .item("EXTEND", 1, "Extend", "The edge's pixels go on.")
                 .item("CLIP", 2, "Clip", "Black and transparent outside the image.")
                 .defaultValue(PropValue::ofEnum(0))
                 .uiName("Outside the Image"))
      .param(PropertyDef::enumProp("interpolation")
                 .item("LINEAR", 0, "Linear", "Smooth between pixels.")
                 .item("CLOSEST", 1, "Closest", "Hard-edged pixels.")
                 .defaultValue(PropValue::ofEnum(0))
                 .uiName("Interpolation"))
      .valueParam(factor("blend", "Blend", 0.0, "For Box: how softly one side goes over into the next. 0 is a hard edge."))
      .output("color", "color", "Color")
      .output("alpha", "float", "Alpha");
  CDCC_TRY(add(rt, std::move(image)));

  /* `set` is a plain param: it picks the attribute the program reads (coredcc graph/node_type.h, valueParam). */
  NodeTypeDef uvMap(kShaderUvMapNode);
  uvMap.uiName("UV Map")
      .param(PropertyDef::stringProp("set")
                 .uiName("UV Set")
                 .description("The name of one of the model's UV sets. Empty: its active set."))
      .output("uv", "vec3", "UV");
  CDCC_TRY(add(rt, std::move(uvMap)));

  NodeTypeDef normalMap(kShaderNormalMapNode);
  normalMap.uiName("Normal Map")
      .input(color("color", "Color", 0.5, 0.5, 1.0,
                   "An Image Texture node's Color, whose image was opened with colorSpace='data'. Its projection says which way "
                   "the relief lies, also through a Mix Color."))
      .input(number("strength", "Strength", 1.0, "How steep the relief is; 0 is flat.").range(0.0, 10.0).softRange(0.0, 2.0))
      .param(PropertyDef::enumProp("convention")
                 .item("OPENGL", 0, "OpenGL", "Green points up in the image.")
                 .item("DIRECTX", 1, "DirectX", "Green points down.")
                 .defaultValue(PropValue::ofEnum(0))
                 .uiName("Convention"))
      .output("normal", "vec3", "Normal");
  CDCC_TRY(add(rt, std::move(normalMap)));

  NodeTypeDef bump(kShaderBumpNode);
  bump.uiName("Bump")
      .input(number("height", "Height", 0.0,
                    "How high the surface is: an Image Texture node's Color, whose image was opened with colorSpace='data', "
                    "a noise, or math on them."))
      .input(factor("strength", "Strength", 1.0, "How much of the relief shows; 0 is flat."))
      .input(number("distance", "Distance", 0.005,
                    "How high a Height of 1 is above a Height of 0. A negative one turns the relief inside out.")
                 .subtype(PropSubtype::Distance)
                 .unit(UnitFamily::Length)
                 .softRange(0.0, 0.1))
      .input(vector("normal", "Normal", "The normal that the relief is added to, such as a Normal Map's. Unlinked, or without a "
                                        "length, the surface's own normal."))
      .output("normal", "vec3", "Normal");
  CDCC_TRY(add(rt, std::move(bump)));

  NodeTypeDef value(kShaderValueNode);
  value.uiName("Value")
      .valueParam(number("value", "Value", 0.5, ""))
      .output("value", "float", "Value");
  CDCC_TRY(add(rt, std::move(value)));

  NodeTypeDef rgb(kShaderRgbNode);
  rgb.uiName("RGB")
      .valueParam(color("color", "Color", 0.5, 0.5, 0.5, "Linear."))
      .output("color", "color", "Color");
  return add(rt, std::move(rgb));
}

} // namespace

Status registerNodes(Runtime &rt)
{
  CDCC_TRY(addSurfaceNodes(rt));
  CDCC_TRY(addConverterNodes(rt));
  return addInputNodes(rt);
}

} // namespace renderkit::detail
