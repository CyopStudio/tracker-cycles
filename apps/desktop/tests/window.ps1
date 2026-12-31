# Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
# GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
# The Windows app with no arguments and no console, as Explorer starts it: a
# window, the example in Documents, the log file. Usage: tests/window.ps1 APP.exe SHOT.png
param([string]$App, [string]$Shot)
$ErrorActionPreference = 'Stop'
$failed = 0
function Check($what, $ok) { Write-Host $(if ($ok) { "ok   $what" } else { $script:failed++; "FAIL $what" }) }
explorer.exe (Resolve-Path $App).Path  # (started from here it would have our console)
Start-Sleep 6
$p = Get-Process TrackerCycles -ErrorAction SilentlyContinue
Check 'it runs' ($null -ne $p)
Check 'it has a window' ($p -and $p.MainWindowTitle -like 'Tracker Cycles*work.tidal')
$work = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'Tracker Cycles\work.tidal'
Check 'work.tidal is made' (Test-Path $work)
$log = "$env:LOCALAPPDATA\TrackerCycles\log.txt"
Check 'log.txt' ((Test-Path $log) -and (Get-Content $log -Raw) -match 'SuperDirt at 127.0.0.1')
Check 'tracker.scd' (Test-Path "$env:LOCALAPPDATA\TrackerCycles\tracker.scd")
if (Test-Path $log) { Get-Content $log }
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
$b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
$i = New-Object System.Drawing.Bitmap $b.Width, $b.Height
[System.Drawing.Graphics]::FromImage($i).CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size)
$i.Save((Join-Path (Get-Location) $Shot))
if ($p) { [void]$p.CloseMainWindow(); Check 'it closes' ($p.WaitForExit(5000)) }
exit $failed
