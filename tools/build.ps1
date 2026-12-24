# Builds the mod. On the shared test machine, start it through _game-test/lab_slot.py build, which lets one build run at a time.
# -Lab also builds the shader check and the steer plugin.
param([string]$Framework = "$PSScriptRoot\..\..\_wt\fw-modding", [string]$Radiance = "$PSScriptRoot\..\..\MMORPGTycoon2-Radiance", [switch]$Lab)
$ErrorActionPreference = 'Stop'
$mod = (Resolve-Path "$PSScriptRoot\..").Path
$cmake = @(& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -find '**\cmake.exe')[0]
$me = Get-Process -Id $PID; $me.PriorityClass = 'BelowNormal'; $me.ProcessorAffinity = 15
$options = @("-DMT2FW_SOURCE=$((Resolve-Path $Framework).Path.Replace('\','/'))", "-DENVIRONMENT_LAB=$(if ($Lab) { 'ON' } else { 'OFF' })")
if ($Lab -and (Test-Path $Radiance)) { $options += "-DRADIANCE_SOURCE=$((Resolve-Path $Radiance).Path.Replace('\','/'))" }
& $cmake -S $mod -B "$mod\build" @options
if ($LASTEXITCODE) { 'error: configure failed'; exit 1 }
& $cmake --build "$mod\build" --config Release -- /m:4 /nodeReuse:false /v:m
if ($LASTEXITCODE) { 'error: build failed'; exit 1 }
'info: build ok'
