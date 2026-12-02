#!/usr/bin/env node
// Installs the pinned GPU dependencies (Dawn, DXC, Slang; tools/gpu-deps.json) into build/deps,
// the main checkout's if this is a worktree. Plan: docs/plans/2026-12-01-s2-slang-wgsl-dawn.md.
//
//   node tools/install-gpu-deps.mjs           download, check and unpack what is missing
//   node tools/install-gpu-deps.mjs --check   report whether every package is installed
//   node tools/install-gpu-deps.mjs --download-dir <dir>
//                                             keep the archives in <dir> and reuse them (CI's cache)
//
// Each archive's sha256 must match the pin. Only the files the pin lists are unpacked, and nothing
// from a package is run.

import {execFileSync} from 'node:child_process'
import crypto from 'node:crypto'
import fs from 'node:fs'
import path from 'node:path'
import {mainCheckout, root} from './checkout.mjs'

const pins = JSON.parse(fs.readFileSync(path.join(root, 'tools', 'gpu-deps.json'), 'utf8'))
const deps = path.join(mainCheckout() ?? root, 'build', 'deps')
const args = process.argv.slice(2)
const downloadDir = args.includes('--download-dir') ? path.resolve(args[args.indexOf('--download-dir') + 1]) : null
// Windows' own bsdtar reads .tar.gz and .zip; a Git Bash tar earlier on the PATH reads "C:\..." as a host.
const tar = process.platform === 'win32' ? path.join(process.env.SystemRoot ?? 'C:\\Windows', 'System32', 'tar.exe') : 'tar'

/** The marker records what was installed, so a changed pin reinstalls. */
const marker = (pin) => path.join(deps, pin.dir, '.pin.json')
function installed(pin) {
  try {
    const m = JSON.parse(fs.readFileSync(marker(pin), 'utf8'))
    return m.sha256 === pin.sha256 && pin.keep.every((k) => fs.existsSync(path.join(deps, pin.dir, k)))
  } catch {
    return false
  }
}

async function fetchArchive(pin) {
  const cached = downloadDir && path.join(downloadDir, pin.asset)
  let bytes = cached && fs.existsSync(cached) ? fs.readFileSync(cached) : null
  if (!bytes) {
    const url = `https://github.com/${pin.repo}/releases/download/${pin.tag}/${pin.asset}`
    console.log(`downloading ${url}`)
    const res = await fetch(url)
    if (!res.ok) throw new Error(`${url}: HTTP ${res.status}`)
    bytes = Buffer.from(await res.arrayBuffer())
  }
  const got = crypto.createHash('sha256').update(bytes).digest('hex')
  if (got !== pin.sha256) throw new Error(`${pin.asset}: sha256 is ${got}, want ${pin.sha256}`)
  if (cached && !fs.existsSync(cached)) {
    fs.mkdirSync(downloadDir, {recursive: true})
    fs.writeFileSync(cached, bytes)
  }
  return bytes
}

async function install(name, pin) {
  const bytes = await fetchArchive(pin)
  fs.mkdirSync(deps, {recursive: true})
  /* Unpacked beside the target, then renamed into place: a failure leaves nothing half done. */
  const tmp = fs.mkdtempSync(path.join(deps, `.${name}-`))
  try {
    const archive = path.join(tmp, pin.asset)
    fs.writeFileSync(archive, bytes)
    const out = path.join(tmp, 'out')
    fs.mkdirSync(out)
    const prefix = pin.strip ? `${pin.strip}/` : ''
    execFileSync(tar, ['-xf', archive, '-C', out, ...pin.keep.map((k) => prefix + k)], {stdio: 'inherit'})
    const top = path.join(out, pin.strip)
    for (const k of pin.keep) {
      if (!fs.existsSync(path.join(top, k))) throw new Error(`${pin.asset} has no ${prefix + k}`)
    }
    fs.writeFileSync(path.join(top, '.pin.json'), JSON.stringify({tag: pin.tag, asset: pin.asset, sha256: pin.sha256}, null, 2) + '\n')
    const target = path.join(deps, pin.dir)
    fs.rmSync(target, {recursive: true, force: true})
    fs.renameSync(top, target)
  } finally {
    fs.rmSync(tmp, {recursive: true, force: true})
  }
  console.log(`${name} ${pin.tag} installed at ${path.join(deps, pin.dir)}`)
}

let missing = 0
for (const [name, pin] of Object.entries(pins)) {
  if (installed(pin)) {
    console.log(`${name} ${pin.tag} is installed at ${path.join(deps, pin.dir)}`)
    continue
  }
  if (args.includes('--check')) {
    console.log(`${name}: missing, want ${pin.tag} (${pin.dir})`)
    missing++
    continue
  }
  await install(name, pin)
}
process.exit(missing ? 1 : 0)
