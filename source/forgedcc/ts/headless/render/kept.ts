/** The renders that a later one can be compared with. */
import {randomBytes} from 'node:crypto'

import {Refusal} from '../errors.ts'
import type {RenderResult} from './native.ts'

/** What a picture shows, apart from its camera. Objects are named by their blocks (objects.ts). */
export interface PictureSpec {
  width: number
  height: number
  /** Of the point lights' shadow maps. Undefined: as many texels as the settings have by default. */
  pointShadowSize?: number
  /** Undefined: the scene camera's for studio or its own view, else the settings'. */
  ev100?: number
  preset: string
  /** How many the renderer averages into the picture; 1 is a single frame. */
  samples: number
  /** Undefined: as the preset has it. */
  bouncedLight?: boolean
  /** For bounced light, from each point. Undefined: as many as the settings have by default. */
  rays?: number
  /** Of the sun's shadow map. Undefined: the renderer decides. */
  sunShadowSplit?: string
  cut?: Cut
  hide: ReadonlySet<string>
  /** Undefined: every object. */
  isolate?: ReadonlySet<string>
}
export type Cut = {side: string; at: number} | {point: number[]; normal: number[]}

export interface KeptRender {
  id: string
  spec: PictureSpec
  result: RenderResult
  /** The block of the scene it shows. */
  scene: string
  /** Of the document at that time; undefined if it could not be saved to memory. */
  digest: string | undefined
}

/** Each takes 16 MB at 768 pixels and 117 MB at 2048. */
const keptLimit = 4

/** The renders used last. Their results belong to it. */
export class KeptRenders {
  /* The one used last is at the end. */
  private readonly renders = new Map<string, KeptRender>()

  add(render: Omit<KeptRender, 'id'>): string {
    /* Random, so that an id from before a restart is never another render's. */
    const id = `render-${randomBytes(4).toString('hex')}`
    this.renders.set(id, {id, ...render})
    for (const old of [...this.renders.values()].slice(0, -keptLimit)) {
      this.renders.delete(old.id)
      old.result[Symbol.dispose]()
    }
    return id
  }

  /** The render with this id, which is now the one used last. */
  use(id: string): KeptRender {
    const found = this.renders.get(id)
    if (!found) {
      throw new Refusal(
        'NotFound',
        `no render '${id}': only the ${keptLimit} used last are kept, and none when the document is replaced or loaded again. Render it again`
      )
    }
    this.renders.delete(id)
    this.renders.set(id, found)
    return found
  }

  clear() {
    for (const {result} of this.renders.values()) result[Symbol.dispose]()
    this.renders.clear()
  }
}
