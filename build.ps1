# Builds Sundown Ridge natively on Windows x64 (DirectX 12) with MinGW-w64.
# The Windows counterpart of build.sh. Usage:
#   .\build.ps1             -> build\SundownRidge.exe
#   .\build.ps1 scenetest   -> build\scenetest.exe (scenery-only camera harness)
param([string]$Target = "game")
$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

function Find-Tool([string]$name, [string[]]$fallbacks) {
    $cmd = Get-Command $name -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    foreach ($f in $fallbacks) { $hit = Get-Item $f -ErrorAction SilentlyContinue | Select-Object -First 1; if ($hit) { return $hit.FullName } }
    throw "Could not find $name. Install it (see README) or add it to PATH."
}
$cxx = Find-Tool "g++" @("$env:LOCALAPPDATA\Microsoft\WinGet\Packages\BrechtSanders.WinLibs.*\mingw64\bin\g++.exe", "C:\msys64\ucrt64\bin\g++.exe")
$python = Find-Tool "py" @("$env:LOCALAPPDATA\Programs\Python\Python3*\python.exe", "C:\Program Files\Python3*\python.exe")

# embed the shaders, keeping the old file (and its timestamp) when nothing changed so builds stay incremental
$inc = "src\ShaderSources.inc"
$before = if (Test-Path $inc) { [IO.File]::ReadAllText((Resolve-Path $inc)) } else { $null }
$stamp = if (Test-Path $inc) { (Get-Item $inc).LastWriteTimeUtc } else { $null }
& $python tools\embed.py
if ($LASTEXITCODE -ne 0) { throw "tools\embed.py failed" }
if ($before -ne $null -and [IO.File]::ReadAllText((Resolve-Path $inc)) -eq $before) { (Get-Item $inc).LastWriteTimeUtc = $stamp }

$flags = @("-std=c++17", "-O2", "-DWIDL_EXPLICIT_AGGREGATE_RETURNS", "-DNOMINMAX=", "-Wall", "-Wno-unused-variable", "-Wno-unused-function",
           "-Wno-missing-braces", "-ffast-math", "-march=x86-64-v2")
$libs = @("-static", "-ld3d12", "-ldxgi", "-lole32", "-luser32", "-lgdi32", "-lwinmm", "-lshell32", "-luuid", "-mwindows")
$engine = "Common Platform Gfx Mesh Renderer Foliage Skinned Environment World WorldMeshes WorldGen Interiors".Split(" ") | ForEach-Object { "src\$_.cpp" }
$game = "Ui Audio Characters Game GameWorld GameHud Story Law Talk Encounters Cutscene main".Split(" ") | ForEach-Object { "src\$_.cpp" }

New-Item -ItemType Directory -Force "build\obj" | Out-Null
$newestHeader = (Get-ChildItem src -Recurse -Include *.h, *.hlsli, *.inc | Measure-Object LastWriteTimeUtc -Maximum).Maximum
$jobs = @()
foreach ($f in $engine + $game) {
    if (-not (Test-Path $f)) { continue }
    $o = "build\obj\" + [IO.Path]::GetFileNameWithoutExtension($f) + ".o"
    $stale = -not (Test-Path $o)
    if (-not $stale) { $ot = (Get-Item $o).LastWriteTimeUtc; $stale = (Get-Item $f).LastWriteTimeUtc -gt $ot -or $newestHeader -gt $ot }
    if ($stale) {
        Write-Host "  CXX $f"
        $p = Start-Process -FilePath $cxx -ArgumentList ($flags + @("-c", $f, "-o", $o)) -NoNewWindow -PassThru
        $null = $p.Handle   # keeps the handle open so ExitCode is readable after the process ends
        $jobs += [pscustomobject]@{ Proc = $p; Obj = $o }
    }
}
$failed = $false
foreach ($j in $jobs) {
    $j.Proc.WaitForExit()
    if ($j.Proc.ExitCode -ne 0) { $failed = $true; Remove-Item $j.Obj -ErrorAction SilentlyContinue }   # never link a half-written object
}
if ($failed) { throw "Compilation failed (see errors above)." }

if ($Target -eq "scenetest") {
    $objs = $engine | ForEach-Object { "build\obj\" + [IO.Path]::GetFileNameWithoutExtension($_) + ".o" }
    & $cxx @flags test\scenetest.cpp @objs -o build\scenetest.exe @libs
    if ($LASTEXITCODE -ne 0) { throw "Link failed." }
    Write-Host "built build\scenetest.exe"
} else {
    $objs = ($engine + $game) | Where-Object { Test-Path $_ } | ForEach-Object { "build\obj\" + [IO.Path]::GetFileNameWithoutExtension($_) + ".o" }
    & $cxx @flags @objs -o build\SundownRidge.exe @libs
    if ($LASTEXITCODE -ne 0) { throw "Link failed." }
    Write-Host "built build\SundownRidge.exe"
}
