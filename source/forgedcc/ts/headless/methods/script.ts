/** Running a script. */
import {runScript} from '../script/run.ts'
import type {Style} from '../style.ts'
import {documentMethod} from './method.ts'

/** For a language model, which can look things up before it writes a script. The headless mode has no such methods. */
const lookUp = {
  headless: {first: '', code: ''},
  mcp: {
    first: ' Read the topics "scripts" and "geometry" of guide before your first one, and look functions up with script_api.',
    code: '\nA box\'s size is its lengths along x, y and z. script_api has the parameters of every function.',
  },
}

export const scriptMethods = (style: Style) => [
  documentMethod(style, {
    name: style.name('script.run'),
    description:
      `Runs a script as one undo step: the body of a TypeScript function that is given ctx, cdcc (coredcc's library), forgedcc (forgedcc-script) and console.${lookUp[style.frontEnd].first} Returns what the script returns, and what it printed. If it throws, the document is as it was before. import, enum and await do not work, and types are not checked. It can do anything the user can, files and network included.`,
    params: {
      code: {
        type: 'string',
        description: `Such as: const {complex} = forgedcc.box(ctx, [1, 2, 3], {name: "Table"}); return complex${lookUp[style.frontEnd].code}`,
      },
    },
    required: ['code'],
    run: (document, {code}) => runScript(document, code as string),
  }),
]
