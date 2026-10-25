# Builds and runs the host unit tests for the AWA frame parser.
#
# Uses g++ when it is on PATH, otherwise the MSVC toolchain shipped with Visual Studio Build Tools.

$ErrorActionPreference = 'Stop'

$here = $PSScriptRoot
$repo = Split-Path -Parent (Split-Path -Parent $here)
$componentDir = Join-Path $repo 'components\hyperhdr_awa'
$buildDir = Join-Path $here 'build'
$exe = Join-Path $buildDir 'test_awa_receiver.exe'

New-Item -ItemType Directory -Force -Path $buildDir | Out-Null

$test = Join-Path $here 'test_awa_receiver.cpp'
$receiver = Join-Path $componentDir 'awa_receiver.cpp'

$gxx = Get-Command 'g++' -ErrorAction SilentlyContinue
if ($gxx) {
    Write-Host "Building with $($gxx.Source)"
    & $gxx.Source -std=c++17 -O1 -Wall -Wextra -Werror -I $componentDir -o $exe $test $receiver
    if ($LASTEXITCODE -ne 0) { throw 'g++ build failed' }
    & $exe
    exit $LASTEXITCODE
}

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { throw 'Neither g++ nor Visual Studio Build Tools were found.' }

$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsPath) { throw 'No Visual C++ toolchain found.' }

$vcvars = Join-Path $vsPath 'VC\Auxiliary\Build\vcvars64.bat'
if (-not (Test-Path $vcvars)) { throw "vcvars64.bat not found at $vcvars" }

Write-Host "Building with MSVC from $vsPath"
$args = '/nologo /std:c++17 /EHsc /W4 /WX /Fe:"{0}" /Fo:"{1}\\" /I"{2}" "{3}" "{4}"' -f $exe, $buildDir, $componentDir, $test, $receiver
$cmd = 'call "{0}" >nul && cl {1}' -f $vcvars, $args
& $env:ComSpec /c $cmd
if ($LASTEXITCODE -ne 0) { throw 'MSVC build failed' }

& $exe
exit $LASTEXITCODE
