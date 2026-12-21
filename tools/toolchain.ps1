# Dot-source this file:  . tools\toolchain.ps1
# Sets up an environment that uses ONLY the copies in <project>\toolchain (boundary rule 8 in CLAUDE.md):
# PATH = toolchain bins + Windows system folders (no other tools, so a missing copy fails loudly),
# JAVA_HOME, and temp/user/AppData folders redirected into WildSide\scratch\ so Ghidra/Java never write outside the project.
$ws = Split-Path -Parent $PSScriptRoot                 # ...\WildSide
$projectRoot = Split-Path -Parent $ws                  # <PROJECT_ROOT>
$tc = Join-Path $projectRoot 'toolchain'
$home2 = Join-Path $ws 'scratch\home'
foreach ($d in 'tmp', 'home', 'home\AppData\Roaming', 'home\AppData\Local') { New-Item -ItemType Directory -Force (Join-Path $ws "scratch\$d") | Out-Null }
$env:PATH = ((@("$tc\cmake\bin", "$tc\ninja", "$tc\llvm-mingw\bin", "$tc\jdk\bin") -join ';') + ";$env:SystemRoot\System32;$env:SystemRoot;$env:SystemRoot\System32\WindowsPowerShell\v1.0")
$env:JAVA_HOME = "$tc\jdk"
$env:TEMP = $env:TMP = (Join-Path $ws 'scratch\tmp')
$env:USERPROFILE = $home2
$env:APPDATA = Join-Path $home2 'AppData\Roaming'
$env:LOCALAPPDATA = Join-Path $home2 'AppData\Local'
$env:JAVA_TOOL_OPTIONS = "-Duser.home=`"$home2`""
$env:GHIDRA_INSTALL_DIR = "$tc\ghidra"
