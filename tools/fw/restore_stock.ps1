<#
Back to the stock firmware (BRINGUP.md step 4, "Getting back to stock"). For Daniel to run by hand.

  tools\fw\restore_stock.ps1 [-Port COM3]

Writes outputs\esp32s3-backup\otadata-now.bin (the otadata saved before the first custom flash, which starts
ota_0) to 0xd000 and nothing else. esptool resets the chip into download mode over USB-Serial/JTAG, the route that recovered the unit in
BRINGUP-LOG step 3b; the unit has no button entry (2.2). The chip restarts into stock when it is done.
ota_1 keeps the custom image, so flash_app.ps1 can switch back to it later.
If even this fails, use the full restore in GEOID-CC700-Pro-complete-handover.md ("Recovery procedure").
#>
param([string]$Port = 'COM3')
$ErrorActionPreference = 'Stop'
$Root = Resolve-Path "$PSScriptRoot\..\.."
$Py   = 'D:\cc700-toolchain\python-esptool\python.exe'
$File = "$Root\outputs\esp32s3-backup\otadata-now.bin"

if (-not (Test-Path $File)) { throw "$File is missing; use the handover's full recovery procedure instead." }
$out = & $Py "$Root\tools\fw\otadata.py" inspect $File
$out | ForEach-Object { Write-Host "    $_" }
if (($out -join "`n") -notmatch 'would start: ota_0') { throw "$File does not start ota_0; not writing it." }

Write-Host "`nPlug the unit into USB ($Port) and close any serial monitor. esptool resets it into download mode over USB."
if ((Read-Host 'Write the stock selection to 0xd000? Type yes') -ne 'yes') { Write-Host 'Stopped. Nothing was written.'; return }
& $Py -m esptool --chip esp32s3 --port $Port --before default-reset --after hard-reset write-flash 0xd000 $File
if ($LASTEXITCODE) { throw "Writing otadata failed (exit $LASTEXITCODE)." }
Write-Host "`nDone. The unit restarts into the stock firmware from the untouched ota_0 (power-cycle if it does not)."
