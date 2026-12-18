param(
    [Parameter(Mandatory)][string]$Folder,
    [string]$Out = '',
    [int]$BootWaits = 5000,
    [switch]$NoSweep
)
# Tries a game OpenNeXAS has not played yet, every step of docs/adding-a-game.md that runs on its
# own, and writes $Out\report.md: what passed, what did not, and the next step for each finding.
#
#   .\tests\newgame.ps1 -Folder "E:\NeXAS\<game>" [-Out newgame-<game>] [-NoSweep]
#
# Steps: nexas_tools probe (generation and System.dat profile), arccheck, oggcheck, datcheck,
# voicecheck, opcheck, exeinfo; then, for a generation that plays, nexas_run from the boot script
# for $BootWaits waits and tests\sweep.ps1 (not with -NoSweep). Each tool's output is kept in
# $Out\<step>.txt.
# The script ends with exit code 2 when there is something to do. Nothing is written to the game
# folder. Build the tools first (build.ps1, or cmake --build build\cpp-Release --config Release).

$root = Split-Path $PSScriptRoot -Parent
function Tool($name) {
    foreach ($config in 'cpp-Release\Release', 'cpp-Debug\Debug') {
        $exe = Join-Path $root "build\$config\$name.exe"
        if (Test-Path -LiteralPath $exe) { return $exe }
    }
    throw "Build $name first (build\cpp-Release or build\cpp-Debug)"
}
$tools = Tool 'nexas_tools'
$run = Tool 'nexas_run'
if (-not (Test-Path -LiteralPath $Folder)) { throw "No folder $Folder" }
if (-not $Out) { $Out = 'newgame-' + (Split-Path -Leaf $Folder) }
New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path -LiteralPath $Out).Path
[Console]::OutputEncoding = [Text.Encoding]::UTF8

$report = [Collections.Generic.List[string]]::new()
$findings = [Collections.Generic.List[string]]::new()
function Step($title) { Write-Host "== $title"; $report.Add(''); $report.Add("## $title"); $report.Add('') }
function Note($text) { Write-Host "   $text"; $report.Add($text) }
function Finding($text) { $findings.Add($text); Note "**To do:** $text" }
function Run($name, $exe, [string[]]$arguments) {
    $file = Join-Path $Out "$name.txt"
    # PowerShell 5.1 writes redirected output as UTF-16: lines are written as UTF-8 here
    & $exe @arguments 2>&1 | ForEach-Object { "$_" } | Set-Content -LiteralPath $file -Encoding UTF8
    $code = $LASTEXITCODE
    return @{ Code = $code; Lines = @(Get-Content -LiteralPath $file -Encoding UTF8); File = "$name.txt" }
}
function Field($lines, $name) {
    $line = $lines | Where-Object { $_ -match "^$name\s+" } | Select-Object -First 1
    if ($line) { return ($line -replace "^$name\s+", '').Trim() } else { return '' }
}

# 1. The game
Step 'The game (nexas_tools probe)'
$probe = Run 'probe' $tools @('probe', $Folder)
$probe.Lines | Where-Object { $_ -notmatch '^(tables|sprites)\s' } | ForEach-Object { Note $_ }
$generation = (Field $probe.Lines 'generation') -replace ' .*', ''
$plays = (Field $probe.Lines 'generation') -match '\(plays\)'
$boot = Field $probe.Lines 'boot'
if (-not $plays) {
    Finding "Generation ""$generation"" does not play yet - adding-a-game.md, ""Another generation""."
}
foreach ($n in $probe.Lines | Where-Object { $_ -like 'note: *' }) {
    if ($plays) { Finding "$($n.Substring(6)) - adding-a-game.md, ""The profile""." }
}

# 2. Archives
Step 'Archives (nexas_tools arccheck)'
$arc = Run 'arccheck' $tools @('arccheck', $Folder)
$arc.Lines | ForEach-Object { Note ($_ -replace '\s+', ' ') }
if ($arc.Code -ne 0) { Finding "Entries that do not read ($($arc.File)) - adding-a-game.md, ""Archives""." }

Step 'Sound files (nexas_tools oggcheck)'
$ogg = Run 'oggcheck' $tools @('oggcheck', $Folder)
$ogg.Lines | Where-Object { $_ -match 'files, .* hours|FAILED| ch ' } | ForEach-Object { Note $_.Trim() }
if ($ogg.Code -ne 0) { Finding "Sound files that do not decode exactly ($($ogg.File)) - adding-a-game.md, ""Archives""." }

# 3. Tables and sprites
Step 'Tables and sprites (nexas_tools datcheck)'
$dat = Run 'datcheck' $tools @('datcheck', $Folder)
$dat.Lines | Where-Object { $_ -match 'tables, .* sprites|cannot parse|ignored\)' } | Select-Object -First 12 | ForEach-Object { Note $_.Trim() }
if ($dat.Code -ne 0 -and $plays) { Finding "Tables or sprites that do not parse ($($dat.File)) - adding-a-game.md, ""Tables and sprites""." }
elseif ($dat.Code -ne 0) { Note "(expected for the $generation generation: its tables are fixed-size records)" }

Step 'Character voice switches (nexas_tools voicecheck)'
$voice = Run 'voicecheck' $tools @('voicecheck', $Folder)
$voice.Lines | Where-Object { $_ -match '^=== part |^switches used |: OFF |^cannot |^no character' } | ForEach-Object { Note $_.Trim() }
if ($voice.Code -ne 0 -and $plays) { Finding "Character voices switched off by default ($($voice.File)) - check Settings::voice_switch_on and Settings::set_profile_defaults." }
elseif ($voice.Code -ne 0) { Note "(expected until Char.dat and voice switches are wired for the $generation generation)" }

# 4. Scripts
Step 'Scripts (nexas_tools opcheck)'
$op = Run 'opcheck' $tools @('opcheck', $Folder)
$op.Lines | Where-Object { $_ -match 'scripts, |^opcodes|^builtins|^note|cannot load' } | ForEach-Object { Note $_.Trim() }
if ($op.Lines -match 'cannot load') { Finding "Scripts that do not load ($($op.File)) - adding-a-game.md, ""Scripts""." }
$op.Lines | Where-Object { $_ -match '^\s+op \d+ x' } | ForEach-Object { Finding "Unknown opcode: $($_.Trim()) - adding-a-game.md, ""Scripts""." }
$top = @($op.Lines | Where-Object { $_ -match '^\s+0x[0-9a-f]+ x' } | Select-Object -First 8 | ForEach-Object { $_.Trim() -replace ' \(first in .*', '' })
if ($top.Count -gt 0) { Note ("most used not identified: " + ($top -join ', ')) }

# 5. The executable
Step 'The executable (nexas_tools exeinfo)'
$exe = Run 'exeinfo' $tools @('exeinfo', $Folder)
$exe.Lines | Select-Object -First 4 | ForEach-Object { Note $_.Trim() }
if ($exe.Code -ne 0) { Finding "The .exe was not read ($($exe.File)) - adding-a-game.md, ""The executable""." }

if ($plays) {
    # 6. From the start
    Step "From the start (nexas_run, $BootWaits waits)"
    $file, $function = ($boot -split ' #')
    $start = Run 'boot' $run @($Folder, $file, $function, $BootWaits)
    $start.Lines | Select-Object -First 1 | ForEach-Object { Note $_ }
    $messages = @($start.Lines | Where-Object { $_ -match '^\[\d+\] .*: ' -and $_ -notmatch '^\[\d+\] (wait|CHOICE|BUTTON|SYSTEM MENU)' }).Count
    Note "$messages lines shown, $(@($start.Lines -match '^\[\d+\] CHOICE').Count) choices, $(@($start.Lines -match '^\[\d+\] BUTTON').Count) buttons"
    $start.Lines | Where-Object { $_ -match '^\[\d+\] ENDED|^unhandled builtins' } | ForEach-Object { Note $_ }
    if ($start.Lines -match 'start .*: False') { Finding "The boot script does not start (boot.txt) - adding-a-game.md, ""It stops""." }
    elseif ($messages -eq 0) { Finding "No line shown from the start in $BootWaits waits (boot.txt) - adding-a-game.md, ""It stops""." }

    # 7. Sweep
    if (-not $NoSweep) {
        Step 'Sweep (tests\sweep.ps1)'
        $sweepOut = Join-Path $Out 'sweep'
        & (Join-Path $PSScriptRoot 'sweep.ps1') -Folder $Folder -Out $sweepOut *>&1 | ForEach-Object { "$_" } |
            Set-Content -LiteralPath (Join-Path $Out 'sweep.txt') -Encoding UTF8
        $sweepLines = @(Get-Content -LiteralPath (Join-Path $Out 'sweep.txt') -Encoding UTF8)
        $sweepLines | Where-Object { $_ -match 'scenes in|^\s{2}\S+\s+\d+$|^Builtins without|^Every builtin' } | ForEach-Object { Note $_.Trim() }
        foreach ($b in $sweepLines | Where-Object { $_ -match '^\s{4}\d{3}\s' } | Select-Object -First 10) {
            Finding "Sweep: $($b.Trim()) - adding-a-game.md, ""It stops""."
        }
        $unhandled = @($sweepLines | Where-Object { $_ -match '^\s{4}0x[0-9a-f]+' } | ForEach-Object { ($_.Trim() -split '\s+')[0] })
        if ($unhandled.Count -gt 0) {
            Finding "$($unhandled.Count) builtins ran without a case in the VM, most calls first: $(($unhandled | Select-Object -First 12) -join ', ') (sweep.txt) - adding-a-game.md, ""Builtins""."
        }
    }
} else {
    Step 'From the start and sweep'
    Note "Not run: the VM's builtins are the Majikoi generation's; a game of the $generation generation would run with the wrong ones."
}

# The report
$head = @("# $(Split-Path -Leaf $Folder)", '', "Tried on $(Get-Date -Format 'yyyy-MM-dd HH:mm') by tests\newgame.ps1; generation: $generation", '')
if ($findings.Count -eq 0) {
    $head += '**Nothing to do: it plays through.** Update the docs (adding-a-game.md, "When it plays through").'
} else {
    $head += "**$($findings.Count) to do:**"
    $head += ($findings | ForEach-Object { "- $_" })
}
$file = Join-Path $Out 'report.md'
[IO.File]::WriteAllLines($file, [string[]]($head + $report), [Text.UTF8Encoding]::new($false))
Write-Host ''
Write-Host "$($findings.Count) to do. Report: $file"
if ($findings.Count -gt 0) { exit 2 }
