/**
 * The ctest forgedcc_headless: the headless mode (docs/plans/2026-12-23-headless-mode.md), driven through its pipes by
 * a client. This process never loads forgedcc.node. One suite, so that the sessions don't all run at once.
 */
import assert from 'node:assert/strict'
import {test} from 'node:test'

import {running} from './headless/client.ts'
import './headless/units.ts'
import './headless/script_units.ts'
import './headless/processes.ts'
import './headless/protocol.ts'
import './headless/documents.ts'
import './headless/values.ts'
import './headless/scripts.ts'
import './headless/restarts.ts'
import './headless/summary.ts'
import './headless/render.ts'
import './headless/generated.ts'

/* Last: a test that failed may leave its session, which would keep this process from ending. */
test('every session was ended', async () => {
  const left = [...running]
  for (const c of left) c.child.stdin!.end()
  await Promise.all(left.map((c) => c.ended))
  assert.deepEqual(left.map((c) => c.log), [])
})
