/**
 * The ctest forgedcc_headless_plugins: C++ plugins through the pipes of the headless mode (docs/plugins.md). It compiles
 * them, so it is a run of its own beside forgedcc_headless.
 */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import {running} from './headless/client.ts'
import './headless/plugin_units.ts'
import './headless/plugins.ts'
import './headless/plugin_nodes.ts'

/* Last: a test that failed may leave its session, which would keep this process from ending. */
test('every session was ended', async () => {
  const left = [...running]
  for (const c of left) c.child.stdin!.end()
  await Promise.all(left.map((c) => c.ended))
  assert.deepEqual(left.map((c) => c.log), [])
})
