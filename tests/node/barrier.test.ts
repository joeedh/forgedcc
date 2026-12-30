/**
 * A crash barrier along a road in a bend (barrier_maker.ts), through UberTopo's node `curve.chords`. This file computes the
 * road's line itself, from its three points and the radius, and clicks on the road, the beam and the posts to see where they are.
 */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import * as cdcc from 'coredcc-script'
import type {Context} from 'coredcc-script'
import {updateGenerated} from 'forgedcc-script'

import {ABOVE, ALONG, ASIDE, CROSSFALL, LINE, makeBarrier, RADIUS, type Barrier} from './barrier_maker.ts'
import {click, plus} from './clicks.ts'
import type {Vec} from './stand_maker.ts'
import {open} from './support.ts'

const UP: Vec = [0, 0, 1]
/** The bend turns to the left by 60 degrees, and the line comes along x. */
const TURN = Math.PI / 3
/** The true line: straight, an arc, and straight again. */
function trueLine(radius: number) {
  const [a, b] = LINE
  const start = b[0] - a[0] - radius * Math.tan(TURN / 2)
  const [cx, cy] = [a[0] + start, a[1] + radius]
  const end = start + radius * TURN
  /** Where the line is after so many metres, and the direction to its right. */
  const at = (distance: number): {point: Vec; right: Vec} => {
    const angle = Math.min(Math.max((distance - start) / radius, 0), TURN)
    const right: Vec = [Math.sin(angle), -Math.cos(angle), 0]
    const beyond = distance < start ? distance - start : Math.max(distance - end, 0)
    return {point: [cx + radius * right[0] + beyond * Math.cos(angle), cy + radius * right[1] + beyond * Math.sin(angle), 0], right}
  }
  /** How far a point is to the right of the line. */
  const aside = ([x, y]: Vec) => {
    const angle = Math.atan2(x - cx, cy - y)
    if (angle < 0) return a[1] - y
    if (angle < TURN) return Math.hypot(x - cx, y - cy) - radius
    return (x - cx) * Math.sin(TURN) - (y - cy) * Math.cos(TURN) - radius
  }
  return {start, end, at, aside}
}

function update(ctx: Context) {
  for (const run of updateGenerated(ctx)) assert.deepEqual([run.name, run.state, run.error], [run.name, 'Ready', ''])
}
/** The pieces of the beam: each has the eight sides of the section, and the beam has two ends. */
function piecesOf(ctx: Context) {
  const pieces = (Number(cdcc.get(ctx, 'generated["Beam"].faces.length')) - 2) / 8
  assert.ok(Number.isInteger(pieces), `${pieces} pieces`)
  return pieces
}

/** Checks the whole barrier against the true line. @p deviation is what the pieces may differ from it. */
function checkBarrier(ctx: Context, radius: number, deviation: number) {
  const line = trueLine(radius)
  const what = (distance: number) => `radius ${radius}, deviation ${deviation}, at ${distance.toFixed(2)} m`
  /** The height of the line there, from a click on the lane. */
  const heightAt = (distance: number) => {
    const {point, right} = line.at(distance)
    const hit = click(ctx, plus(plus(point, right, 3), UP, 26), [0, 0, 1])
    assert.equal(hit.material, 'asphalt', what(distance))
    return hit.point[2] + 3 * CROSSFALL
  }
  /** A click from outside of the road on what is so far to the right of the line, and so far above it. */
  const fromOutside = (distance: number, aside: number, height: number) => {
    const {point, right} = line.at(distance)
    return click(ctx, plus(plus(point, right, aside), UP, height), right)
  }

  /* The back of the beam. No place is nearer than 20 cm to where a post should be. */
  const off: number[] = []
  let steepest = 0
  for (let distance = ALONG.from + 0.7; distance < ALONG.to - 0.1; distance += 0.4) {
    const hit = fromOutside(distance, ASIDE.back, heightAt(distance) + 0.6)
    assert.deepEqual([hit.material, hit.class], ['steel', 'back'], what(distance))
    off.push(line.aside(hit.point) - ASIDE.back)
    const {right} = line.at(distance)
    steepest = Math.max(steepest, Math.acos(Math.min(right[0] * hit.normal[0] + right[1] * hit.normal[1], 1)))
  }
  /* Between two corners it is nearer to the middle of the bend. At a corner it is a little farther out, because the beam is mitred. */
  const [least, most] = [Math.min(...off), Math.max(...off)]
  assert.ok(least > -deviation - 0.001 && most < 0.003, `${what(0)}: from ${least} to ${most}`)
  assert.ok(least < -0.6 * deviation, `the pieces are finer than asked for: ${least}`)
  assert.ok(steepest < (2.6 * Math.PI) / 180, `${what(0)}: a piece is turned by ${steepest}`)

  /* The beam is as high above the road everywhere, also between two samples of the ground. */
  for (let distance = ALONG.from + 1.5; distance < ALONG.to - 1; distance += 6) {
    const {point, right} = line.at(distance)
    const height = heightAt(distance)
    /* The top is only 3 cm wide, so the click goes by where the back is. */
    const back = line.aside(fromOutside(distance, ASIDE.back, height + 0.6).point)
    const top = click(ctx, plus(plus(point, right, back - (ASIDE.back - ASIDE.valley) / 2), UP, height + ABOVE.top + 0.05), UP)
    assert.equal(top.material, 'steel', what(distance))
    assert.ok(Math.abs(top.point[2] - height - ABOVE.top) < deviation + 0.005, `${what(distance)}: ${top.point[2] - height}`)
  }

  /* Each post is a part of its own, 14 cm deep, and its front is at the back of the beam beside it. It stands square to its piece, which
   * is turned by up to half of 5 degrees against the line. So it can be some centimetres before or after its place. */
  const posts = new Set<unknown>()
  for (let distance = ALONG.from + ALONG.first; distance < ALONG.to - 0.1; distance += ALONG.spacing) {
    const height = heightAt(distance) + 0.6
    const seen = [-0.16, -0.12, -0.08, -0.04, 0, 0.04, 0.08, 0.12, 0.16].map((by) => ({by, hit: fromOutside(distance + by, ASIDE.postBack, height)}))
    const found = seen.filter(({hit}) => hit.material === 'post')
    assert.ok(found.length > 0, `no post, ${what(distance)}`)
    const {by: place, hit: post} = found[Math.floor(found.length / 2)]
    posts.add(post.placement)
    const {right} = line.at(distance + place)
    const beam = [-0.12, 0.12].map((by) => fromOutside(distance + place + by, ASIDE.back, height))
    assert.deepEqual(beam.map((hit) => hit.material), ['steel', 'steel'], what(distance))
    const depth = beam.map((hit) => (post.point[0] - hit.point[0]) * right[0] + (post.point[1] - hit.point[1]) * right[1])
    assert.ok(Math.abs((depth[0] + depth[1]) / 2 - (ASIDE.postBack - ASIDE.back)) < 0.006, `${what(distance)}: ${depth}`)
  }
  return posts
}

test('a crash barrier follows a road through a bend, as finely as asked, and moves with the bend', () => {
  using session = open()
  const ctx = session.ctx
  const {radius, deviation}: Barrier = makeBarrier(ctx)
  update(ctx)
  const posts = checkBarrier(ctx, RADIUS, 0.02)
  assert.equal(posts.size, 51)
  const pieces = piecesOf(ctx)

  /* The fewest pieces of the arc whose middles are so near to it. */
  const fewest = (metres: number) => Math.ceil(TURN / 2 / Math.acos(1 - metres / RADIUS))
  assert.ok(pieces >= fewest(0.02), `${pieces} pieces`)
  cdcc.set(ctx, deviation, 0.005)
  update(ctx)
  checkBarrier(ctx, RADIUS, 0.005)
  const finer = piecesOf(ctx)
  assert.ok(finer >= fewest(0.005) && finer >= 1.5 * pieces, `${pieces} pieces, and ${finer} of them when they are finer`)
  cdcc.undo(ctx)
  update(ctx)
  assert.equal(piecesOf(ctx), pieces)

  /* A wider bend cuts the corner more, by 15% of what the radius grows. */
  const [before, after] = [trueLine(RADIUS), trueLine(80)]
  assert.ok(before.aside(after.at((after.start + after.end) / 2).point) < -3.8)
  cdcc.set(ctx, radius, 80)
  update(ctx)
  checkBarrier(ctx, 80, 0.02)
  cdcc.undo(ctx)
  update(ctx)
  assert.deepEqual(checkBarrier(ctx, RADIUS, 0.02), posts, 'undone')
})
