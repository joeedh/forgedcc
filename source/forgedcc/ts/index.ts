/**
 * forgedcc's TS library for scripts, imported as `forgedcc-script`
 * (docs/plans/2026-12-22-script-geometry.md §3.9). It re-exports UberTopo's `dcc/ts` (keys, views,
 * iterators, picks as keys) and adds forgedcc's helpers over coredcc's TS layer.
 */
export * from 'ubertopo-dcc'
export {allowCrossing, forbidCrossing, type CrossingChange, type CrossingOptions} from './crossing.ts'
export {
  addFace,
  box,
  cutBands,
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
  triangulate,
  uvCoords,
  type AddFaceOptions,
  type BandOptions,
  type ColumnDomain,
  type ColumnInfo,
  type ColumnType,
  type ColumnValues,
  type CutBands,
  type DividedFaces,
  type Extruded,
  type MadeComplex,
  type MakeComplexOptions,
  type MakeOptions,
  type MeshArrays,
  type OperatorOptions,
  type Place,
  type PrismShape,
  type ReadColumnOptions,
  type ReadDomain,
  type SetColumnOptions,
  type SetPositionsOptions,
  type TriangulateOptions,
} from './geometry.ts'
export {
  generatedOverlaps,
  updateGenerated,
  type GeneratedOverlapOptions,
  type GeneratedOverlaps,
  type GeneratedUpdate,
  type OverlapGroup,
  type OverlappingPair,
  type UncomparedTables,
} from './generated.ts'
export {objectMaterials, type MaterialStep, type ObjectMaterials, type PartMaterial} from './materials.ts'
export {complexOf, elementPath, objectPath, pickKey, type PickedKey} from './pick.ts'
export {nodeTypeInfo, type NodeInput, type NodeTypeInfo} from './node_types.ts'
export {rowsOf, type PartRow} from './rows.ts'
export {shadeFlat, shadeSmooth} from './shading.ts'
export {closeGroups, groupDepth, recover, undoGroup, withInteractive, type Recovered} from './steps.ts'
