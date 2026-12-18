param(
    [Parameter(Mandatory)][string]$Folder,
    [string]$Part = '',
    [string]$Out = '',
    [int]$Parallel = 4,
    [int]$Waits = 200000,
    [string[]]$Only = @(),
    [string]$Again = ''
)
# Sweeps a game: every scene (a script function with message lines that is not a subroutine, from
# "nexas_tools scenes") run through by the headless VM ("nexas_run --sweep": every line clicked,
# the first choice and the first button taken), a process each, $Parallel at a time. Writes
# $Out\logs\<n>.txt and $Out\summary.tsv, and prints how the scenes ended, the lines shown, the
# scenes that did not end, and the builtins the VM has no case for, with how often they ran.
#
#   .\tests\sweep.ps1 -Folder "E:\NeXAS\<game>" [-Out sweep-<game>] [-Parallel 4]
#
# A scene ends "ended" (its function returned) or "left <file>" (the script went on in another
# file, e.g. CharSelect.bin or System.bin); "out of waits" means it ran $Waits waits without
# ending (a loop waiting on something the VM does not do); "cannot start" that the file or
# function is missing. -Only "<file>:<function>",...: those scenes alone; -Again <summary.tsv of
# an earlier sweep>: its scenes that did not end, alone. Exit code 2 when a scene did not end.
# Build the tools first (build.ps1, or cmake --build build\cpp-Release --config Release).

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
if (-not $Out) { $Out = 'sweep-' + (Split-Path -Leaf $Folder) }
[Console]::OutputEncoding = [Text.Encoding]::UTF8
New-Item -ItemType Directory -Force (Join-Path $Out 'logs') | Out-Null
$Out = (Resolve-Path -LiteralPath $Out).Path

$partArgs = if ($Part) { @('--part', $Part) } else { @() }
$scenes = @(& $tools scenes $Folder @partArgs 2>$null | ForEach-Object {
    $f = "$_" -split "`t"
    [pscustomobject]@{ File = $f[0]; Function = [int]$f[1]; Lines = [int]$f[2]; Title = $f[3] }
})
if ($Again) {
    $Only += @(Import-Csv -LiteralPath $Again -Delimiter "`t" -Encoding UTF8 |
        Where-Object { $_.Result -notmatch '^(ended|left)' } | ForEach-Object { "$($_.File):$($_.Function)" })
    if ($Only.Count -eq 0) { "Every scene of $Again ended."; return }
}
if ($Only.Count -gt 0) { $scenes = @($scenes | Where-Object { $Only -contains "$($_.File):$($_.Function)" }) }
if ($scenes.Count -eq 0) { throw "No scenes in $Folder (nexas_tools scenes)" }

$clock = [Diagnostics.Stopwatch]::StartNew()
$running = @{}
$queue = [Collections.Queue]::new()
for ($i = 0; $i -lt $scenes.Count; ++$i) { $queue.Enqueue($i) }
while ($queue.Count -gt 0 -or $running.Count -gt 0) {
    while ($queue.Count -gt 0 -and $running.Count -lt $Parallel) {
        $i = $queue.Dequeue()
        $s = $scenes[$i]
        $log = Join-Path $Out ('logs\{0:D3}' -f $i)
        $runArgs = @("`"$Folder`"", "`"$($s.File)`"", $s.Function, $Waits, '--sweep')
        if ($Part) { $runArgs += @('--part', "`"$Part`"") }
        $running[$i] = Start-Process -FilePath $run -NoNewWindow -PassThru `
            -ArgumentList $runArgs `
            -RedirectStandardOutput "$log.txt" -RedirectStandardError "$log.err"
    }
    Start-Sleep -Milliseconds 200
    foreach ($i in @($running.Keys)) { if ($running[$i].HasExited) { $running.Remove($i) } }
}

# summary.tsv: one row a scene
$rows = for ($i = 0; $i -lt $scenes.Count; ++$i) {
    $s = $scenes[$i]
    $log = Join-Path $Out ('logs\{0:D3}.txt' -f $i)
    $line = Get-Content -LiteralPath $log -Encoding UTF8 -ErrorAction SilentlyContinue | Where-Object { $_ -like '`[sweep`]*' } | Select-Object -First 1
    $f = if ($line) { $line -split "`t" } else { @() }
    [pscustomobject]@{
        Log = '{0:D3}' -f $i; File = $s.File; Function = $s.Function; Title = $s.Title; Lines = $s.Lines
        Result = if ($f.Count -gt 3) { $f[3] } else { 'no summary (crashed?)' }
        Messages = if ($f.Count -gt 4) { [int]$f[4] } else { 0 }
        Choices = if ($f.Count -gt 5) { [int]$f[5] } else { 0 }
        Waits = if ($f.Count -gt 6) { [int]$f[6] } else { 0 }
        Ms = if ($f.Count -gt 7) { [int]$f[7] } else { 0 }
        Unhandled = if ($f.Count -gt 8) { $f[8] } else { '' }
    }
}
$tsv = Join-Path $Out 'summary.tsv'
$text = @(($rows | ConvertTo-Csv -Delimiter "`t" -NoTypeInformation) -replace '"', '')
[IO.File]::WriteAllLines($tsv, [string[]]$text, [Text.UTF8Encoding]::new($false))

$done = @($rows | Where-Object { $_.Result -match '^(ended|left)' })
$bad = @($rows | Where-Object { $_.Result -notmatch '^(ended|left)' })
"$($scenes.Count) scenes in $([Math]::Round($clock.Elapsed.TotalSeconds, 1)) s; $(($rows | Measure-Object Messages -Sum).Sum) lines shown, $(($rows | Measure-Object Choices -Sum).Sum) choices"
$rows | Group-Object { ($_.Result -split ' ')[0] } | Sort-Object Count -Descending | ForEach-Object { '  {0,-14} {1}' -f $_.Name, $_.Count }
if ($bad.Count -gt 0) {
    'Scenes that did not end:'
    $bad | ForEach-Object { '    {0}  {1} #{2}  {3}  (logs\{0}.txt)' -f $_.Log, $_.File, $_.Function, $_.Result }
}

# Builtins without a case in the VM: calls summed over the scenes, and in how many scenes they ran
$calls = @{}; $inScenes = @{}
foreach ($r in $rows) {
    foreach ($item in ($r.Unhandled -split ', ' | Where-Object { $_ })) {
        if ($item -match '^(0x[0-9a-f]+) x(\d+)(?: (\S+))?') {
            $key = if ($Matches[3]) { "$($Matches[1]) $($Matches[3])" } else { $Matches[1] }
            $calls[$key] = [int]$calls[$key] + [int]$Matches[2]
            $inScenes[$key] = [int]$inScenes[$key] + 1
        }
    }
}
if ($calls.Count -eq 0) { 'Every builtin the scenes ran has a case in the VM.' }
else {
    "Builtins without a case in the VM ($($calls.Count)), most calls first:"
    $calls.GetEnumerator() | Sort-Object Value -Descending | ForEach-Object {
        '    {0,-26} x{1} in {2} scenes' -f $_.Key, $_.Value, $inScenes[$_.Key]
    }
}
"Summary: $tsv"
if ($bad.Count -gt 0) { exit 2 }
