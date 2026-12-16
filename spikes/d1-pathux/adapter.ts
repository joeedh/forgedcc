/**
 * A coredcc document as a model path.ux mounts (docs/plans/2026-12-15-d1-pathux-model-hook.md). Its paths are
 * coredcc's: with the model mounted at `doc`, a widget's `doc.scene.objects[0].transform.location` is
 * `scene.objects[0].transform.location` here. Milestone 4's shell takes it over.
 */
import {
  BoolProperty, EnumProperty, FlagProperty, FloatProperty, IntProperty, PropFlags, PropSubTypes, StringProperty,
  Vec2Property, Vec3Property, Vec4Property,
} from 'pathux/path-controller/toolsys/toolprop'
import type {ToolProperty} from 'pathux/path-controller/toolsys/toolprop'
import {DataPathError} from 'pathux/path-controller/controller/controller'
import type {ModelPathInfo, PathModel} from 'pathux/path-controller/controller/path_model'

import * as cdcc from 'coredcc-script'
import type {Context, PathMeta, Writable} from 'coredcc-script'

/** An open drag: an interactive command on a complex, or one gesture's sets on anything else. */
interface Drag {
  /** The gesture of its sets; undefined for an interactive command. */
  gesture?: number
  wrote: boolean
}

const COMPLEX_DRAG = 'ubertopo.complex.drag'
/** `value`s a widget can draw; every other kind is shown as read-only text. */
const DRAWN = new Set(['Bool', 'Int', 'Float', 'String', 'Enum', 'Flags', 'Vec2', 'Vec3', 'Vec4'])

const withoutSelector = (path: string) => path.replace(/\[[^\][]*\]$/, '')

function property(meta: PathMeta): ToolProperty {
  const items = Object.fromEntries((meta.items ?? []).map((i) => [i.key, i.value]))
  const zeros = (n: number) => new Array(n).fill(0)
  const make: Record<string, () => unknown> = {
    Bool : () => new BoolProperty(false),
    Int  : () => new IntProperty(0),
    Float: () => new FloatProperty(0),
    Enum : () => new EnumProperty(undefined, items as never),
    Flags: () => new FlagProperty(0, items as never),
    Vec2 : () => new Vec2Property(zeros(2) as never),
    Vec3 : () => new Vec3Property(zeros(3) as never),
    Vec4 : () => new Vec4Property(zeros(4) as never),
  }
  const prop = (make[meta.kind]?.() ?? new StringProperty('')) as ToolProperty & Record<string, unknown>
  prop.apiname = meta.name
  prop.uiname = meta.uiName
  prop.description = meta.description
  /* The model makes the text, so path.ux has no unit to convert. */
  prop.baseUnit = prop.displayUnit = 'none'
  prop.range = [meta.hardMin ?? -1e17, meta.hardMax ?? 1e17]
  if (meta.softMin !== undefined && meta.softMax !== undefined) prop.uiRange = [meta.softMin, meta.softMax]
  if (meta.step !== undefined) prop.step = meta.step
  if (meta.precision !== undefined) prop.decimalPlaces = meta.precision
  if (meta.subtype === 'Color') prop.subtype = PropSubTypes.COLOR as never
  if (meta.readOnly || !DRAWN.has(meta.kind)) prop.flag |= PropFlags.READ_ONLY
  return prop
}

export class CoredccModel implements PathModel<never> {
  private readonly described = new Map<string, {info: ModelPathInfo; meta: PathMeta}>()
  private drag?: Drag
  /** The last run written, and the gesture its sets share. */
  private run?: {id: string; gesture: number}

  constructor(readonly ctx: Context) {}

  /** Forgets every description, when coredcc's PathReader says one changed. */
  forget() {
    this.described.clear()
  }

  private look(path: string) {
    let known = this.described.get(path)
    if (known === undefined) {
      try {
        known = this.ask(path)
      } catch (error) {
        throw new DataPathError((error as Error).message, {cause: error})
      }
      this.described.set(path, known)
    }
    return known
  }

  private ask(path: string) {
    const meta = cdcc.meta(this.ctx, path)
    if (meta.kind === 'Component' || meta.kind === 'EnumKey') {
      const whole = this.look(withoutSelector(path))
      return {info: {prop: whole.info.prop, subkey: meta.kind === 'Component' ? meta.component : meta.key}, meta}
    }
    return {info: {prop: property(meta)}, meta}
  }

  describe(_ctx: never, path: string): ModelPathInfo {
    return this.look(path).info
  }

  getValue(_ctx: never, path: string): unknown {
    const value = cdcc.get(this.ctx, path)
    const {kind} = this.look(path).meta
    return DRAWN.has(kind) || kind === 'Component' || kind === 'EnumKey' ? value : cdcc.format(this.ctx, path)
  }

  setValue(_ctx: never, path: string, value: unknown, run?: string) {
    const v = (typeof value === 'object' ? Array.from(value as ArrayLike<number>) : value) as Writable
    if (this.drag === undefined) {
      cdcc.set(this.ctx, path, v, this.gestureOf(run))
      return
    }
    if (this.drag.gesture !== undefined) cdcc.set(this.ctx, path, v, this.drag.gesture)
    /* After an undo took the command back there is none open, and coredcc refuses the write. */
    else cdcc.writeInteractive(this.ctx, path, v)
    this.drag.wrote = true
  }

  private gestureOf(run: string | undefined): number | undefined {
    if (run === undefined) return undefined
    if (this.run?.id !== run) this.run = {id: run, gesture: cdcc.beginGesture(this.ctx)}
    return this.run.gesture
  }

  beginInteractive(_ctx: never, path: string): Drag {
    const block = /^@block\(ubertopo, [^)]*\)/.exec(this.look(path).meta.canonical)?.[0]
    if (block !== undefined) cdcc.beginInteractive(this.ctx, COMPLEX_DRAG, {block: new cdcc.Ref(block)})
    return (this.drag = {gesture: block === undefined ? cdcc.beginGesture(this.ctx) : undefined, wrote: false})
  }

  endInteractive(_ctx: never, token: unknown, cancelled: boolean) {
    const drag = token as Drag
    this.drag = undefined
    if (drag.gesture !== undefined) {
      if (cancelled && drag.wrote) cdcc.cancelGesture(this.ctx, drag.gesture)
    } else if (cdcc.interactiveId(this.ctx) === COMPLEX_DRAG) {
      if (cancelled || !drag.wrote) cdcc.cancelInteractive(this.ctx)
      else cdcc.commitInteractive(this.ctx)
    }
  }

  formatNumber(_ctx: never, path: string, value: number, opts?: {exact?: boolean}): string {
    if (!opts?.exact) return cdcc.formatAs(this.ctx, path, value)
    /* formatAs has no precision. 15 places are the most coredcc writes, and the text names its unit. */
    return cdcc.formatUnit(value, {...this.look(path).meta, precision: 15})
  }

  parseNumber(_ctx: never, path: string, text: string): number {
    try {
      return cdcc.parse(this.ctx, path, text) as number
    } catch {
      return NaN
    }
  }
}
