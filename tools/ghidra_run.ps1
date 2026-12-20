# Runs a Ghidra headless script against the persistent KidChameleon project (read-only, no analysis).
# Usage: powershell -File tools/ghidra_run.ps1 -Script Dis.java -ScriptArgs "5aa 120"
#        (several scripts: -Script "Dis.java 5aa 20 -postScript Xref.java fffff80a" is NOT supported; run twice or
#         pass the raw tail via -Raw)
# Output goes to WildSide/scratch/ghidra_last.txt (git-ignored; may contain ROM-derived data).
# Needs the standing authorisation recorded in CLAUDE.md (Ghidra + JDK under <TOOLS_DIR>).
param(
    [string]$Script = "Entry.java",
    [string]$ScriptArgs = "",
    [string]$Raw = "",            # raw "-postScript A.java x -postScript B.java y" chain; overrides -Script
    [int]$TimeoutSec = 180
)
$root = Split-Path -Parent $PSScriptRoot
$proj = Join-Path (Split-Path -Parent $root) "ghidra"
$out = Join-Path $root "scratch\ghidra_last.txt"
$err = Join-Path $root "scratch\ghidra_last_err.txt"
New-Item -ItemType Directory -Force (Join-Path $root "scratch") | Out-Null
$chain = if ($Raw) { $Raw } else { "-postScript $Script $ScriptArgs" }
$a = "`"$proj`" KidChameleon -process `"Kid Chameleon USA - Europe.md`" -noanalysis -readOnly " +
     "-scriptPath `"$(Join-Path $root 'tools\ghidra_scripts')`" $chain"
$p = Start-Process -FilePath '<TOOLS_DIR>\ghidra_12.2_PUBLIC\support\analyzeHeadless.bat' -ArgumentList $a `
     -RedirectStandardOutput $out -RedirectStandardError $err -PassThru -WindowStyle Hidden
if (-not $p.WaitForExit($TimeoutSec * 1000)) { Write-Output "TIMEOUT"; Stop-Process -Id $p.Id -Force }
Get-Content $out | Where-Object { $_ -match '\.java>|ERROR' } |
    ForEach-Object { $_ -replace '^INFO\s+\S+\.java> ', '' -replace '\s+\(GhidraScript\)\s*$', '' }
