/**
 * How the faces of an object are shaded (docs/rendering/smooth-shading.md): each flat, as a mesh is made, or as one smooth surface
 * where they meet at a small angle, which is right after a bend, a twist or a smoothing.
 */
import * as cdcc from 'coredcc-script'
import {Ref, type Context} from 'coredcc-script'

const setAngle = (ctx: Context, object: Ref | string, degrees: number) => {
  if (!(degrees >= 0 && degrees <= 180)) throw new RangeError(`shadeSmooth: the angle is ${degrees}: give degrees from 0 to 180`)
  const target = typeof object === 'string' ? cdcc.get(ctx, `scene.objects[${JSON.stringify(object)}]`) : object
  cdcc.run(ctx, 'render.object.setSmoothNormals', {object: target as Ref, angle: (degrees * Math.PI) / 180})
}

/**
 * Shades the faces of @p object as one smooth surface wherever they meet at up to @p degrees: normals are averaged there. The mesh
 * itself doesn't change. @p object is a scene object, or its name. One undo step, and none when the object has this angle already.
 *
 * - For bent, twisted and smoothed shapes. Every real edge up to the angle disappears too, and so does its line in the preset
 *   `inspect`. Leave it out for low roofs, for prisms with 15 sides or more, and for coarse shapes in hard light.
 * - 25 degrees suits most bends. A 90 degree edge stays sharp.
 * - Objects that share their data are drawn with the smallest angle of them all, and flat if one of them has none. A render
 *   warns of it.
 */
export function shadeSmooth(ctx: Context, object: Ref | string, degrees = 25): void {
  setAngle(ctx, object, degrees)
}

/** Shades each face of @p object flat again, as without `shadeSmooth`. */
export function shadeFlat(ctx: Context, object: Ref | string): void {
  setAngle(ctx, object, 0)
}
