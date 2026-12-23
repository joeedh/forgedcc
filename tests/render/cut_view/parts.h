#pragma once

/* Solids for the cut view's tests through forgedcc::render, each a box, or a box less another box, so that where a ray
 * meets what the cut leaves of them is known exactly: as intervals along the ray, without a mesh. */

#include "forgedcc/host/host.h"
#include "forgedcc/host/render_api.h"
#include "forgedcc/render/view.h"

#include <cstdio>
#include <string>
#include <vector>

namespace cutview {

using forgedcc::Host;
using forgedcc::RenderResult;
using forgedcc::RenderSettings;
using forgedcc::render::Mat4d;
using litestl::math::double3;

extern int failures;
/** Counts a failure when @p ok is false, printing @p what and the line; returns @p ok. */
bool check(bool ok, const char *what, int line);
bool checkOk(const coredcc::Status &s, const char *what);
#define CHECK(expr) ::cutview::check((expr), #expr, __LINE__)

struct Box {
  double3 lo, hi;
};

/** An object: `solid` without `hole`, in its own frame, then scaled, turned round one axis and moved. */
struct Part {
  const char *name = "";
  Box solid;
  /** A hole that reaches over the top makes a tray, open above; one inside makes a cavity. */
  Box hole;
  enum Kind { kBox, kTray, kHollow } kind = kBox;
  double3 scale{1, 1, 1};
  double3 turn{0, 0, 0};
  double3 move{0, 0, 0};
  /** Added to the mesh's own coordinates, for parts far from their own origin. */
  double3 inMesh{0, 0, 0};

  Mat4d world() const;
};

Part box(const char *name, double3 lo, double3 hi);
/** Walls and a floor @p wall thick, open at the top. */
Part tray(const char *name, double3 lo, double3 hi, double wall);
/** Closed, with a cavity @p wall inside. */
Part hollow(const char *name, double3 lo, double3 hi, double wall);

/** Adds @p p to the document's scene with addSolid and its transform. */
bool add(Host &h, const Part &p);
bool addAll(Host &h, const std::vector<Part> &parts);
/** The object of that name as pointer text, as results name it. */
std::string objectNamed(Host &h, const char *name);
/** Gives the object's paint a shading network, which is then what the picture shows of it. */
bool addNetwork(Host &h, const char *object);
/** A new material of one color, given to the object. */
bool paint(Host &h, const char *object, double r, double g, double b);

/** A plane: what its normal points to is left out. */
struct Plane {
  double3 point, normal;
};

/** What a ray meets first. */
struct Hit {
  /** The part's place in the list, the first when several overlap; -1 for none. */
  int part = -1;
  /** 0 the part's own surface, 1 a cut face, 2 where the cut faces of several overlap. */
  int kind = 0;
  /** Along the ray, whose direction is a unit. */
  double t = 0.0;
  double3 normal;
};

/** The first thing @p ray meets of @p parts cut by @p plane (null for no cut). */
Hit cast(const std::vector<Part> &parts, const Plane *plane, const forgedcc::render::Ray &ray);

/** How a picture compares with the rays. */
struct Compared {
  int pixels = 0;
  /** Pixels whose neighbourhood of 3 by 3 rays agrees, and those of them that show something else. */
  int inside = 0, wrong = 0;
  /** The others that show what none of their 9 rays meet: gaps, and surfaces that come through. */
  int stray = 0;
  /** Pixels of cut faces inside; and how far a pixel's position is at most from the surface the ray meets, along its
   * normal, in widths of a pixel there. */
  int cut = 0;
  double worst = 0.0, worstNormal = 0.0;
};

/** Compares @p r's ids, isCut, depths and normals at every pixel; @p r needs ids, depth and normals. */
Compared compare(Host &h, const RenderResult &r, const std::vector<Part> &parts, const Plane *plane);
void print(const char *what, const Compared &c);

/** Sets @p s's cut to @p p and turns it on. */
void setPlane(RenderSettings *s, const Plane &p);
/** Settings with ids, depth and normals, of @p w by @p h. */
RenderSettings dataSettings(int w, int h);
forgedcc::render::RenderCamera cameraOf(const RenderResult &r);
void printWarnings(const char *what, const RenderResult &r);
bool warned(const RenderResult &r, const char *text);
/** Draws, and counts a failed render. */
RenderResult draw(Host &h, const RenderSettings &s, const char *what);
/** The channel @p c, 0 to 2, of the picture at a pixel, 0 to 255. */
int channel(const RenderResult &r, int x, int y, int c);

/* The cases (test_cut_view.cc's head says what each does). */
void testSettings();
void testResult();
void testMost();
void testWarnings();
void testAgain();
void testHiddenEdit();
void testSheet();
void testCompare();
void testWhole();
void testRays();
void testGaps();
void testFar();
void testMirrored();
void testShadow();
void testLook();
void testSoft();
void testSky();
void testRooms();
void testRoomsByPoint();
void testUvs();
void testLinked();
void testLinkedPlaces();
void testLinkedOverlap();
/** The pictures for people, into @p dir; not a test. */
void drawPictures(const char *dir);

} // namespace cutview
