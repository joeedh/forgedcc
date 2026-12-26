#pragma once

/** \file
 * The scenes that bounced light with copies is tested and timed with (docs/renderer/bounced-light.md). Each can be made
 * with copies, or with an object for each copy.
 */

#include "../../placements/copies.h"
#include "../../placements/power_line.h"

#include "forgedcc/render/gather/gather.h"

#include <memory>
#include <string>

namespace forgedcc::render::gather {

using copies::CopyModel;

/**
 * Stones, lamps and boxes on open ground: turned, scaled unevenly, every third one mirrored, in two materials or with
 * one of their own. The lamps glow, and the boxes in `unshadowed` are left out of shadows.
 */
struct Mixed {
  CopyModel plain, lamps, unshadowed;
  RenderWorld ground;
  /** A list of its own for the objects' world too, small and outside the picture, so that both have the same centre. */
  CopyModel speck;
};
/** @p pieces is into how many squares each side of a lamp is divided, along both edges: its shape is always the same. */
Mixed mixed(float radiance, int lamps = 40, int stones = 300, int pieces = 1);
/** The ids of its objects with copies: 10 for `plain`, 11 for `lamps`, 12 for `unshadowed` and 900 for the speck. */
RenderWorld worldOf(const Mixed &m, bool shared, const Mat4d &parent = Mat4d());

/** `forest`: trees of scattered leaves. `apart`: round stones, far from each other. `poles` and `whole`: a power line. */
struct Asked {
  std::string kind = "forest";
  int copies = 400, triangles = 1000;
  /** How many trees' boxes are over a place of the ground on average, and a tree's leaf area over its crown's. */
  double depth = 4.0, leaves = 3.0;
  /** Seen from among the trees. */
  bool inside = false;
  /** The power line's wires as ordinary objects. */
  bool wiresFlat = false;
  uint32_t size = 512;
};

struct Model {
  Asked asked;
  CopyModel list;
  /** Always ordinary objects. */
  CopyModel loose;
  copies::PowerLine line;
  RenderWorld ground;
  uint64_t nextMesh = 1000000;

  bool power() const
  {
    return asked.kind == "poles" || asked.kind == "whole";
  }
  /** Moves one tree or pole from the middle of the list, to and fro. */
  void move(int step);
  RenderWorld world(bool shared, uint64_t version) const;
  /** The triangles, each copy's counted. */
  uint64_t triangles() const;

private:
  friend std::unique_ptr<Model> makeModel(const Asked &a);
  void split();
};
std::unique_ptr<Model> makeModel(const Asked &a);

} // namespace forgedcc::render::gather
