/** Lists the document's contents, so that a client can find things in it. */
import {ParamsError} from '../errors.ts'
import type {Style} from '../style.ts'
import {generatedProblems} from '../../generated.ts'
import {itemLimit, listNames, part, type ListName} from '../summary.ts'
import {documentMethod} from './method.ts'

export const summaryMethods = (style: Style) => {
  const name = style.name('document.summary')
  const items = style.summaryItems
  return [
    documentMethod(style, {
      name,
      description:
        `Lists the scenes, the objects of the active scene, and the document's complexes, procedural graphs, generated blocks (which show what a graph makes), materials, lights and cameras, with a ref and a path for each. Each list gives its count and at most ${items} items, or as many as limit says. 'warnings' is there if objects aren't drawn because of their graph, or if a graph has an error that no object shows.`,
      params: {
        list: {type: 'string', enum: listNames, description: 'Only this list.'},
        from: {type: 'integer', minimum: 0, description: `With list: the first item to give, such as ${items} for the next ones.`},
        limit: {type: 'integer', minimum: 1, maximum: itemLimit, description: `The most items of each list to give: ${items} by default.`},
      },
      run(document, params) {
        const list = params.list as ListName | undefined
        const from = params.from as number | undefined
        const limit = (params.limit as number | undefined) ?? items
        if (from !== undefined && !list) throw new ParamsError(`${name}: 'from' needs 'list', which says of what`)
        const wanted = list ? [list] : listNames
        const lists = Object.fromEntries(wanted.map((each) => [each, part(document, each, from ?? 0, limit)]))
        const problems = wanted.includes('objects') || wanted.includes('generated') ? generatedProblems(document.ctx) : []
        return problems.length > 0 ? {...lists, warnings: problems} : lists
      },
    }),
  ]
}
