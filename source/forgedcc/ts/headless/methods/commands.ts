/** Finding commands and running them. The catalog is read for each request: commands may come and go. */
import * as cdcc from 'coredcc-script'
import type {Writable} from 'coredcc-script'

import {overlapsCommand, updateGenerated} from '../../generated.ts'
import {ParamsError} from '../errors.ts'
import type {Style} from '../style.ts'
import {fromJson, toJson, type Json, type ValueDef} from '../values.ts'
import {documentMethod} from './method.ts'

/** What a language model gets wrong, and where it can read more. The headless mode has no guide to call. */
const howToWrite = {
  headless: '',
  mcp: ' A vector is [x, y, z], an object {"ref": "..."} or {"path": "scene.objects[0]"}, and an enum its key. The topic "values" of guide has the rest.',
}

export const commandMethods = (style: Style) => [
  documentMethod(style, {
    name: style.name('catalog'),
    description:
      `Lists the commands that ${style.name('command.run')} takes: ids and descriptions, those that match a search, or one command in full with its inputs and outputs.`,
    params: {
      match: {type: 'string', description: 'Words that must all be in the id, the name or the description. Upper and lower case are the same.'},
      command: {type: 'string', description: 'The id of one command, for its full entry.'},
    },
    run({ctx}, {match, command}) {
      if (match !== undefined && command !== undefined) throw new ParamsError('catalog takes match or command, not both')
      const {commands} = cdcc.apiCatalog(ctx)
      if (command !== undefined) {
        const entry = commands.find((c) => c.id === command)
        /* Running a command that doesn't exist changes nothing, and its error has coredcc's suggestions. */
        return entry ?? cdcc.run(ctx, command as string, {}, {lastUsed: false})
      }
      const words = String(match ?? '').toLowerCase().split(/\s+/).filter(Boolean)
      return commands
        .filter((c) => {
          const text = `${c.id} ${c.uiName} ${c.description ?? ''}`.toLowerCase()
          return words.every((w) => text.includes(w))
        })
        .map((c) => ({id: c.id, description: c.description ?? c.uiName}))
    },
  }),
  documentMethod(style, {
    name: style.name('command.run'),
    description:
      'Runs a command as one undo step and returns its outputs. A command that says it changed nothing adds no step. Inputs that are not given have their defaults, never the values of an earlier run.',
    params: {
      id: {type: 'string', description: "The command's id, such as ubertopo.complex.box."},
      inputs: {type: 'object', description: `The inputs by name. ${style.name('catalog')} says which a command takes.${howToWrite[style.frontEnd]}`},
    },
    required: ['id'],
    changes: true,
    run({ctx}, params) {
      const id = params.id as string
      const inputs: Record<string, Writable> = Object.create(null)
      for (const [name, value] of Object.entries(params.inputs ?? {})) inputs[name] = fromJson(ctx, value)
      /* It compares what the blocks show now. A graph with an error doesn't stop it: its blocks are in notCompared. */
      if (id === overlapsCommand) updateGenerated(ctx)
      const outputs = cdcc.run(ctx, id, inputs, {lastUsed: false})
      /* Outputs give enums as numbers; the catalog has their keys. */
      const defs: ValueDef[] = cdcc.apiCatalog(ctx).commands.find((c) => c.id === id)?.outputs ?? []
      const result: Record<string, Json> = Object.create(null)
      for (const [name, value] of Object.entries(outputs)) result[name] = toJson(value, defs.find((d) => d.name === name))
      return result
    },
  }),
]
