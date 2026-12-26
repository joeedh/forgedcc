/** C++ plugins (docs/plugins.md). The front process has compiled what `plugin.load` loads (plugins/compiler.ts). */
/// <reference path="../markdown.d.ts" />
import {existsSync, readFileSync} from 'node:fs'
import {join} from 'node:path'

import {pluginDescription} from 'forgedcc-script/plugin_build.ts'

import pluginGuide from '../../../../../docs/plugins.md'
import {ParamsError, Refusal} from '../errors.ts'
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

const load = (style: Style) =>
  method({
    name: style.name('plugin.load'),
    description:
      `Compiles a C++ plugin and loads it, or puts it in the place of the version that is loaded. Its commands are then run with ${style.name('command.run')}, listed by ${style.name('catalog')} and undone like any other. ` +
      'It is for an operation that no command and no script function offers, or that a script is too slow for: look for those first. ' +
      (style.frontEnd === 'mcp' ? 'Read the topic "plugins" of guide before you write one. ' : '') +
      "Returns its commands with their inputs. A plugin that doesn't compile is refused with the compiler's errors, their files and lines. " +
      'Compiling takes 2 to 15 seconds; a plugin that did not change is not compiled again.',
    params: {
      path: {type: 'string', description: `The plugin's .cc file, or a folder whose .cc files are one plugin. ${style.relativePath}`},
      code: {type: 'string', description: 'The source text, in place of a path. It is kept in a file, which the result and errors name.'},
      id: {type: 'string', description: "The id that the plugin must have in its COREDCC_PLUGIN. Any will do if it isn't given."},
      optimize: {type: 'boolean', description: 'Compile with optimization, for work on large data. This takes the compiler about three times as long.'},
    },
    run(server, {path, code}) {
      if ((path === undefined) === (code === undefined)) throw new ParamsError(`${style.name('plugin.load')} takes either path or code`)
      const {plugins, compiled, document} = server
      if (!compiled) throw new Error('the plugin was not compiled')
      if ('cannot' in compiled) throw new Refusal('Unsupported', plugins.support(document?.ctx).reason ?? compiled.cannot)
      const {id, path: from, loads, commands} = plugins.load(document?.ctx, compiled.built)
      const {compiled: anew, warnings} = compiled.built
      return {
        id,
        path: from,
        loads,
        compiled: anew,
        commands: plugins.entries(document?.ctx, commands),
        warnings: warnings.length > 0 ? warnings : undefined,
      }
    },
  })

const list = (style: Style) =>
  method({
    name: style.name('plugin.list'),
    description: 'Lists the C++ plugins that are loaded: id, source file or folder, commands, and how many versions were loaded in this session.',
    run: ({plugins}) => plugins.all.map(({id, path, optimize, loads, commands}) => ({id, path, optimize, loads, commands})),
  })

const remove = (style: Style) =>
  method({
    name: style.name('plugin.remove'),
    description: 'Removes a C++ plugin and its commands. What they did can still be undone.',
    params: {id: {type: 'string', description: `The plugin's id, as ${style.name('plugin.list')} gives it.`}},
    required: ['id'],
    run({plugins, document}, params) {
      const {id, commands} = plugins.remove(document?.ctx, params.id as string)
      return {id, commands}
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
        example: style.frontEnd === 'mcp' ? 'The topic "plugins" of guide has one.' : example(),
      }
    },
  })

export const pluginMethods = (style: Style) => [load(style), list(style), remove(style), info(style)]
