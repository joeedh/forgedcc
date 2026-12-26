/** Holding a request after it began, so that a test can do something meanwhile. */
import assert from 'node:assert/strict'
import {existsSync, mkdirSync, rmSync, writeFileSync} from 'node:fs'
import {join} from 'node:path'

import {inWorker, out} from './client.ts'

const folder = join(out, 'hold')
rmSync(folder, {recursive: true, force: true})
mkdirSync(folder, {recursive: true})

/* While the first file is there, a request waits after it began. The second says that one does. */
const [hold, held] = [join(folder, 'hold'), join(folder, 'held')]
const waits = `const fs = require('node:fs')
  const [hold, held] = ${JSON.stringify([hold, held])}
  if (fs.existsSync(hold)) {
    fs.writeFileSync(held, '')
    for (const end = Date.now() + 20000; fs.existsSync(hold) && Date.now() < end; );
    fs.rmSync(held, {force: true})
  }`
/** The environment of a session whose requests can be held. */
export const holding = () => inWorker('holds', waits)
export const pause = (ms: number) => new Promise((done) => setTimeout(done, ms))

/** Lets a call begin, runs @p meanwhile, and lets the call finish. */
export async function during(call: () => Promise<unknown>, meanwhile: () => unknown) {
  writeFileSync(hold, '')
  try {
    const running = call()
    for (let i = 0; !existsSync(held); i++) {
      assert.ok(i < 1000, 'the call never began')
      await pause(10)
    }
    await meanwhile()
    rmSync(hold)
    await running
    /* A cancelled call is over for the client before the process goes on. The next one must not take this file for its own. */
    for (let i = 0; existsSync(held) && i < 1000; i++) await pause(10)
  } finally {
    rmSync(hold, {force: true})
  }
}
