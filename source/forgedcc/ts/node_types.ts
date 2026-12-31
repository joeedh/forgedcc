/**
 * The types of nodes in graphs, for forgedcc's own files. C++ plugins can bring, change and take away node types while a
 * document is open (docs/plans/2026-12-31-plugin-graph-nodes.md). Nothing here runs a graph.
 */
import type {CatalogMember, Context} from 'coredcc-script'
import * as fd from 'coredcc-gen/forgedcc/functions'

import {readText} from './generated.ts'

/** An input of a node type. The rest is as in the catalog's inputs of commands. Those without a literal have only the first four. */
export interface NodeInput extends Partial<Omit<CatalogMember, 'kind'>> {
  name: string
  uiName: string
  /** The socket type, such as `float` or `proc.shape`. */
  type: string
  /** It may stay empty. */
  optional?: boolean
}

/** What a node of one type has. */
export interface NodeTypeInfo {
  /** The node type's name, such as `proc.plugin.mytools.fin`, as `cdcc.addGraphNode` takes it. */
  type: string
  inputs: NodeInput[]
  outputs: {name: string; uiName: string; type: string}[]
  params: CatalogMember[]
}

/** Nodes in the document whose type isn't registered. */
export interface MissingNodeType {
  type: string
  /** How many nodes have it. */
  nodes: number
  /** The names of up to 10 graphs with such a node. */
  graphs: string[]
}

/** Throws NotFound for a type that isn't registered. */
export const nodeTypeInfo = (ctx: Context, type: string) => JSON.parse(readText(fd.nodeTypeInfo(ctx, type))) as NodeTypeInfo

export const missingNodeTypes = (ctx: Context) => JSON.parse(readText(fd.missingNodeTypes(ctx))) as MissingNodeType[]

/** Another text whenever a node type was registered, replaced or removed. */
export const nodeTypesStamp = (ctx: Context) => readText(fd.nodeTypesStamp(ctx))
