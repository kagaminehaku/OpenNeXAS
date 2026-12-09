<#
Runs Ghidra headless and writes <Out>\<program>.jsonl with every function's BSim features
(tools\re\ghidra\ExportBsimFeatures.java), for bsim_match.py and vtable_match.py.

Either from a Ghidra project that already holds the analysed programs (opened read-only):
  .\tools\re\bsim_export.ps1 -Project "D:\GhidraRV\nexas majikoi re\nexasmaji.gpr" -Out bsim
or from exes, imported and analysed into a new project under <Out>\project (minutes per exe):
  .\tools\re\bsim_export.ps1 -Exe "E:\NeXAS\X\x.exe","D:\GhidraRV\nexas majikoi re\mjk.exe" -Out bsim

Ghidra: -Ghidra <install folder>, else $env:GHIDRA_INSTALL_DIR, else the newest D:\GhidraRV\ghidra_*.
Needs a JDK 21 (Ghidra finds it from its own settings or JAVA_HOME).
#>
param(
    [string]$Project = '',
    [string[]]$Exe = @(),
    [Parameter(Mandatory)][string]$Out,
    [string]$Ghidra = ''
)
$ErrorActionPreference = 'Stop'

if (-not $Ghidra) { $Ghidra = $env:GHIDRA_INSTALL_DIR }
if (-not $Ghidra) {
    $found = Get-ChildItem 'D:\GhidraRV' -Directory -Filter 'ghidra_*' -ErrorAction SilentlyContinue |
        ForEach-Object { Get-ChildItem $_.FullName -Directory -Filter 'ghidra_*' } |
        Sort-Object Name -Descending | Select-Object -First 1
    if ($found) { $Ghidra = $found.FullName }
}
$headless = Join-Path $Ghidra 'support\analyzeHeadless.bat'
if (-not (Test-Path $headless)) { throw "analyzeHeadless.bat not found; pass -Ghidra <Ghidra install folder>" }

$scripts = Join-Path $PSScriptRoot 'ghidra'
$Out = [IO.Path]::GetFullPath($Out)
New-Item -ItemType Directory -Force $Out | Out-Null
$log = Join-Path $Out 'export.log'

if ($Project) {
    $gpr = [IO.Path]::GetFullPath($Project)
    $dir = Split-Path $gpr -Parent
    $name = [IO.Path]::GetFileNameWithoutExtension($gpr)
    & $headless $dir $name -process -readOnly -noanalysis -scriptPath $scripts `
        -postScript ExportBsimFeatures.java $Out *> $log
} elseif ($Exe.Count -gt 0) {
    $projDir = Join-Path $Out 'project'
    New-Item -ItemType Directory -Force $projDir | Out-Null
    $importArgs = @('-import') + ($Exe | ForEach-Object { [IO.Path]::GetFullPath($_) })
    & $headless $projDir bsim @importArgs -overwrite -scriptPath $scripts `
        -postScript ExportBsimFeatures.java $Out *> $log
} else {
    throw 'pass -Project <file.gpr> or -Exe <exe>[,<exe>...]'
}
Get-Content $log | Select-String -CaseSensitive 'exported \d+ functions|ERROR' | ForEach-Object { $_.Line.Trim() }
Write-Host "log: $log"
