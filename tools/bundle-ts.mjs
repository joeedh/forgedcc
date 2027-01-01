// Turning forgedcc's TypeScript into scripts that Node runs against a given forgedcc.node: the bindings'
// TypeScript generated from the addon, and esbuild over it with coredcc's, UberTopo's and forgedcc's libraries.
// tests/node/run.mjs and tools/headless.mjs share it. litestl's TS runtime is taken from the litestl the image is
// built with (UberTopo's), not coredcc's own extern/litestl.
import {spawnSync} from 'node:child_process'
import {existsSync} from 'node:fs'
import {dirname, join, resolve} from 'node:path'
import {fileURLToPath} from 'node:url'

export const root = resolve(dirname(fileURLToPath(import.meta.url)), '..')
/** Where the dev dependencies are installed. */
export const testsNode = join(root, 'tests/node')

const runtime = join(root, 'extern/UberTopo/source/litestl/binding/typescriptRuntime/index.ts')
const coredccTs = join(root, 'extern/coredcc/source/coredcc/bind/ts')
/** coredcc's TS library for scripts, `coredcc-script`. */
export const coredccScript = join(coredccTs, 'index.ts')
const genPaths = join(coredccTs, 'gen_paths.ts')
const genScript = join(coredccTs, 'gen.ts')
/* forgedcc's TS library and UberTopo's, which it re-exports (docs/plans/2026-12-22-script-geometry.md §3.9). */
export const forgedccTs = join(root, 'source/forgedcc/ts/index.ts')
const ubertopoTs = join(root, 'extern/UberTopo/source/ubertopo/dcc/ts/index.ts')
/* Compiling C++ plugins (docs/plugins.md): entry points of their own, as they need Node. */
const pluginBuild = {
  'coredcc-script/plugin_build/index.ts': join(coredccTs, 'plugin_build/index.ts'),
  'ubertopo-dcc/plugin_build.ts': join(dirname(ubertopoTs), 'plugin_build.ts'),
  'forgedcc-script/plugin_build.ts': join(dirname(forgedccTs), 'plugin_build.ts'),
}

/** Makes the index of what a script can call (docs/mcp.md). */
export const scriptApi = join(root, 'tools/script-api.mjs')

/** The folders and files that a bundle is made from. The MCP server's tool `guide` has the texts of the documents. */
export const sources = [
  dirname(runtime), coredccTs, dirname(ubertopoTs), dirname(forgedccTs), join(testsNode, 'package-lock.json'),
  ...['headless.md', 'headless/methods.md', 'plugins.md', 'scripting-geometry.md', 'scripting/procedural-graphs.md', 'scripting/procedural-water.md', 'scripting/procedural-bridges.md'].map((f) => join(root, 'docs', f)),
  scriptApi, fileURLToPath(import.meta.url),
]

export const tsc = join(testsNode, 'node_modules', 'typescript', 'bin', 'tsc')
const esbuild = join(testsNode, 'node_modules', 'esbuild', 'bin', 'esbuild')
/* The MCP server's SDK. The sources that import it are outside tests/node, so both tools have to be told where it is. */
const packages = join(testsNode, 'node_modules')
const mcpSdk = join(packages, '@modelcontextprotocol/server')
export const installed = () => [tsc, esbuild, mcpSdk].every((f) => existsSync(f))

/* Seconds: a preparing step takes a few. */
const stepLimit = 60

/** Runs a script with Node, up to @p tries times if it hangs, and returns its exit code. */
export function run(args, {tries = 1, stdio = 'inherit', env = process.env} = {}) {
  for (let i = 1; ; i++) {
    const r = spawnSync(process.execPath, args, {stdio, env, timeout: stepLimit * 1000})
    if (r.error) console.error(`${r.error.message}: ${args[0]} (limit ${stepLimit} s)`)
    if (r.error?.code !== 'ETIMEDOUT' || i >= tries) return r.status ?? 1
    console.error(`trying it again (${i + 1} of ${tries})`)
  }
}

/** Bundles @p entry into @p outfile, with the bindings generated into @p gen and more options for esbuild. Returns the exit code. */
export function bundle(entry, outfile, gen, stdio = 'inherit', more = []) {
  const aliases = [
    `--alias:@litestl/typescript-runtime=${runtime}`,
    `--alias:coredcc-script/gen_paths.ts=${genPaths}`,
    `--alias:coredcc-script=${coredccScript}`,
    `--alias:coredcc-gen=${gen}`,
    `--alias:forgedcc-script=${forgedccTs}`,
    `--alias:ubertopo-dcc=${ubertopoTs}`,
    ...Object.entries(pluginBuild).map(([name, file]) => `--alias:${name}=${file}`),
  ]
  /* The native esbuild, as coredcc's tests/wasm has: esbuild-wasm now and then never exited on CI (docs/debugging.md,
   * "forgedcc_smoke times out in esbuild"). A bundle that times out is still tried once more. */
  return run(
    [
      esbuild,
      entry, '--bundle', '--platform=node', '--format=esm', '--target=node20', '--loader:.md=text',
      /* Not the tsconfig.json that tools/editor.mjs writes for editors: esbuild would follow its paths. */
      '--tsconfig-raw={}',
      ...aliases, ...more, `--outfile=${outfile}`, '--log-level=warning',
    ],
    {tries: 2, stdio, env: {...process.env, NODE_PATH: packages}}
  )
}

/** The compiler options' `paths` that say the same as the aliases. */
export const typePaths = (gen) => ({
  '@litestl/typescript-runtime': [runtime],
  'coredcc-script': [coredccScript],
  'coredcc-script/gen_paths.ts': [genPaths],
  'coredcc-gen/*': [join(gen, '*')],
  'forgedcc-script': [forgedccTs],
  'ubertopo-dcc': [ubertopoTs],
  ...Object.fromEntries(Object.entries(pluginBuild).map(([name, file]) => [name, [file]])),
  '@modelcontextprotocol/server': [join(mcpSdk, 'dist/index.d.mts')],
  '@modelcontextprotocol/server/stdio': [join(mcpSdk, 'dist/stdio.d.mts')],
})

/** The options that the TypeScript is checked with, by tests/node/run.mjs and in an editor (tools/editor.mjs). */
export const compilerOptions = (gen) => ({
  target: 'ES2022',
  module: 'ESNext',
  moduleResolution: 'bundler',
  strict: true,
  noEmit: true,
  skipLibCheck: true,
  isolatedModules: true,
  allowImportingTsExtensions: true,
  lib: ['ES2022', 'DOM', 'ESNext.Disposable'],
  types: ['node'],
  typeRoots: [join(packages, '@types')],
  paths: typePaths(gen),
})

/** Writes the bindings' TypeScript into @p gen with coredcc's generator, run against @p addon. Its bundle goes to @p out. */
export function generateBindings(addon, gen, out, stdio = 'inherit') {
  const genBundle = join(out, 'gen.mjs')
  /* The third argument names a WASM module's manager export; an addon ignores it. */
  return bundle(genScript, genBundle, gen, stdio) || run([genBundle, addon, gen, 'unused'], {stdio})
}
