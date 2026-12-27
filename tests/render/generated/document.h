#pragma once

/* What the cases of forgedcc_generated_tests share: a document with generated objects, and pictures of it. */

#include "forgedcc/host/host.h"
#include "forgedcc/host/render_api.h"

#include "ubertopo/dcc/proc/generated_block.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace generated_tests {

using namespace forgedcc;
using coredcc::PropValue;
using coredcc::Status;
namespace dcc = ubertopo::dcc;
using ubertopo::shape::PlacedMesh;

extern int failures;
/** Counts a failure when @p ok is false, printing @p what and the line; returns @p ok. */
bool check(bool ok, const char *what, int line);
bool checkOk(const Status &s, const char *what);
#define CHECK(expr) ::generated_tests::check((expr), #expr, __LINE__)

/** A document, and what a script would do to it. */
struct Document {
  Host *h;

  explicit Document(bool withScene = false);
  Document(const Document &) = delete;
  Document &operator=(const Document &) = delete;
  ~Document();
  coredcc::Context &ctx()
  {
    return h->context();
  }
  bool load(std::span<const uint8_t> bytes);
  /** One of UberTopo's. */
  bool loadKept(const char *name);
  /** A material for each name that the kept documents' faces and wires have. */
  bool addMaterials();
  std::string text(const std::string &path);
  double number(const std::string &path);
  bool set(const std::string &path, const PropValue &v);
  /** An object or a block of the scene as pointer text. */
  std::string ref(const std::string &path);
  bool undo();
  /** The block with this name. Null if there is none. */
  const dcc::Generated *generated(const char *name);
  /** What the block with this name shows. Null, and a failure, if it shows nothing. */
  const PlacedMesh *mesh(const char *name);
  /** The same with the triangles of all bodies, also of those that the block shows as copies. The faces have the same
   * numbers. It brings the block over to such a mesh and back. */
  std::shared_ptr<const PlacedMesh> wholeMesh(const char *name);
  /** The storeys of the building in the graph @p graph, whose group node is 101 with the input 2. */
  bool setStoreys(const char *graph, int storeys);
};

/** Settings with ids and depth. */
RenderSettings sized(int w, int h);
/** Draws, prints what it says, and counts a failed render. */
RenderResult draw(Document &d, const RenderSettings &s, const char *what);
int warningsWith(const RenderResult &r, const char *text);
bool samePicture(const RenderResult &a, const RenderResult &b);
int coveredPixels(const RenderResult &r);
/** Whether the pixel shows a wire, and not a body that is drawn as a copy. */
bool isWire(const RenderResult &r, int x, int y);

/** The tube of a wire where its copy has it, in the metres of the block's mesh. */
struct WireTube {
  std::vector<double> positions, normals;
  std::vector<uint32_t> indices;
  std::string material;
  double radius = 0.0;
  /** Where its middle line starts and ends. */
  std::array<double, 3> start, end;
};
/** Those of the wires that the block with this name shows, if it has any. */
std::vector<WireTube> wireTubes(Document &d, const char *name);

/* The cases (test_generated.cc's head says what each does). */
void testFaces();
void testFacesOfLine();
void testFaceVersions();
void testCutBuilding();
void testCutPoles();
void testCutMirrored();
void testWires();
void testWiresCut();
void testBounced();
void testBodies();

} // namespace generated_tests
