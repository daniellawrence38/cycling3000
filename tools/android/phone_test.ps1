<#
Route planner phone test (PROGRESS, "Route planner on the phone"). Runs against an Android phone over adb only.
It never touches the CC700 unit: the unit is reached by the app over Bluetooth, by you.

  tools\android\phone_test.ps1 install     build the debug APK (JDK 17) and install it on the phone, keeping app data and keys
  tools\android\phone_test.ps1 start       launch the app and record its log to test-runs\<time>\app.log until Ctrl-C
  tools\android\phone_test.ps1 shot NAME   save a phone screenshot to the newest test-runs folder as NAME.png
  tools\android\phone_test.ps1 pull        copy the planned .gpx files from the phone's Download folder to the newest test-runs folder
  tools\android\phone_test.ps1 check       print each pulled GPX's point count, length and whether it closes as a loop

Needs USB debugging on the phone and exactly one phone attached.
#>
param([Parameter(Mandatory)][ValidateSet('install','start','shot','pull','check')] [string]$Action, [string]$Name = 'screen')
$ErrorActionPreference = 'Stop'
$Root  = Resolve-Path "$PSScriptRoot\..\.."
$Tc    = 'D:\cc700-toolchain'
$Adb   = "$Tc\android-sdk\platform-tools\adb.exe"
$Apk   = "$Root\android\app\build\outputs\apk\debug\app-debug.apk"
$Pkg   = 'cc700.app'
$Runs  = "$Root\test-runs"

function Get-Phone {
    $lines = & $Adb devices | Select-Object -Skip 1 | Where-Object { $_ -match '\tdevice$' }
    if (@($lines).Count -ne 1) { throw "Need exactly one phone in 'adb devices' with USB debugging allowed; found $(@($lines).Count)." }
    $model = (& $Adb shell getprop ro.product.model).Trim()
    $sdk   = (& $Adb shell getprop ro.build.version.sdk).Trim()
    Write-Host "Phone: $model (API $sdk)"
}
function Get-LatestRun {
    $d = Get-ChildItem $Runs -Directory -ErrorAction SilentlyContinue | Sort-Object Name | Select-Object -Last 1
    if (-not $d) { throw "No test run yet: run 'start' first." }
    $d.FullName
}

switch ($Action) {
'install' {
    Get-Phone
    $env:JAVA_HOME = "$Tc\jdk17"; $env:GRADLE_USER_HOME = "$Tc\gradle-home"
    Push-Location "$Root\android"
    try { & .\gradlew.bat -q :app:assembleDebug; if ($LASTEXITCODE) { throw 'APK build failed' } } finally { Pop-Location }
    & $Adb install -r $Apk; if ($LASTEXITCODE) { throw 'install failed' }
    $v = & $Adb shell dumpsys package $Pkg | Select-String 'versionName|lastUpdateTime' | ForEach-Object { $_.Line.Trim() }
    Write-Host ($v -join "`n")
}
'start' {
    Get-Phone
    $dir = Join-Path $Runs (Get-Date -Format 'yyyy-MM-dd_HHmm'); New-Item -ItemType Directory -Force $dir | Out-Null
    & $Adb logcat -c
    & $Adb shell monkey -p $Pkg -c android.intent.category.LAUNCHER 1 | Out-Null
    Start-Sleep -Seconds 2
    $appPid = (& $Adb shell pidof $Pkg).Trim()
    if (-not $appPid) { throw 'The app did not start.' }
    Write-Host "Logging app (pid $appPid) to $dir\app.log. Do the checks on the phone; Ctrl-C to stop."
    # Everything the app process logs, crashes included.
    & $Adb logcat -v time --pid=$appPid | Tee-Object -FilePath "$dir\app.log"
}
'shot' {
    Get-Phone
    $dir = Get-LatestRun
    & $Adb shell screencap -p /sdcard/cc700_shot.png
    & $Adb pull /sdcard/cc700_shot.png "$dir\$Name.png" | Out-Null
    & $Adb shell rm /sdcard/cc700_shot.png
    Write-Host "Saved $dir\$Name.png"
}
'pull' {
    Get-Phone
    $dir = Get-LatestRun
    $files = & $Adb shell 'ls /sdcard/Download/*.gpx 2>/dev/null'
    if (-not $files) { Write-Host 'No .gpx in the phone''s Download folder. In the app, press GPX on an option and save it to Downloads.'; return }
    foreach ($f in $files) { $f = $f.Trim(); & $Adb pull $f "$dir\" | Out-Null; Write-Host "Pulled $f" }
}
'check' {
    $dir = Get-LatestRun
    $gpx = Get-ChildItem $dir -Filter *.gpx
    if (-not $gpx) { Write-Host "No GPX in ${dir}: run 'pull' first."; return }
    foreach ($g in $gpx) {
        [xml]$x = Get-Content -Raw $g.FullName
        $pts = @($x.SelectNodes('//*[local-name()="trkpt" or local-name()="rtept"]'))
        $km = 0.0
        for ($i = 1; $i -lt $pts.Count; $i++) {
            $a1 = [double]$pts[$i-1].lat * [math]::PI / 180; $a2 = [double]$pts[$i].lat * [math]::PI / 180
            $dl = ([double]$pts[$i].lon - [double]$pts[$i-1].lon) * [math]::PI / 180
            $h = [math]::Sin(($a2-$a1)/2) * [math]::Sin(($a2-$a1)/2) + [math]::Cos($a1) * [math]::Cos($a2) * [math]::Sin($dl/2) * [math]::Sin($dl/2)
            $km += 2 * 6371.0088 * [math]::Asin([math]::Sqrt($h))
        }
        $gap = 0.0
        if ($pts.Count -gt 1) {
            $a1 = [double]$pts[0].lat * [math]::PI / 180; $a2 = [double]$pts[-1].lat * [math]::PI / 180
            $dl = ([double]$pts[-1].lon - [double]$pts[0].lon) * [math]::PI / 180
            $h = [math]::Sin(($a2-$a1)/2) * [math]::Sin(($a2-$a1)/2) + [math]::Cos($a1) * [math]::Cos($a2) * [math]::Sin($dl/2) * [math]::Sin($dl/2)
            $gap = 2 * 6371008.8 * [math]::Asin([math]::Sqrt($h))
        }
        $loop = if ($gap -le 100) { 'loop closes' } else { 'DOES NOT close' }
        '{0}: {1} points, {2:N1} km, start to end {3:N0} m ({4})' -f $g.Name, $pts.Count, $km, $gap, $loop
    }
}
}
