<#
Flash the custom firmware into ota_1 (BRINGUP.md step 4). For Daniel to run by hand; Claude never runs this.

  tools\fw\flash_app.ps1 [-Port COM3] [-Monitor] [-Image build\fw-tonefind\app.bin]

What it writes, and nothing else:
  - the image (default build\fw\app.bin; -Image for another build, such as the bell tone finder
    build\fw-tonefind\app.bin) to ota_1 at 0x7f0000;
  - otadata at 0xd000, only if the unit's current otadata does not already start ota_1, and only after you
    type yes. The file written is made from the otadata just read off the unit.
The bootloader, partition table, ota_0 (stock firmware), nvs, phy_init and coredump are never written.

Before anything is written it checks offline: the image exists, starts with the ESP image magic, fits ota_1,
and its version stamp matches the commit you have checked out. It saves the unit's current otadata to
outputs\esp32s3-backup\otadata-before-<time>.bin. To go back to stock: tools\fw\restore_stock.ps1.
#>
param([string]$Port = 'COM3', [switch]$Monitor, [string]$Image = 'build\fw\app.bin')
$ErrorActionPreference = 'Stop'
$Root   = Resolve-Path "$PSScriptRoot\..\.."
$Py     = 'D:\cc700-toolchain\python-esptool\python.exe'
$App    = if ([IO.Path]::IsPathRooted($Image)) { $Image } else { Join-Path $Root $Image }
$Bak    = "$Root\outputs\esp32s3-backup"
$OtaTool = "$Root\tools\fw\otadata.py"
$Ota1Addr = '0x7f0000'; $Ota1Size = 8192000
$Esp    = @('-m', 'esptool', '--chip', 'esp32s3', '--port', $Port, '--before', 'default-reset', '--after', 'no-reset')

function Invoke-Checked([string[]]$ArgList, [string]$What) {
    & $Py @ArgList
    if ($LASTEXITCODE) { throw "$What failed (exit $LASTEXITCODE). Nothing after this step was written." }
}
function Get-StartSlot([string]$File) {
    $out = & $Py $OtaTool inspect $File
    if ($LASTEXITCODE) { throw "otadata.py inspect failed on $File" }
    $out | ForEach-Object { Write-Host "    $_" }
    if (($out -join "`n") -match 'would start: (ota_\d)') { return $Matches[1] }
    throw "could not read the start slot from $File"
}

# ---- 1. Offline checks: nothing touches the unit yet ----
Write-Host "== Checking the image (offline)"
if (-not (Test-Path $App)) { throw "$App not found. Build it first: make fw-build (under WSL)." }
$bytes = [IO.File]::ReadAllBytes($App)
if ($bytes[0] -ne 0xE9) { throw "$App does not start with the ESP image magic 0xE9; not flashing it." }
if ($bytes.Length -gt $Ota1Size) { throw "$App is $($bytes.Length) bytes, more than ota_1's $Ota1Size." }
$stamp = [Text.Encoding]::ASCII.GetString($bytes, 48, 32).TrimEnd([char]0)
$built = [Text.Encoding]::ASCII.GetString($bytes, 112, 16).TrimEnd([char]0) + ' ' + [Text.Encoding]::ASCII.GetString($bytes, 128, 16).TrimEnd([char]0)
$head  = (git -C $Root rev-parse --short HEAD).Trim()
$sha   = (Get-FileHash $App -Algorithm SHA256).Hash.Substring(0, 16).ToLower()
Write-Host "    image $App"
Write-Host "    $($bytes.Length) bytes ($([math]::Round(100 * $bytes.Length / $Ota1Size)) % of ota_1), built $built, SHA-256 $sha..."
Write-Host "    version stamp '$stamp', checked-out commit '$head'"
if ($stamp -like '*-dirty') { Write-Warning 'The image was built from uncommitted changes: its stamp will not identify it.' }
if ($stamp -notlike "$head*") { Write-Warning "The image's stamp '$stamp' is not the checked-out commit '$head'. Rebuild, or carry on knowingly." }
foreach ($f in "$Bak\otadata-now.bin") {
    if (-not (Test-Path $f)) { throw "$f (the way back to stock) is missing. Stop: do not flash without it." }
}
Write-Host "    way back to stock: $Bak\otadata-now.bin is present"
if ((Read-Host "`nFlash this image to ota_1? Type yes") -ne 'yes') { Write-Host 'Stopped. Nothing was written.'; return }

# ---- 2. Read the unit's otadata (reads only) ----
Write-Host "`n== Plug the unit into USB ($Port) and close any serial monitor. esptool resets it into download mode itself"
Write-Host '   over USB (BRINGUP-LOG 2.1; the unit has no button entry, 2.2). The screen goes dark while it is in download mode.'
Read-Host 'Press Enter when it is plugged in' | Out-Null
$t = Get-Date -Format 'yyyyMMdd-HHmmss'
$before = "$Bak\otadata-before-$t.bin"
Write-Host "== Reading the current otadata to $before"
Invoke-Checked ($Esp + @('read-flash', '0xd000', '0x2000', $before)) 'Reading otadata'
$slot = Get-StartSlot $before

# ---- 3. Write the app into ota_1, then verify it ----
Write-Host "`n== Writing $App to ota_1 at $Ota1Addr"
Invoke-Checked ($Esp + @('write-flash', $Ota1Addr, $App)) 'Writing app.bin'
Write-Host "== Verifying ota_1 against $App"
Invoke-Checked ($Esp + @('verify-flash', $Ota1Addr, $App)) 'Verifying app.bin'

# ---- 4. Select ota_1 only if it is not already selected ----
if ($slot -eq 'ota_1') {
    Write-Host "`n== otadata already starts ota_1: not written."
} else {
    $sw = "$Bak\otadata-ota1-$t.bin"
    Write-Host "`n== otadata starts $slot. Preparing one that starts ota_1 from the copy just read:"
    & $Py $OtaTool switch $before --to 1 --out $sw
    if ($LASTEXITCODE) { throw 'otadata.py switch failed. The app is in ota_1 but the unit still starts stock.' }
    if ((Get-StartSlot $sw) -ne 'ota_1') { throw "$sw does not start ota_1; not writing it." }
    if ((Read-Host "Write it to 0xd000 so the unit starts the custom firmware? Type yes") -ne 'yes') {
        Write-Host 'Not switched. The app is in ota_1; the unit still starts the stock firmware.'; return
    }
    Invoke-Checked ($Esp + @('write-flash', '0xd000', $sw)) 'Writing otadata'
}

Write-Host "`nDone. Power-cycle the unit: it should start '$stamp'."
Write-Host "Back to stock at any time: tools\fw\restore_stock.ps1 -Port $Port"
if ($Monitor) {
    Write-Host "`n== Monitor (Ctrl-] to quit). Power-cycle now; look for 'App version: $stamp'."
    & $Py -m serial.tools.miniterm --dtr 0 --rts 0 $Port 115200
}
