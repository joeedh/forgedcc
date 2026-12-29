/**
 * Generated objects for scripts (docs/plans/2026-12-25-generated-output.md): the blocks `ubertopo.Generated`, which show
 * what a procedural graph makes. The guide is docs/scripting-geometry.md, "Generated objects".
 */
import {Ref, ScriptError, type Context} from 'coredcc-script'
import * as fd from 'coredcc-gen/forgedcc/functions'

/** What `updateGenerated` did for one block whose graph it ran, or that has none that can run. */
export interface GeneratedUpdate {
  /** The block `ubertopo.Generated`. */
  block: Ref
  /** The block's name. */
  name: string
  /** `Ready`; `Failed`, if what the block should show has an error or can't be drawn; `NoGraph` without a graph. The block
   * shows nothing in the last two. An error in another output of the graph doesn't matter to it. */
  state: 'Ready' | 'Failed' | 'NoGraph'
  /** Why it is `Failed`: the graph, the id of the node and the reason, such as `building/12: ...`. '' without an error. */
  error: string
  /** Whether the block shows something else than before. */
  changed: boolean
  /** Wires in what it shows. */
  wires: number
  /** Bodies in what it shows that are drawn as copies of one mesh, because they are detailed and there are 8 or more of a
   * kind. */
  bodyCopies: number
  /** Kinds of bodies that would be copies too, if none of their spaces were stated to be empty. `body.finish` states that
   * if the graph doesn't say what is inside, so give a solid body `inside: 'solid'`. */
  kindsWithRooms: number
  /** Nodes that ran, and nodes whose result was known from an earlier run. Blocks that show one graph share a run, which counts
   * for the first of them. Both are 0 for the others. */
  opRuns: number
  cacheHits: number
  /** Milliseconds for reading the graph, running it and making the mesh. */
  translateMs: number
  runMs: number
  meshMs: number
}

interface Texts extends Disposable {
  status: Parameters<typeof ScriptError.from>[0] & {ok(): boolean}
  value: string
}
/** The text in a native result, which is disposed of. Throws its error. For the library's own files. */
export function readText(result: unknown): string {
  const texts = result as Texts
  try {
    if (!texts.status.ok()) throw ScriptError.from(texts.status)
    return texts.value
  } finally {
    texts[Symbol.dispose]()
  }
}
const read = <T>(result: unknown) => JSON.parse(readText(result)) as T

/**
 * Runs the graphs of the document's generated blocks (`generated["<name>"]`) where the graph or what it uses has changed,
 * so that the blocks show what their graphs make now. Returns the blocks it ran; an empty list if all were up to date.
 * A block with an error is in the list once, and again when that error changes: its members `state` and `error` always
 * have it.
 *
 * Rendering, `pickKey` and the headless methods call it themselves. Call it before you use coredcc's own functions, such as
 * `cdcc.evaluateScene`, `cdcc.sceneResults` and `cdcc.pick`, or read a block's members: they would see the last output.
 * It makes no undo step. Throws Busy while coredcc evaluates or a render runs.
 */
export function updateGenerated(ctx: Context): GeneratedUpdate[] {
  const ran = read<(Omit<GeneratedUpdate, 'block'> & {block: string})[]>(fd.updateGenerated(ctx))
  return ran.map((run) => ({...run, block: new Ref(run.block)}))
}

/** For the headless mode: one sentence for each reason why objects of the active scene aren't drawn because of their
 * generated blocks, and for each error in an output that no object shows. It updates the blocks and evaluates the scene first. */
export const generatedProblems = (ctx: Context) => read<string[]>(fd.generatedProblems(ctx))

/** For the headless mode: how many bodies the block `block` shows as copies, and how many kinds only their rooms keep from
 * that. Call it after `updateGenerated`. */
export const generatedCopies = (ctx: Context, block: Ref) =>
  read<Pick<GeneratedUpdate, 'bodyCopies' | 'kindsWithRooms'>>(fd.generatedCopies(ctx, block.text))
