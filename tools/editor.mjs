// Sets up TypeScript in an editor (docs/building.md, "Editor"): generates the bindings' TypeScript from this
// checkout's forgedcc.node into build/editor/gen, and writes the root's tsconfig.json, which git ignores.
// Run it again when the bindings have changed.
//
//   node tools/editor.mjs [--addon <forgedcc.node>]
import {existsSync, mkdirSync, rmSync, writeFileSync} from 'node:fs'
import {join, resolve} from 'node:path'
import {parseArgs} from 'node:util'

import {bundle, compilerOptions, generateBindings, installed, root, run, testsNode} from './bundle-ts.mjs'

const fail = (message) => {
  console.error(`editor: ${message}`)
  process.exit(1)
}

const {values: opts} = parseArgs({options: {addon: {type: 'string'}}})
const addon = resolve(opts.addon ?? join(root, 'build/native-clang/source/forgedcc/RelWithDebInfo/forgedcc.node'))
if (!existsSync(addon)) fail(`there is no ${addon}: build the target forgedcc_napi first (docs/building.md)`)
if (!installed()) fail(`missing dev dependencies: run "npm ci" in ${testsNode}`)

const out = join(root, 'build/editor')
const gen = join(out, 'gen')
rmSync(gen, {recursive: true, force: true})
mkdirSync(gen, {recursive: true})
if (generateBindings(addon, gen, out) !== 0) fail('the bindings could not be generated')
/* The document's typed paths, as tests/node/run.mjs makes them. */
const paths = join(out, 'gen_paths.mjs')
if (bundle(join(testsNode, 'gen_paths.ts'), paths, gen) !== 0 || run([paths, addon, join(gen, 'forgedcc/paths.ts')]) !== 0) {
  fail('the typed paths could not be generated')
}

const config = {
  compilerOptions: {...compilerOptions(gen), allowJs: true, checkJs: false},
  include: ['source/forgedcc/ts/**/*.ts', 'tests/node/**/*.ts', 'tests/node/*.mjs', 'tools/**/*.mjs', 'build/editor/gen/**/*.ts'],
  exclude: ['**/node_modules'],
}
writeFileSync(join(root, 'tsconfig.json'), `// Written by tools/editor.mjs\n${JSON.stringify(config, null, 2)}\n`)
console.log('editor: wrote tsconfig.json')
