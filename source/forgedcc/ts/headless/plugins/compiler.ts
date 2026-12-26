/**
 * Compiles the plugin of a plugin.load in the front process, before the worker gets the request. So the worker's time limit
 * doesn't count the compiler, and cancelling the request ends it.
 */
import {existsSync} from 'node:fs'
import {resolve} from 'node:path'

import {buildPlugin, pluginDescription, type PluginBuild} from 'forgedcc-script/plugin_build.ts'

import {ErrorCode, type Incoming, type RpcError} from '../rpc.ts'
import {styleOf, type FrontEnd} from '../style.ts'
import {keepCode} from './code_files.ts'
import {important, placeOf} from './diagnostics.ts'
import type {ForWorker} from './records.ts'

/** How long a build may take, in milliseconds. */
const buildLimit = 5 * 60_000

/** The parameters of a plugin.load. */
export type Wanted = {id?: string; optimize?: boolean} & ({path: string; code?: undefined} | {path?: undefined; code: string})

const types: Record<string, string> = {path: 'string', code: 'string', id: 'string', optimize: 'boolean'}

/** What a request wants compiled. Undefined if it is another method, or if the worker will refuse its parameters. */
export function wantedPlugin({method, text}: Extract<Incoming, {kind: 'request'}>, frontEnd: FrontEnd): Wanted | undefined {
  if (method !== styleOf(frontEnd).name('plugin.load')) return undefined
  const {params = {}} = JSON.parse(text) as {params?: Record<string, unknown>}
  const fits = Object.entries(params).every(([key, value]) => Object.hasOwn(types, key) && typeof value === types[key])
  if (!fits || (params.path === undefined) === (params.code === undefined)) return undefined
  return params as Wanted
}

const refusal = (status: string, message: string, more = {}): {error: RpcError} => ({
  error: {code: ErrorCode.refused, message, data: {status, ...more}},
})

export interface CompilerOptions {
  /** forgedcc.node. */
  addon: string
  /** Where relative paths start. */
  folder: string
  limit?: number
}

/** Compiles, or finds the kept build. What the worker needs, or the error that the request gets instead. */
export async function compilePlugin(
  {addon, folder, limit = buildLimit}: CompilerOptions,
  wanted: Wanted,
  signal: AbortSignal
): Promise<ForWorker | {error: RpcError}> {
  const description = pluginDescription(addon)
  if (!existsSync(description)) return {cannot: `this build of forgedcc has no build description ${description}`}
  const late = AbortSignal.timeout(limit)
  let path: string
  let build: PluginBuild
  try {
    path = wanted.code === undefined ? resolve(folder, wanted.path) : keepCode(addon, wanted.code)
    if (!existsSync(path)) return refusal('NotFound', `can't load ${path}: there is no such file or folder`)
    const {id, optimize} = wanted
    build = await buildPlugin(addon, {path, id, optimize, signal: AbortSignal.any([signal, late])})
  } catch (e) {
    if (signal.aborted) return refusal('Cancelled', 'cancelled while the plugin was compiled')
    if (late.aborted) return refusal('TimedOut', `the plugin was not loaded: compiling it took longer than ${limit / 1000} s`)
    return refusal('FailedPrecondition', `the plugin can't be compiled: ${(e as Error).message.replace(/^buildPlugin: /, '')}`)
  }
  if (!build.ok) {
    const errors = build.diagnostics.filter(({severity}) => severity === 'error')
    const first = errors[0] ?? build.diagnostics[0] ?? {severity: 'error', text: 'the compiler ended without a message'}
    const place = placeOf(first)
    const others = errors.length > 1 ? ` There are ${errors.length} errors.` : ''
    const message = `the plugin was not built: ${place && `${place}: `}${first.text.slice(0, 1000)}.${others}`
    return refusal('CompileFailed', message, {path, ...important(build.diagnostics, 'error')})
  }
  const {id, dll, kept, diagnostics} = build
  const {diagnostics: warnings} = important(diagnostics, 'warning')
  return {built: {id, dll, path, optimize: wanted.optimize ?? false, compiled: !kept, warnings}}
}
