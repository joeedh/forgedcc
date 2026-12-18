/* Face numbers on the GPU (stage 3b of docs/plans/2026-12-17-renderer-pipeline-implementation.md).
 * - faces_prepass (experiment B3, claim 26): the prepass with faces gives the same bytes of depth, normals and ids as
 *   the one without, for meshes with face numbers and without; its face output is 0 for the background and for
 *   meshes without numbers, and on a box it names the faces in view. */
#include "test_frame.h"

#include "harness.h"
#include "scene.h"
#include "solids.h"

#include <cstdio>
#include <cstring>
#include <set>

using namespace forgedcc;
using namespace forgedcc::render;

namespace rtest {

namespace {

bool sameBytes(const gpu::Readback &a, const gpu::Readback &b)
{
  return a.data.size() == b.data.size() && a.data.size() > 0 &&
         memcmp(a.data.data(), b.data.data(), a.data.size()) == 0;
}

uint32_t texel(const gpu::Readback &r, uint32_t x, uint32_t y)
{
  uint32_t v;
  memcpy(&v, r.data.data() + size_t(y) * r.width * 4 + size_t(x) * 4, 4);
  return v;
}

void testPrepass(Renderer &r)
{
  /* The test scene, whose meshes have no face numbers, and the same with a numbered box added. */
  RenderWorld plain = makeScene();
  RenderWorld numbered = makeScene();
  numbered.meshes.append(solids::meshOf(77, solids::box({0.6, 0.6, 0.6}), {0, 0, 0}));
  numbered.objects.append(object(77, 77, Mat4d::translation(double3(0.0, -2.2, 0.6)), float3(0.3f, 0.5f, 0.8f), 0.0f,
                                 0.5f));
  int worldIndex = 0;
  for (const RenderWorld *w : {&plain, &numbered}) {
    RenderCache cache(r.device());
    FrameSettings fs;
    fs.width = 320;
    fs.height = 240;
    fs.outputs.depth = fs.outputs.normal = fs.outputs.id = true;
    FrameOutputs without, with;
    if (!checkOk(r.render(cache, *w, fs, &without), "the prepass")) {
      return;
    }
    fs.outputs.face = true;
    if (!checkOk(r.render(cache, *w, fs, &with), "the prepass with faces")) {
      return;
    }
    const bool depth = sameBytes(without.depth, with.depth), normal = sameBytes(without.normal, with.normal);
    const bool id = sameBytes(without.id, with.id), display = sameBytes(without.display, with.display);
    /* The face output: 0 wherever the id is 0 or the object has no numbers; the box's faces where it is. */
    int wrong = 0, onBox = 0;
    std::set<uint32_t> boxFaces;
    for (uint32_t y = 0; y < with.face.height && with.face.data.size() > 0; y++) {
      for (uint32_t x = 0; x < with.face.width; x++) {
        const uint32_t o = texel(with.id, x, y), f = texel(with.face, x, y);
        if (o == 77) {
          onBox++;
          boxFaces.insert(f);
          wrong += (f >= 1 && f <= 6) ? 0 : 1;
        }
        else {
          wrong += f == 0 ? 0 : 1;
        }
      }
    }
    std::string passes;
    for (const char *p : with.passes) {
      passes += std::string(" ") + p;
    }
    printf("%s: with faces, the same depth %s, normals %s, ids %s, picture %s; %d box pixels, %zu of its faces seen, "
           "%d face texels wrong; passes%s\n",
           worldIndex == 0 ? "the scene" : "the scene and a numbered box", depth ? "yes" : "no", normal ? "yes" : "no",
           id ? "yes" : "no", display ? "yes" : "no", onBox, boxFaces.size(), wrong, passes.c_str());
    CHECK(depth && normal && id && display && wrong == 0);
    CHECK(passes.find("prepass_faces") != std::string::npos);
    CHECK(worldIndex == 0 ? onBox == 0 : onBox > 1000 && boxFaces.size() == 3);
    worldIndex++;
  }
}

} // namespace

bool runFaceCase(const char *which, Renderer &r)
{
  if (strcmp(which, "faces_prepass") == 0) {
    testPrepass(r);
    return true;
  }
  return false;
}

} // namespace rtest
