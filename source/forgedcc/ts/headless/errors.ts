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

/** Refuses a request about the document because of what the client has to know first (notices.ts). */
export class Restarted extends Error {}

/** A script that didn't end well. `data` goes to the client. */
export class ScriptFailure extends Error {
  constructor(
    message: string,
    readonly data: NonNullable<RpcError['data']>
  ) {
    super(message)
  }
}

/** Parameters that don't fit the method. */
export class ParamsError extends Error {}
export class UnknownMethod extends Error {}

/** coredcc's message with its suggestions, and its code apart from it. */
export function refusalOf(e: ScriptError): {message: string; status: keyof typeof StatusCode} {
  const status = StatusCode[e.code] as keyof typeof StatusCode
  return {status, message: e.message.startsWith(`${status}: `) ? e.message.slice(status.length + 2) : e.message}
}

/** What the client is told about @p e. */
export function toRpcError(e: unknown): RpcError {
  const message = e instanceof Error ? e.message : String(e)
  if (e instanceof ScriptError) {
    const {message: text, status} = refusalOf(e)
    return {code: ErrorCode.refused, message: text, data: {status}}
  }
  if (e instanceof ScriptFailure) return {code: ErrorCode.refused, message, data: e.data}
  if (e instanceof Restarted) return {code: ErrorCode.restarted, message, data: {status: 'NotRun'}}
  if (e instanceof Refusal) return {code: ErrorCode.refused, message, data: {status: e.status}}
  if (e instanceof ParamsError) return {code: ErrorCode.invalidParams, message}
  if (e instanceof UnknownMethod) return {code: ErrorCode.unknownMethod, message}
  return {code: ErrorCode.internal, message, data: {status: 'Internal'}}
}
