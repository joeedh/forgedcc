/** C++ plugins (docs/plugins.md). The front process has compiled what `plugin.load` loads (plugins/compiler.ts). */
/// <reference path="../markdown.d.ts" />
import {existsSync, readFileSync} from 'node:fs'
import {join} from 'node:path'

import {pluginDescription} from 'forgedcc-script/plugin_build.ts'

import pluginGuide from '../../../../../docs/plugins.md'
import {ParamsError, Refusal} from '../errors.ts'
import type {LoadedPlugin} from '../plugins/records.ts'
import type {Server} from '../server.ts'
import type {Style} from '../style.ts'
import {method} from './method.ts'

/** The first example of the guide, which is a whole plugin. */
const example = () => /```cpp\r?\n([^]*?)```/.exec(pluginGuide)?.[1] as string

/** One header of each library that a plugin can use, as it includes them. */
const headers = {
  coredcc: 'coredcc/plugin/plugin.h',
  litestl: 'litestl/binding/binding.h',
  ubertopo: 'ubertopo/dcc/complex_ops.h',
  renderkit: 'renderkit/renderkit.h',
  forgedcc: 'forgedcc/host/host.h',
}

/** The folders that hold them, from the build description's list of include folders. */
function headerFolders(description: string) {
  const {includes} = JSON.parse(readFileSync(description, 'utf8')) as {includes: {path: string}[]}
  return Object.fromEntries(
    Object.entries(headers).map(([library, header]) => [library, includes.find(({path}) => existsSync(join(path, header)))?.path])
  )
}

/** Runs @p change, which loads or removes the plugin @p id, and tells the open document. */
function changePlugin({plugins, document}: Server, id: string, change: () => LoadedPlugin): LoadedPlugin {
  if (!document) return change()
  const had = plugins.all.some((p) => p.id === id && p.nodes.length > 0)
  let plugin: LoadedPlugin | undefined
  document.whilePluginsChange(() => {
    plugin = change()
    return {nodesChanged: had || plugin.nodes.length > 0}
  })
  return plugin as LoadedPlugin
}

const load = (style: Style) =>
  method({
    name: style.name('plugin.load'),
    description:
      `Compiles a C++ plugin and loads it, or puts it in the place of the version that is loaded. Its commands are then run with ${style.name('command.run')}, listed by ${style.name('catalog')} and undone like any other. ` +
      'Its nodes can be added to procedural graphs by the type that the result gives, such as proc.plugin.mytools.fin. ' +
      'It is for an operation or a shape that no command, no node and no script function offers, or that a script is too slow for: look for those first. ' +
      (style.frontEnd === 'mcp' ? 'Before you write one, read the topic "plugins" of guide, and for a node "cpp_nodes" as well. ' : '') +
      "Returns its commands with their inputs, and its nodes with their inputs, outputs and parameters. A plugin that doesn't compile is refused with the compiler's errors, their files and lines. " +
      'Graphs that use its nodes are run the next time that something shows the document, not by this. A document has only the names of node types, never the plugin, so keep the source with it. ' +
      'Compiling takes a few seconds, and longest the first time after forgedcc was built. A plugin that did not change is not compiled again.',
    params: {
      path: {type: 'string', description: `The plugin's .cc file, or a folder whose .cc files are one plugin. ${style.relativePath}`},
      code: {type: 'string', description: 'The source text, in place of a path. It is kept in a file, which the result and errors name, and which is deleted once nobody used it for 30 days. So give a path for a plugin whose nodes a saved document uses.'},
      id: {type: 'string', description: "The id that the plugin must have in its COREDCC_PLUGIN. Any will do if it isn't given."},
      optimize: {type: 'boolean', description: 'Compile with optimization, for work on large data. This takes the compiler longer.'},
    },
    run(server, {path, code}) {
      if ((path === undefined) === (code === undefined)) throw new ParamsError(`${style.name('plugin.load')} takes either path or code`)
      const {plugins, compiled, document} = server
      if (!compiled) throw new Error('the plugin was not compiled')
      if ('cannot' in compiled) throw new Refusal('Unsupported', plugins.support(document?.ctx).reason ?? compiled.cannot)
      const {built} = compiled
      const {id, path: from, loads, commands, nodes} = changePlugin(server, built.id, () => plugins.load(document?.ctx, built))
      const {compiled: anew, warnings} = built
      return {
        id,
        path: from,
        loads,
        compiled: anew,
        commands: plugins.entries(document?.ctx, commands),
        nodes: plugins.nodeTypes(document?.ctx, nodes),
        warnings: warnings.length > 0 ? warnings : undefined,
      }
    },
  })

const list = (style: Style) =>
  method({
    name: style.name('plugin.list'),
    description: 'Lists the C++ plugins that are loaded: id, source file or folder, commands, the types of its nodes for graphs, and how many versions were loaded in this session.',
    run: ({plugins}) => plugins.all.map(({id, path, optimize, loads, commands, nodes}) => ({id, path, optimize, loads, commands, nodes})),
  })

const remove = (style: Style) =>
  method({
    name: style.name('plugin.remove'),
    description:
      'Removes a C++ plugin with its commands and nodes. What the commands did can still be undone. A graph that uses its nodes keeps them with their values and links, but gives an error until the plugin is loaded again. It runs no graph.',
    params: {id: {type: 'string', description: `The plugin's id, as ${style.name('plugin.list')} gives it.`}},
    required: ['id'],
    run(server, params) {
      const wanted = params.id as string
      const {id, commands, nodes} = changePlugin(server, wanted, () => server.plugins.remove(server.document?.ctx, wanted))
      return {id, commands, nodes}
    },
  })

const info = (style: Style) =>
  method({
    name: style.name('plugin.info'),
    description:
      'Says whether this forgedcc can load C++ plugins, and if not why. Gives the folders with the headers that a plugin can include' +
      (style.frontEnd === 'mcp' ? '.' : ', and the source of a whole example.'),
    run({plugins, document, options}) {
      const {supported, reason} = plugins.support(document?.ctx)
      const description = pluginDescription(options.addon)
      const why = supported ? (existsSync(description) ? undefined : `there is no build description ${description}`) : reason
      if (!supported || why !== undefined) return {supported: false, reason: why}
      return {
        supported: true,
        headers: headerFolders(description),
        example: style.frontEnd === 'mcp' ? 'The topic "plugins" of guide has one with a command, and "cpp_nodes" one with a node for graphs.' : example(),
      }
    },
  })

export const pluginMethods = (style: Style) => [load(style), list(style), remove(style), info(style)]
