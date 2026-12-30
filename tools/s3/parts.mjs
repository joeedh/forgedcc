// A preset's tests shared out over several machines (`tools/s3.mjs --part`; docs/building.md, "CI").
// - `build`: the tests that need more than the built programs, on the machine that built them: Node, the compiler, the
//   build tree. All whose command isn't a program of the build.
// - `<k>/<n>`: the k-th of n shares of the others. They need the programs and the repository's files, no toolchain.
import path from 'node:path'

/** `text` as a part, or null: {build: true}, or {index, count} with index from 0. */
export function parsePart(text) {
  if (text === 'build') return {build: true}
  const m = /^(\d+)\/(\d+)$/.exec(text)
  const [index, count] = m ? [Number(m[1]) - 1, Number(m[2])] : [-1, 0]
  return index >= 0 && index < count ? {index, count} : null
}

/** A test's share, from its name alone: a new test moves no other one, so each machine's kept shaders stay useful. */
export function shareOf(name, count) {
  let h = 2166136261
  for (let i = 0; i < name.length; i++) h = Math.imul(h ^ name.charCodeAt(i), 16777619) >>> 0
  h = Math.imul(h ^ (h >>> 15), 2246822507) >>> 0
  return ((h ^ (h >>> 13)) >>> 0) % count
}

/** The tests of `part`, from ctest's list (`--show-only=json-v1`, its `tests`). Every test is in just one part. */
export function testsOf(part, tests, buildDir) {
  const norm = (p) => path.normalize(p).replace(/\\/g, '/').toLowerCase()
  const build = norm(buildDir) + '/'
  const program = (t) => t.command !== undefined && norm(t.command[0]).startsWith(build)
  return tests.filter((t) => (part.build ? !program(t) : program(t) && shareOf(t.name, part.count) === part.index))
}
