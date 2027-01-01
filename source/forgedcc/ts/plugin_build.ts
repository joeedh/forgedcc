/**
 * Compiling C++ plugins for forgedcc (docs/plugins.md), imported as `forgedcc-script/plugin_build.ts`. An entry point of its own:
 * it needs Node's modules but not the bindings, so a process that never loads forgedcc can compile for one that does.
 *
 *     const build = await buildPlugin(addon, {path: 'mytools.cc'}) // addon: the path of forgedcc.node
 *     if (build.ok) loadPlugin(ctx, build.dll) // coredcc-script's, as removePlugin and plugins are
 *     else console.log(build.diagnostics)
 */
import {join, parse, resolve} from 'node:path'

import {
  addPluginBuildHandler,
  buildPlugin as compile,
  readBuildDescription,
  type PluginBuild,
  type PluginBuildOptions as CompileOptions,
} from 'coredcc-script/plugin_build/index.ts'
import {addUbertopoBuildHandler} from 'ubertopo-dcc/plugin_build.ts'

export type {Diagnostic, PluginBuild} from 'coredcc-script/plugin_build/index.ts'

/* Each copy of coredcc's module has its own handlers. Register the handler on the copy that provides `compile`. */
addUbertopoBuildHandler(addPluginBuildHandler)

/** coredcc's, but for the folder of the kept builds and the kits, which are the same for every plugin of forgedcc. */
export type PluginBuildOptions = Omit<CompileOptions, 'folder' | 'kits'>

const beside = (addon: string, suffix: string) => {
  const {dir, name} = parse(resolve(addon))
  return join(dir, name + suffix)
}

/** The build description of the image @p addon. An image that can't load plugins has none. */
export const pluginDescription = (addon: string) => beside(addon, '.plugin-host.json')

/** Where the builds for the image @p addon are kept. coredcc deletes old ones there, so nothing else may be in it. */
export const pluginBuilds = (addon: string) => beside(addon, '.plugin-builds')

/** Where the headless mode keeps the plugins that it is given as text (headless/plugins/code_files.ts). */
export const pluginCode = (addon: string) => beside(addon, '.plugin-code')

/**
 * Compiles the plugin at `options.path`, a file or a folder of them, for the image @p addon, or finds the build that was kept of
 * the same sources. What is wrong with the plugin is in the result. It throws for an image without a build description, a missing file
 * and a compiler that can't be started. The first plugin after each build of forgedcc takes longer, for the precompiled header.
 */
export async function buildPlugin(addon: string, options: PluginBuildOptions): Promise<PluginBuild> {
  const description = await readBuildDescription(pluginDescription(addon))
  return compile(description, {...options, folder: pluginBuilds(addon)})
}
