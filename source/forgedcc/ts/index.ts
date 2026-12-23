/**
 * forgedcc's TS library for scripts, imported as `forgedcc-script`
 * (docs/plans/2026-12-22-script-geometry.md §3.9). It re-exports UberTopo's `dcc/ts` (keys, views,
 * iterators, picks as keys) and adds forgedcc's helpers over coredcc's TS layer.
 */
export * from 'ubertopo-dcc'
export {
  dropView,
  makeComplex,
  setPositions,
  topology,
  type MadeComplex,
  type MakeOptions,
  type MeshArrays,
  type SetPositionsOptions,
} from './geometry.ts'
export {complexOf, objectPath, pickKey, type PickedKey} from './pick.ts'
