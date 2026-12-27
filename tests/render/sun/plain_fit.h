#pragma once

/** \file
 * The fit of the sun's maps in the plainest way: every step goes through the whole world again, and every box is turned and
 * cut in full. The renderer's fit (render/lights/sun_maps.h) is quicker and has to give the same numbers to the last bit
 * (test_same_fit.cc). It is stage 2's code, kept. A change of the maps on purpose has to be made here too.
 */

#include "forgedcc/render/shadow.h"

namespace sunTests {

/** What fitShadowAlong gives. */
forgedcc::render::ShadowView plainFitAlong(const forgedcc::render::RenderWorld &world,
                                           const forgedcc::render::ViewMatrices &v, uint32_t mapSize,
                                           const forgedcc::render::float3 &direction);
/** What fitSun gives, with the quarters fitted for light along @p direction. */
forgedcc::render::ShadowView plainFitSun(const forgedcc::render::RenderWorld &world,
                                         const forgedcc::render::ViewMatrices &v, uint32_t mapSize,
                                         forgedcc::render::SunShadowSplit split,
                                         const forgedcc::render::float3 &direction);

/** Whether all the numbers of two fits have the same bytes. */
bool sameFit(const forgedcc::render::ShadowView &a, const forgedcc::render::ShadowView &b);

} // namespace sunTests
