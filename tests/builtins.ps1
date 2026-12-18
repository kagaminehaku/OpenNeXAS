# Writes docs\builtins.tsv: every builtin id the game's scripts call, with its name and note from
# NEXAS_BUILTINS (src\OpenNeXAS.Core\include\opcodes.h), how often the scripts call it, the first
# file that does, and whether the VM (script_vm*.cpp: the dispatchers per generation) has a case for it.
#
#   .\tests\builtins.ps1 -Folder "E:\NeXAS\<game>" [-Out docs\builtins.tsv]
#
# Status: "case" = the VM does something for it; "no case" = it runs as a no-op returning 0 (the
# list adding-a-game.md "Builtins" works from). Build the tools first (build.ps1).
param(
    [Parameter(Mandatory)][string]$Folder,
    [string]$Part = '',
    [string]$Out = ''
)
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot -Parent
if (-not $Out) { $Out = Join-Path $Root 'docs\builtins.tsv' }
$tools = @('build\cpp-Release\Release', 'build\cpp-Debug\Debug') | ForEach-Object { Join-Path $Root "$_\nexas_tools.exe" } |
    Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $tools) { throw 'nexas_tools.exe not found: build first (build.ps1)' }

# Names and notes: X(Name, 0xNNN) /* note */
$names = @{}
foreach ($line in Get-Content (Join-Path $Root 'src\OpenNeXAS.Core\include\opcodes.h') -Encoding UTF8) {
    if ($line -match 'X\((\w+),\s*0x([0-9a-fA-F]+)\)\s*(?:/\*\s*(.*?)\s*\*/)?') {
        $names[[Convert]::ToInt32($Matches[2], 16)] = @{ Name = $Matches[1]; Note = $Matches[3] }
    }
}
$vm = (Get-ChildItem (Join-Path $Root 'src\OpenNeXAS.Core\src') -Recurse -Filter 'script_vm*.cpp' |
    ForEach-Object { Get-Content $_.FullName -Raw -Encoding UTF8 }) -join "`n"
$cases = [Collections.Generic.HashSet[string]]::new()
foreach ($m in [regex]::Matches($vm, 'case builtin::(\w+)\s*:')) { [void]$cases.Add($m.Groups[1].Value) }

[Console]::OutputEncoding = [Text.Encoding]::UTF8
$rows = [Collections.Generic.List[string]]::new()
$rows.Add("id`tname`tcalls`tfirst file`tvm`tnote")
$missing = 0
$partArgs = if ($Part) { @('--part', $Part) } else { @() }
foreach ($line in & $tools opcheck $Folder -a @partArgs) {
    if ($line -notmatch '^\s+0x([0-9a-f]+) x(\d+) (\S+) \(first in (.+)\)$') { continue }
    $id = [Convert]::ToInt32($Matches[1], 16)
    $entry = $names[$id]
    $name = if ($entry) { $entry.Name } else { '' }
    $status = if ($entry -and $cases.Contains($name)) { 'case' } else { 'no case' }
    if ($status -ne 'case') { $missing++ }
    $note = if ($entry) { $entry.Note } else { '' }
    $rows.Add(("0x{0:x3}`t{1}`t{2}`t{3}`t{4}`t{5}" -f $id, $name, $Matches[2], $Matches[4], $status, $note))
}
[IO.File]::WriteAllLines($Out, $rows, [Text.UTF8Encoding]::new($false))
Write-Host "$($rows.Count - 1) builtins, $missing without a case: $Out"
exit 0
