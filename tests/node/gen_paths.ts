// Writes the document's typed paths and commands (coredcc's gen-paths) for forgedcc's kits:
//   node gen_paths.mjs <forgedcc.node> <out.ts>
// run.mjs writes them to <out>/gen/forgedcc/paths.ts, imported as `coredcc-gen/forgedcc/paths`.
import {mkdirSync, writeFileSync} from 'node:fs'
import {createRequire} from 'node:module'
import {dirname, resolve} from 'node:path'

import * as cdcc from 'coredcc-script'
import {generatePaths} from 'coredcc-script/gen_paths.ts'
import * as fd from 'coredcc-gen/forgedcc/functions'
import type {Host} from 'coredcc-gen/forgedcc/Host'

const [addonPath, out] = process.argv.slice(2)
cdcc.load(createRequire(import.meta.url)(resolve(addonPath)) as object)
const host = fd.newDocument() as Host
const session = new cdcc.Session(host, fd.context(host) as cdcc.Context)
const text = generatePaths(cdcc.apiCatalog(session.ctx))
if (text !== generatePaths(cdcc.apiCatalog(session.ctx))) throw new Error('gen-paths: not deterministic')
mkdirSync(dirname(out), {recursive: true})
writeFileSync(out, text)
session[Symbol.dispose]()
