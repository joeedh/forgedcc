/** What is in the document, to find things by. */
import {ParamsError} from '../errors.ts'
import {itemLimit, listNames, part, type ListName} from '../summary.ts'
import {documentMethod} from './method.ts'

export const summaryMethods = [
  documentMethod({
    name: 'document.summary',
    description:
      `Lists the scenes, the objects of the active scene, and the document's complexes, materials, lights and cameras, with a ref for each and a path where it has one. Each list gives its count and at most ${itemLimit} items.`,
    params: {
      list: {type: 'string', enum: listNames, description: 'Only this list.'},
      from: {type: 'integer', minimum: 0, description: `With list: the first item to give, such as ${itemLimit} for the next ones.`},
    },
    run(document, params) {
      const list = params.list as ListName | undefined
      const from = params.from as number | undefined
      if (from !== undefined && !list) throw new ParamsError("document.summary: 'from' needs 'list', which says of what")
      const wanted = list ? [list] : listNames
      return Object.fromEntries(wanted.map((name) => [name, part(document, name, from)]))
    },
  }),
]
