// Runs the spike's cases (spike.ts) after build.mjs, one process each: node spikes/plugins/run.mjs [case,...]
import {spawnSync} from 'node:child_process'
import {mkdirSync, rmSync} from 'node:fs'
import {dirname, join, resolve} from 'node:path'
import {fileURLToPath} from 'node:url'

import {bundle, generateBindings, root} from '../../tools/bundle-ts.mjs'

const here = dirname(fileURLToPath(import.meta.url))
const out = join(root, 'build/plugin-spike')
const gen = join(out, 'gen')
const addon = join(out, 'forgedcc.node')
rmSync(gen, {recursive: true, force: true})
mkdirSync(gen, {recursive: true})
if (generateBindings(addon, gen, out, 'pipe') !== 0) throw new Error('generating the bindings failed')
const js = join(out, 'spike.mjs')
if (bundle(join(here, 'spike.ts'), js, gen) !== 0) process.exit(1)
const names = process.argv[2]?.split(',') ?? ['one', 'replace', 'replaceNamed', 'inputs', 'keepColumn', 'many', 'unloadHeld', 'unloadCleared', 'unloadColumn']
for (const name of names) {
  const r = spawnSync(process.execPath, [js], {
    encoding: 'utf8', timeout: 60_000,
    env: {...process.env, FORGEDCC_ADDON: addon, FORGEDCC_OUT: out, FORGEDCC_ROOT: root, SPIKE_CASE: name},
  })
  const code = r.status === null ? r.signal : r.status > 255 ? '0x' + r.status.toString(16) : r.status
  console.log(`== ${name}: exit ${code}\n${(r.stdout + r.stderr).replace(/^ℹ .*\n?/gm, '').trim().slice(-2500)}`)
}
