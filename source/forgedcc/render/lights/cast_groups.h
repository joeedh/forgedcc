#pragma once

/** \file
 * Groups of casters (docs/renderer/shadows.md):
 * which objects a shadow map draws together, one render bundle a group. Plain functions on ids and bounds, with no
 * GPU, so the rules are tested alone (tests/render/test_cast_groups.cc); RenderCache (cache.h) keeps the groups.
 *
 * - **Afresh:** a caster whose longest side is over half the longest side of all casters' bounds is a group of its
 *   own, so a floor doesn't stretch a group over the scene. The others are sorted by the Morton code of their bounds'
 *   centre (10 bits an axis over all casters' bounds, ties by id) and cut into runs of kCastGroupSize.
 * - **Between frames** a group keeps its members, by id, in their order; moves change only the bounds. A caster that
 *   is gone leaves its group, and an empty group goes. A new caster joins the group with room whose bounds' surface
 *   grows least, if the joined bounds' longest side is at most half that of all casters' bounds; otherwise it starts
 *   a group.
 * - **When members change,** a fresh grouping is worked out beside the current one. It takes over if the current one
 *   has more than twice its groups plus one, or more than twice its summed surface.
 */

#include "forgedcc/render/world.h"

#include "litestl/util/vector.h"

#include <span>

namespace forgedcc::render {

/** The most casters a group holds. */
constexpr int kCastGroupSize = 16;

/** A caster: what a shadow map draws at once, with its world bounds: an object, by its RenderObject::id, or a clump of an
 * object's copies, by a number of its own past 32 bits. */
struct Caster {
  uint64_t id = 0;
  Bounds3d bounds;
};

/** A group's members by id, in the order they are drawn, and the union of their bounds. */
struct CastMembers {
  litestl::util::Vector<uint64_t> ids;
  /** Each member's index in the casters of the last call that made or updated the groups. */
  litestl::util::Vector<uint32_t> at;
  Bounds3d bounds;
};

/** The surface of @p b, 0 for an empty box. */
double boundsSurface(const Bounds3d &b);
/** The longest side of @p b, 0 for an empty box. */
double longestSide(const Bounds3d &b);
/** The place of @p b's centre in @p all on Morton's space-filling curve, 10 bits an axis. */
uint32_t mortonCode(const Bounds3d &b, const Bounds3d &all);

/** @p casters grouped afresh. The groups don't depend on the casters' order. */
litestl::util::Vector<CastMembers> groupCasters(std::span<const Caster> casters);

/**
 * Brings @p groups, from the last frame, up to @p casters: bounds always, members by the rules above. With no groups
 * yet, they are grouped afresh. Returns whether members changed: a caster added or removed, or a fresh grouping
 * taken over.
 */
bool updateCastGroups(std::span<const Caster> casters, litestl::util::Vector<CastMembers> *groups);

} // namespace forgedcc::render
