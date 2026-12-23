/** Errors of the worker, as the client gets them. */
import {ScriptError, StatusCode} from 'coredcc-script'

import {ErrorCode, type RpcError} from './rpc.ts'

/** A request that the headless mode itself refuses. */
export class Refusal extends Error {
  readonly status: keyof typeof StatusCode
  constructor(status: keyof typeof StatusCode, message: string) {
    super(message)
    this.name = 'Refusal'
    this.status = status
  }
}

/** Parameters that don't fit the method. */
export class ParamsError extends Error {}
export class UnknownMethod extends Error {}

/** What the client is told about @p e. coredcc's message comes with its suggestions, without the code it starts with. */
export function toRpcError(e: unknown): RpcError {
  const message = e instanceof Error ? e.message : String(e)
  if (e instanceof ScriptError) {
    const status = StatusCode[e.code]
    const text = message.startsWith(`${status}: `) ? message.slice(status.length + 2) : message
    return {code: ErrorCode.refused, message: text, data: {status}}
  }
  if (e instanceof Refusal) return {code: ErrorCode.refused, message, data: {status: e.status}}
  if (e instanceof ParamsError) return {code: ErrorCode.invalidParams, message}
  if (e instanceof UnknownMethod) return {code: ErrorCode.unknownMethod, message}
  return {code: ErrorCode.internal, message, data: {status: 'Internal'}}
}
