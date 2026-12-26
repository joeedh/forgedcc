/**
 * forgedcc's TS library for scripts, imported as `forgedcc-script`
 * (docs/plans/2026-12-22-script-geometry.md §3.9). It re-exports UberTopo's `dcc/ts` (keys, views,
 * iterators, picks as keys) and adds forgedcc's helpers over coredcc's TS layer.
 */
export * from 'ubertopo-dcc'
export {
  addFace,
  box,
  cutHole,
  dropView,
  ensureColumn,
  extrude,
  listColumns,
  makeComplex,
  prism,
  readColumn,
  setColumn,
  setPositions,
  topology,
  uvCoords,
  type AddFaceOptions,
  type ColumnDomain,
  type ColumnInfo,
  type ColumnType,
  type ColumnValues,
  type Extruded,
  type MadeComplex,
  type MakeOptions,
  type MeshArrays,
  type OperatorOptions,
  type PrismShape,
  type ReadColumnOptions,
  type ReadDomain,
  type SetColumnOptions,
  type SetPositionsOptions,
} from './geometry.ts'
export {updateGenerated, type GeneratedUpdate} from './generated.ts'
export {objectMaterials, type MaterialStep, type ObjectMaterials, type PartMaterial} from './materials.ts'
export {complexOf, elementPath, objectPath, pickKey, type PickedKey} from './pick.ts'
export {closeGroups, groupDepth, recover, undoGroup, withInteractive, type Recovered} from './steps.ts'
