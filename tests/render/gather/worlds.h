#pragma once

/** \file
 * The render worlds that stage 0 of the bounced light plan measures and checks. They are made here, in C++, not by a
 * script. Every one is the same each time.
 */

#include "forgedcc/render/world.h"

namespace forgedcc::render::gather {

enum class RoomLight { Sky, SkyAndSun, Lamp, Panel };

/**
 * An empty room, 6 x 5 x 3 m inside, seen from a corner. With Sky and SkyAndSun it has a window; with Lamp and Panel it
 * is closed. A panel is square, @p panel m wide and 2 cm thick, half of it in the ceiling, or, if @p gap isn't 0,
 * hanging that far below it.
 */
RenderWorld emptyRoom(RoomLight light, double panel = 0.6, double gap = 0.0);

/** The same closed room with eight lamps: six along the ceiling, and two near walls and the floor. */
RenderWorld manyLamps();

enum class HouseLight { SunAndLamp, SunAndSixLamps, Panel };

/**
 * A house of six furnished rooms of 5 x 4 x 2.7 m, with doors between them and a window in each, seen from inside one of
 * them. Round things have as many sides as it takes to reach @p triangles in all.
 */
RenderWorld furnishedHouse(uint32_t triangles, HouseLight light = HouseLight::SunAndLamp);

/** 1,000 boxes on the ground, seen from outside, under sky and sun. */
RenderWorld thousandBoxes();

/**
 * Two rooms side by side, 4 x 4 x 2.7 m, seen from above through their ceiling, whose back is up there. The left one
 * (x < 0) has a lamp. Without a @p gap no light gets into the right one. The wall between them is @p thick m thick and
 * ends @p gap m above the floor.
 */
RenderWorld roomsFromAbove(double thick, double gap = 0.0);
/** The same with one room, x from 0 to 4 and y from 0 to 3.5, on open ground under sky and sun. */
RenderWorld darkRoomOutdoors(double thick, double gap = 0.0);

/** The inside of a cube whose faces all glow with radiance 1 and reflect @p share. */
RenderWorld glowingBox(float share);

/** The triangles that are drawn. */
uint32_t drawnTriangles(const RenderWorld &world);

} // namespace forgedcc::render::gather
