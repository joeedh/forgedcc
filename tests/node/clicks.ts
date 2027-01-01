/** Clicks on a chosen place from a chosen side, for tests that check where a part is. */
import assert from 'node:assert/strict'

import * as cdcc from 'coredcc-script'
import type {Context} from 'coredcc-script'
import {pickKey} from 'forgedcc-script'

import type {Vec} from './stand_maker.ts'

/** @p a, and @p amount times @p b. */
export const plus = (a: Vec, b: Vec, amount: number) => a.map((v, i) => v + amount * b[i]) as Vec
export const cross = (a: Vec, b: Vec): Vec => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]

/** What a click shows that looks at @p target from 30 cm away, against the direction @p normal. */
export function click(ctx: Context, target: Vec, normal: Vec) {
  const right: Vec = Math.abs(normal[2]) > 0.5 ? [1, 0, 0] : cross([0, 0, 1], normal)
  const up = cross(normal, right)
  const eye = plus(target, normal, 0.3)
  const to = (axis: Vec) => -axis.reduce((sum, v, i) => sum + v * eye[i], 0)
  const hit = pickKey(ctx, {
    viewport: [0, 0, 33, 33],
    view: [0, 1, 2].flatMap((i) => [right[i], up[i], normal[i], 0]).concat(to(right), to(up), to(normal), 1),
    proj: [20, 0, 0, 0, 0, 20, 0, 0, 0, 0, -0.1, 0, 0, 0, 0, 1],
    ortho: true,
  }, 16.5, 16.5)
  assert.ok(hit, `nothing at ${target}`)
  const member = (name: string) => cdcc.get(ctx, `${hit.path}.${name}`)
  return {block: hit.generated, rowKey: member('rowKey'), point: hit.pick.point as Vec, normal: hit.pick.normal as Vec, material: member('material'), class: member('class'), placement: member('placement')}
}
