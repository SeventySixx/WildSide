# Builds the release and puts it together in dist\: the folder and its zip.
#   powershell -ExecutionPolicy Bypass -File tools\make_release.ps1 [-Preset local-win] [-Python <embeddable python folder>]
# The version is the one of CMakeLists.txt: check it before running this.
param(
    [string]$Preset = 'local-win',
    [string]$Python = "$PSScriptRoot\..\..\toolchain\python-embed"
)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path "$PSScriptRoot\..").Path
Set-Location $repo
# This machine builds with the copies in ..\toolchain only; the CI brings its own CMake and Ninja.
if (Test-Path "$repo\..\toolchain\cmake") { . "$repo\tools\toolchain.ps1" }
if (-not (Test-Path "$Python\python.exe")) { throw "No embeddable Python in $Python (see docs/public/TOOLS.md)" }

$build = "$repo\build\release"
cmake --preset $Preset -B $build -DCMAKE_BUILD_TYPE=Release -DWILDSIDE_STATIC_RUNTIME=ON
if ($LASTEXITCODE -ne 0) { throw 'configure failed' }
cmake --build $build --target wildside wildside-setup ws_tests
if ($LASTEXITCODE -ne 0) { throw 'build failed' }
ctest --test-dir $build --output-on-failure
if ($LASTEXITCODE -ne 0) { throw 'tests failed' }

$version = [regex]::Match((Get-Content CMakeLists.txt -Raw), 'project\(WildSide VERSION ([0-9.]+)').Groups[1].Value
$name = "WildSide-v$version-Windows-x64"  # RecompLauncher picks by these words
# The package is put together on a clean stage, which is what gets zipped: dist\<name> may hold an installed game,
# whose converted data must never travel.
$out = "$repo\dist\stage\$name"
if (Test-Path "$repo\dist\stage") { Remove-Item -Recurse -Force -Confirm:$false "$repo\dist\stage" }
New-Item -ItemType Directory -Force $out, "$out\converter", "$out\python", "$out\licenses" | Out-Null

Copy-Item "$build\wildside.exe", "$build\wildside-setup.exe", "$build\SDL3.dll", "$build\logo.png" $out
Copy-Item "$repo\tools\convert_levels.py", "$repo\tools\extract_*.py", "$repo\tools\md_*.py" "$out\converter"
Copy-Item "$Python\*" "$out\python" -Recurse
Copy-Item "$repo\packaging\README.txt", "$repo\packaging\recomplauncher.json", "$repo\LICENSE", "$repo\licenses.md" $out
$licenses = @{
    'zlib.txt'       = "$build\_deps\zlib-src\LICENSE"
    'bzip2.txt'      = "$build\_deps\bzip2-src\LICENSE"
    'xz.txt'         = "$build\_deps\xz-src\COPYING.0BSD"
    'libarchive.txt' = "$build\_deps\libarchive-src\COPYING"
    'ymfm.txt'       = "$repo\third_party\ymfm\LICENSE"
    'retrofx.txt'    = "$repo\libs\retrofx\LICENSE"
    'SDL3.txt'       = "$repo\..\toolchain\SDL3\LICENSE.txt"
    'llvm.txt'       = "$repo\..\toolchain\llvm-mingw\LICENSE.TXT"
    'mingw-w64-runtime.txt' = "$repo\..\toolchain\llvm-mingw\x86_64-w64-mingw32\share\mingw32\COPYING.MinGW-w64-runtime.txt"
}
foreach ($entry in $licenses.GetEnumerator()) {
    $found = Get-Item $entry.Value -ErrorAction SilentlyContinue
    if (-not $found) { $found = Get-ChildItem (Split-Path $entry.Value) -Recurse -Filter (Split-Path $entry.Value -Leaf) -ErrorAction SilentlyContinue | Select-Object -First 1 }
    if ($found) { Copy-Item $found.FullName "$out\licenses\$($entry.Key)" }
    else { Write-Warning "licence text not found: $($entry.Value)" }
}

# No console window may come up for the player: both programs are windowed ones, and the converter runs on pythonw.
foreach ($exe in 'wildside.exe', 'wildside-setup.exe') {
    $bytes = [IO.File]::ReadAllBytes("$out\$exe")
    $header = [BitConverter]::ToInt32($bytes, 0x3C)
    if ([BitConverter]::ToUInt16($bytes, $header + 0x5C) -ne 2) { throw "$exe would open a console window" }
}
if (-not (Test-Path "$out\python\pythonw.exe")) { throw 'the package has no pythonw.exe' }
if (-not (Select-String -Path "$repo\src\platform\setup_app.cpp" -Pattern 'python/pythonw\.exe' -Quiet)) {
    throw 'the installer no longer runs the converter with pythonw.exe'
}

$zip = "$repo\dist\$name.zip"
if (Test-Path $zip) { Remove-Item -Force -Confirm:$false $zip }
Compress-Archive -Path $out -DestinationPath $zip
# Lay the new files over the folder to try the release in, leaving its data, saves and settings.
New-Item -ItemType Directory -Force "$repo\dist\$name" | Out-Null
Copy-Item "$out\*" "$repo\dist\$name" -Recurse -Force
Remove-Item -Recurse -Force -Confirm:$false "$repo\dist\stage"
"Release: $zip"
