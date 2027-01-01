/** Making, opening and saving documents. */
import * as cdcc from 'coredcc-script'
import type {Context, IoIssue, LoadReport, ReportList} from 'coredcc-script'

import {missingNodeTypes} from '../../node_types.ts'
import {OpenDocument} from '../document.ts'
import type {RecoveredFiles} from '../recovered.ts'
import type {Style} from '../style.ts'
import {documentMethod, method, type ParamSchema} from './method.ts'

const discard: ParamSchema = {
  type: 'boolean',
  description: 'Drop the unsaved changes of the open document. Without it, they make this a refusal.',
}

/* A broken file may have thousands of issues; the count says so. */
const listLimit = 100
const issuesOf = ({total, first}: ReportList<IoIssue>) => ({total, first: first.slice(0, listLimit)})

/** The types that no kit here reads, and how many blocks have each. */
function missingTypes(ctx: Context, report: LoadReport) {
  if (report.missingType === 0) return []
  const found = new Map<string, {type: string; kit: string | null; blocks: number}>()
  const count = (type: string, kit: string | null) => {
    const entry = found.get(type) ?? {type, kit, blocks: 0}
    entry.blocks++
    found.set(type, entry)
  }
  for (const e of cdcc.listPlaceholders(ctx).entries) {
    if (e.placeholder) count(e.type, e.kit)
    for (const a of e.attachments) count(a.type, a.kit)
  }
  return [...found.values()]
}

/** What to know of a file that was just opened, if changes were not saved when a server ended. */
function aboutRecovered(files: RecoveredFiles | undefined, path: string, style: Style) {
  if (!files) return {}
  const [itself, newer] = [files.about(path), files.newerThan(path)]
  const save = style.name('document.save')
  return {
    ...(itself && {
      recoveredFrom: {file: itself.file, time: itself.time, note: `This is a copy that was kept when a server ended. Give ${save} a path to save it in its own place.`},
    }),
    ...(newer && {
      recovered: {path: newer.path, time: newer.time, note: 'A server ended with changes of this document that were not saved. This file has them, and is newer than the one you opened.'},
    }),
  }
}

export const documentMethods = (style: Style) => [
  method({
    name: style.name('document.new'),
    description: 'Makes a new document with an empty scene, in place of the open one. Returns the id that other requests name it by.',
    params: {discard},
    run(server, params) {
      server.checkMayReplace(params.discard === true)
      return {document: server.replaceDocument(OpenDocument.make(server.plugins)).id}
    },
  }),
  method({
    name: style.name('document.open'),
    description:
      'Opens a file in place of the open document. Returns the id that other requests name it by, and what the load could not read. missingNodeTypes lists the types of nodes in graphs that are not there: those that start with proc.plugin. are from a C++ plugin, which has to be loaded. If it fails, the open document stays.',
    params: {path: {type: 'string', description: `The file. ${style.relativePath}`}, discard},
    required: ['path'],
    run(server, params) {
      server.checkMayReplace(params.discard === true)
      const {document, report} = OpenDocument.open(params.path as string, server.plugins)
      server.replaceDocument(document)
      return {
        document: document.id,
        path: document.file,
        blocks: report.records,
        missingTypes: missingTypes(document.ctx, report),
        missingNodeTypes: missingNodeTypes(document.ctx),
        missingBlocks: report.missingBlock,
        issues: issuesOf(report.issues),
        ...aboutRecovered(server.recovered, document.file as string, style),
      }
    },
  }),
  documentMethod(style, {
    name: style.name('document.save'),
    description: 'Saves the document, to its own file unless a path is given. An existing file is replaced. A path becomes the document\'s file.',
    params: {path: {type: 'string', description: `The file. ${style.relativePath}`}},
    run(document, params) {
      const {path, bytes, report} = document.save(params.path as string | undefined)
      return {path, bytes, issues: issuesOf(report.issues)}
    },
  }),
]
