/** Running a script. */
import {runScript} from '../script/run.ts'
import type {Style} from '../style.ts'
import {documentMethod} from './method.ts'

export const scriptMethods = (style: Style) => [
  documentMethod(style, {
    name: style.name('script.run'),
    description:
      'Runs a script as one undo step: the body of a TypeScript function that is given ctx, cdcc (coredcc\'s library), forgedcc (forgedcc-script) and console. Returns what the script returns, and what it printed. If it throws, the document is as it was before. import, enum and await do not work, and types are not checked. It can do anything the user can, files and network included.',
    params: {
      code: {type: 'string', description: 'Such as: const {complex} = forgedcc.box(ctx, [1, 2, 3], {name: "Table"}); return complex'},
    },
    required: ['code'],
    run: (document, {code}) => runScript(document, code as string),
  }),
]
