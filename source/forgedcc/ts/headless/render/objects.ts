/**
 * Which objects a render shows. A ref's text is `@block(...) : Type`, and the type can differ for one object, so
 * objects are compared by the part before it: their block.
 */
import * as cdcc from 'coredcc-script'
import {Ref, type Context} from 'coredcc-script'

import {ParamsError, Refusal} from '../errors.ts'
import {fromJson} from '../values.ts'
import type {PictureSpec} from './kept.ts'
import {newSettings, render} from './native.ts'

export const blockOf = (text: string) => text.split(' : ', 1)[0]

/** The block of the active scene. */
export function activeScene(ctx: Context): string {
  const scene = cdcc.get(ctx, 'scene')
  if (!(scene instanceof Ref)) throw new Refusal('FailedPrecondition', 'no scene is active, so there is nothing to render')
  return blockOf(scene.text)
}

/** The blocks of the objects that a client listed, as {"ref"} or {"path"}. Refuses what the active scene doesn't have. */
export function objectsGiven(ctx: Context, name: string, given: readonly unknown[]): Set<string> {
  cdcc.evaluateScene(ctx)
  const inScene = new Set(cdcc.sceneObjects(ctx).map((r) => r && blockOf(r.text)))
  return new Set(
    given.map((g, i) => {
      const ref = fromJson(ctx, g)
      if (!(ref instanceof Ref)) throw new ParamsError(`'${name}[${i}]' must be {"ref": "..."} or {"path": "..."}`)
      const block = blockOf(ref.text)
      if (!inScene.has(block)) {
        throw new Refusal('NotFound', `'${name}[${i}]' isn't an object in the active scene: ${JSON.stringify(g)}`)
      }
      return block
    })
  )
}

/**
 * The objects that a render of the whole scene draws, by their blocks, as the renderer writes them. Lights, empty
 * groups and hidden objects aren't among them, and it refuses to hide those.
 */
function drawable(ctx: Context): Map<string, string> {
  using settings = newSettings(16)
  settings.view = 'iso'
  settings.picture = false
  settings.ids = true
  using result = render(ctx, settings)
  const texts = Array.from(result.ids()).map((id) => result.objectOf(id))
  return new Map(texts.map((text) => [blockOf(text), text]))
}

/**
 * What the renderer has to hide, as it writes objects. Isolating is done by hiding all others, so that a repeated
 * render doesn't show everything when the isolated objects are gone. @p repeated: that is no reason to refuse it.
 */
export function toHide(ctx: Context, {hide, isolate}: Pick<PictureSpec, 'hide' | 'isolate'>, repeated: boolean): string[] {
  if (hide.size === 0 && !isolate) return []
  const drawn = drawable(ctx)
  if (isolate && !repeated && ![...isolate].some((block) => drawn.has(block))) {
    throw new Refusal('FailedPrecondition', "nothing is drawn for the objects in 'isolate': they are lights, empty groups or hidden")
  }
  return [...drawn].filter(([block]) => hide.has(block) || (isolate && !isolate.has(block))).map(([, text]) => text)
}

/** The names of the active scene's objects, by their blocks. */
export function objectNames(ctx: Context): Map<string, string> {
  const names = new Map<string, string>()
  const count = Number(cdcc.get(ctx, 'scene.objects.length'))
  for (let i = 0; i < count; i++) {
    const ref = cdcc.get(ctx, `scene.objects[${i}]`)
    if (ref instanceof Ref) names.set(blockOf(ref.text), String(cdcc.get(ctx, `scene.objects[${i}].name`)))
  }
  return names
}
