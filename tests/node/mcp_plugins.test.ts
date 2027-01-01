/**
 * The ctest forgedcc_mcp_plugins: C++ plugins through the MCP server's tools (docs/plugins.md). It compiles them, so it is a
 * run of its own beside forgedcc_mcp.
 */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import {running} from './mcp/client.ts'
import './mcp/plugins.ts'
import './mcp/viewer.ts'

/* Last: a test that failed may leave its server, which would keep this process from ending. */
test('every server was ended', async () => {
  const left = [...running]
  await Promise.all(left.map((t) => t.close()))
  assert.deepEqual(left.map((t) => t.log), [])
})
