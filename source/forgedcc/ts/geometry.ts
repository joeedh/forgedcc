/**
 * forgedcc's geometry helpers for scripts (docs/plans/2026-12-22-script-geometry.md §3.9): UberTopo
 * complexes made, edited and read through commands and the datapath, with typed arrays in and out.
 *
 * Views: `topology(ctx, name)` gives the complex's cached view while it is current, and a new one
 * once the complex has changed. The helpers here that edit a complex drop its view. A script that
 * edits by `cdcc.run` itself gets a stale view, which throws StaleView at its next column load: it
 * never gives wrong answers.
 */
import type {Context} from 'coredcc-script'
import {DatapathSource, Topology} from 'ubertopo-dcc'

const views = new WeakMap<Context, Map<string, Topology>>()

/** The view of the complex `complexes["<name>"]` at its current version. Throws ViewGone when there
 * is no such complex. */
export function topology(ctx: Context, name: string): Topology {
  let byName = views.get(ctx)
  if (byName === undefined) {
    byName = new Map()
    views.set(ctx, byName)
  }
  const cached = byName.get(name)
  if (cached !== undefined) {
    try {
      if (cached.isCurrent()) return cached
    } catch {
      /* gone or replaced: a new source says which */
    }
  }
  const view = Topology.open(new DatapathSource(ctx, name))
  byName.set(name, view)
  return view
}

/** Forgets the cached view of a complex, after an edit. */
export function dropView(ctx: Context, name: string) {
  views.get(ctx)?.delete(name)
}
