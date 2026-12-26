/**
 * The plugins of a session, in the worker. A plugin belongs to one coredcc, and each document has its own. So every document
 * that is made or opened gets all of them, and loading one with no document open loads it into an empty one, which the
 * next file is opened in.
 */
import * as cdcc from 'coredcc-script'
import {ScriptError, type Context, type PluginList, type Session} from 'coredcc-script'

import {Refusal, refusalOf} from '../errors.ts'
import {newEmptySession, newSession} from '../host_session.ts'
import type {BuiltPlugin, LoadedPlugin} from './records.ts'

/** Told of a plugin that a new document could not get. It is in the list no more. */
export type OnLost = (plugin: LoadedPlugin, why: string) => void

export class PluginSet {
  private list: LoadedPlugin[] = []
  /** A document that nobody has opened, with all plugins. */
  private spare: Session | undefined
  private changed = false

  constructor(private readonly onLost: OnLost) {}

  /** In the order they were first loaded. */
  get all(): readonly LoadedPlugin[] {
    return this.list
  }

  /** The list, if it changed since this was last called. */
  takeChange(): LoadedPlugin[] | undefined {
    const {changed} = this
    this.changed = false
    return changed ? this.list : undefined
  }

  /** Loads a plugin into the document of @p ctx, if one is open, in the place of the version that is there. */
  load(ctx: Context | undefined, {id, dll, path, optimize}: Omit<BuiltPlugin, 'compiled' | 'warnings'>, loads = this.find(id)?.loads ?? 0): LoadedPlugin {
    const {commands} = cdcc.loadPlugin(this.contextFor(ctx), dll)
    const plugin = {id, dll, path, optimize, loads: loads + 1, commands}
    this.list = this.find(id) ? this.list.map((p) => (p.id === id ? plugin : p)) : [...this.list, plugin]
    this.changed = true
    return plugin
  }

  /** Removes one, and returns it. */
  remove(ctx: Context | undefined, id: string): LoadedPlugin {
    const plugin = this.find(id)
    if (!plugin) {
      const ids = this.list.map((p) => p.id)
      throw new Refusal('NotFound', `no plugin '${id}' is loaded: ${ids.length > 0 ? `there are ${ids.join(', ')}` : 'there is none'}`)
    }
    cdcc.removePlugin(this.contextFor(ctx), id)
    this.list = this.list.filter((p) => p !== plugin)
    this.changed = true
    return plugin
  }

  /** Whether this forgedcc can load plugins, and if not why. */
  support(ctx: Context | undefined): Pick<PluginList, 'supported' | 'reason'> {
    return cdcc.plugins(this.contextFor(ctx))
  }

  /** The catalog's entries of the commands with these ids. */
  entries(ctx: Context | undefined, ids: readonly string[]) {
    return cdcc.apiCatalog(this.contextFor(ctx)).commands.filter(({id}) => ids.includes(id))
  }

  /** A new document with the plugins. */
  newSession(): Session {
    this.dropSpare()
    return this.equip(newSession())
  }

  /** An empty document with the plugins, for a file to be loaded into. */
  emptySession(): Session {
    const {spare} = this
    this.spare = undefined
    return spare ?? this.equip(newEmptySession())
  }

  close() {
    this.dropSpare()
  }

  private find(id: string) {
    return this.list.find((p) => p.id === id)
  }

  private contextFor(ctx: Context | undefined): Context {
    if (ctx) {
      /* It would miss what happens to the open document. */
      this.dropSpare()
      return ctx
    }
    this.spare = this.emptySession()
    return this.spare.ctx
  }

  private dropSpare() {
    this.spare?.[Symbol.dispose]()
    this.spare = undefined
  }

  private equip(session: Session): Session {
    for (const plugin of this.list) {
      try {
        cdcc.loadPlugin(session.ctx, plugin.dll)
      } catch (e) {
        if (!(e instanceof ScriptError)) throw e
        /* A document never needs a plugin, so it opens without. */
        this.list = this.list.filter((p) => p !== plugin)
        this.changed = true
        this.onLost(plugin, refusalOf(e).message)
      }
    }
    return session
  }
}
