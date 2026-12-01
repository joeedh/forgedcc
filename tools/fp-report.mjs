#!/usr/bin/env node
// The floating-point report of one build configuration (S3; docs/plans/2026-12-01-s3-one-native-image.md),
// from compile_commands.json. Ported from coredcc's tools/ubertopo-spike.mjs.
//
//   node tools/fp-report.mjs <build dir> <config>      e.g. build/native-clang Debug
//
// It fails when:
// - a TU has /arch:, -mfma or -march (they would let clang-cl's /fp:precise contract to FMA);
// - CL or _CL_ is set, since the compiler reads flags from them that compile_commands.json can't show;
// - a group's FP flags differ from UberTopo's own, other than by a stricter no-contraction;
// - a TU comes from coredcc's own extern/litestl (the image has one litestl: UberTopo's).
// Prints the report; exits 1 on a failure.
import {readFileSync} from 'node:fs'
import path from 'node:path'
import {fileURLToPath} from 'node:url'

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..')

/** The report's lines and its failures, for `dir` and `config`. */
export function fpReport(dir, config, env = process.env) {
  const lines = []
  const failures = []
  const db = JSON.parse(readFileSync(path.join(dir, 'compile_commands.json'), 'utf8'))
  const norm = (p) => p.replace(/\\/g, '/').toLowerCase()
  const under = (rel) => norm(path.join(root, rel)) + '/'
  const groups = [
    ['coredcc own litestl', under('extern/coredcc/extern/litestl')],
    ['UberTopo', under('extern/UberTopo/source/ubertopo')],
    ['litestl', under('extern/UberTopo/source/litestl')],
    ['coredcc', under('extern/coredcc/source')],
    ['coredcc tests', under('extern/coredcc/tests')],
    ['forgedcc', under('source')],
  ]
  /* Multi-Config lists every TU once per configuration; the object's folder names it. */
  const inConfig = (e) => norm(e.output ?? e.command ?? '').includes(`/${config.toLowerCase()}/`)
  const seen = new Map(groups.map(([name]) => [name, new Map()]))
  let other = 0
  for (const e of db.filter(inConfig)) {
    const file = norm(e.file)
    const group = groups.find(([, prefix]) => file.startsWith(prefix))
    if (!group) {
      other++
      continue
    }
    const words = (e.command ?? e.arguments.join(' ')).split(/\s+/)
    if (words.some((w) => /^(\/arch:|-mfma|-march)/.test(w))) failures.push(`${e.file}: /arch:, -mfma or -march`)
    const fp = words.filter((w) => /^(\/fp:|-ffp-|-fno-fast-math|-ffast-math|\/clang:-ffp)/.test(w))
    const key = [...new Set(fp)].sort().join(' ') || '(none)'
    const counts = seen.get(group[0])
    counts.set(key, (counts.get(key) ?? 0) + 1)
  }
  const flagsOf = (name) => [...seen.get(name).keys()]
  const reference = flagsOf('UberTopo')
  if (reference.length !== 1) failures.push(`UberTopo's own TUs don't agree on FP flags: ${reference.join(' | ')}`)
  /* UberTopo's flags, or those plus a stricter no-contraction (coredcc's bvh kernels have it). */
  const stricter = new Set(['/clang:-ffp-contract=off', '-ffp-contract=off', '-fno-fast-math'])
  const ok = (key) => {
    const want = reference[0].split(' ')
    const have = key.split(' ')
    return want.every((w) => have.includes(w)) && have.every((w) => want.includes(w) || stricter.has(w))
  }
  for (const [name, counts] of seen) {
    const total = [...counts.values()].reduce((a, b) => a + b, 0)
    lines.push(`FP ${name}: ${total ? [...counts].map(([k, n]) => `${n} TUs ${k}`).join('; ') : 'no TUs'}`)
    if (name === 'coredcc own litestl') {
      if (total) failures.push(`${total} TUs from coredcc's own extern/litestl: the image must have one litestl`)
    } else if (total && flagsOf(name).some((k) => !ok(k))) {
      failures.push(`${name}'s FP flags differ from UberTopo's (${reference[0]}) other than by being stricter`)
    }
  }
  lines.push(`FP: ${other} TUs outside the groups (generated or third-party)`)
  for (const v of ['CL', '_CL_']) {
    if (env[v]) failures.push(`${v} is set (${env[v]}): its flags don't show in compile_commands.json`)
  }
  lines.push(failures.length ? `FP: FAILED\n  ${failures.join('\n  ')}` : 'FP: passed (one litestl; every group has UberTopo\'s flags; no FMA targets)')
  return {lines, failures}
}

if (path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const [dir, config] = process.argv.slice(2)
  if (!dir || !config) {
    console.error('usage: node tools/fp-report.mjs <build dir> <Debug|RelWithDebInfo>')
    process.exit(2)
  }
  const {lines, failures} = fpReport(path.resolve(dir), config)
  console.log(lines.join('\n'))
  process.exit(failures.length ? 1 : 0)
}
