/**
 * The ctest forgedcc_mcp: the MCP server (docs/mcp.md), driven by the SDK's client and through its pipes. This process
 * never loads forgedcc.node. One suite, so that the servers don't all run at once.
 */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import {running as sessions} from './headless/client.ts'
import {running} from './mcp/client.ts'
import './mcp/units.ts'
import './mcp/protocol.ts'
import './mcp/reference.ts'
import './mcp/calls.ts'
import './mcp/cancelled.ts'
import './mcp/restarts.ts'
import './mcp/recovered.ts'
import './mcp/http.ts'

/* Last: a test that failed may leave its server, which would keep this process from ending. */
test('every server was ended', async () => {
  const left = [...running]
  for (const c of sessions) c.child.stdin!.end()
  await Promise.all([...left.map((t) => t.close()), ...[...sessions].map((c) => c.ended)])
  assert.deepEqual(left.map((t) => t.log), [])
})
