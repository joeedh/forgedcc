// What run.mjs does with a suite that got stuck: prints how far each process came, writes a minidump of
// each, and ends them. The addon and its pdb are copied beside the dumps, so they can be read elsewhere.
import {spawnSync} from 'node:child_process'
import {copyFileSync, existsSync, mkdirSync, readFileSync} from 'node:fs'
import {basename, join} from 'node:path'

/* dbghelp's MiniDumpWriteDump is in every Windows. The type 0x21060: unloaded modules (0x20), indirectly
 * referenced memory (0x40), thread information (0x1000), and unreadable memory is skipped (0x20000). */
const script = `
$ErrorActionPreference = 'Stop'
Add-Type -Namespace Forgedcc -Name Dump -MemberDefinition '[DllImport("dbghelp.dll", SetLastError = true)] public static extern bool MiniDumpWriteDump(IntPtr process, uint pid, Microsoft.Win32.SafeHandles.SafeFileHandle file, uint type, IntPtr exception, IntPtr stream, IntPtr callback);'
$all = Get-CimInstance Win32_Process
$ids = @([uint32]$env:HANG_PID)
for ($i = 0; $i -lt $ids.Count; $i++) { $ids += @($all | Where-Object { $_.ParentProcessId -eq $ids[$i] -and $_.Name -eq 'node.exe' } | ForEach-Object { $_.ProcessId }) }
foreach ($id in $ids) {
  try {
    $p = Get-Process -Id $id
    $cpu = $p.TotalProcessorTime.TotalSeconds
    $f = [IO.File]::Create((Join-Path $env:HANG_DIR "$id.dmp"))
    $done = [Forgedcc.Dump]::MiniDumpWriteDump($p.Handle, $id, $f.SafeFileHandle, 0x21060, [IntPtr]::Zero, [IntPtr]::Zero, [IntPtr]::Zero)
    $e = [Runtime.InteropServices.Marshal]::GetLastWin32Error()
    $f.Close()
    "pid $id : $($p.Threads.Count) threads, $cpu s of CPU, dump " + $(if ($done) { 'written' } else { "failed (error $e)" })
  } catch { "pid $id : $_" }
}
`

/** Reports on process @p pid and the node processes under it, with dumps in @p dir, and ends them. */
export function reportHang(pid, progress, dir, addon) {
  mkdirSync(dir, {recursive: true})
  console.error(`how far it came:\n${readFileSync(progress, 'utf8')}`)
  const env = {...process.env, HANG_PID: String(pid), HANG_DIR: dir}
  const encoded = Buffer.from(script, 'utf16le').toString('base64')
  const r = spawnSync('powershell', ['-NoProfile', '-NonInteractive', '-EncodedCommand', encoded], {
    env,
    encoding: 'utf8',
    timeout: 60000,
  })
  console.error(r.error?.message ?? r.stdout + (r.status === 0 ? '' : r.stderr))
  spawnSync('taskkill', ['/T', '/F', '/PID', String(pid)])
  for (const f of [addon, addon.replace(/\.node$/, '.pdb')]) {
    if (existsSync(f)) copyFileSync(f, join(dir, basename(f)))
  }
  console.error(`dumps: ${dir}`)
}
