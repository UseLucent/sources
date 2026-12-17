<#
.SYNOPSIS
  Enter the MSVC x64 environment so `cmake`, `ninja`, `cl` and `ctest` work from any shell.

.USAGE
  . .\tools\dev-shell.ps1          # dot-source it, then build normally
  cmake --preset default
  cmake --build build/default

  Dot-sourcing is required: the environment changes must persist in your shell.
#>

$ErrorActionPreference = 'Stop'

# --- PATH hygiene -----------------------------------------------------------
# This machine has devkitPro's msys2 first on PATH, whose cmake has no Visual Studio
# generator and whose cmd/ninja differ. Put the real tools first.
$pathFixes = @("$env:ProgramFiles\CMake\bin", "$env:SystemRoot\System32")
foreach ($p in $pathFixes) {
    if ((Test-Path $p) -and ($env:PATH -notlike "$p;*")) {
        $env:PATH = "$p;$env:PATH"
    }
}
Write-Host ("cmake : " + (Get-Command cmake).Source) -ForegroundColor DarkGray

function Get-VsWhere {
    $candidates = @(
        "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe",
        "${env:ProgramFiles}\Microsoft Visual Studio\Installer\vswhere.exe"
    )
    foreach ($c in $candidates) { if (Test-Path $c) { return $c } }
    return $null
}

$vswhere = Get-VsWhere
if (-not $vswhere) { throw "vswhere.exe not found - is Visual Studio installed?" }

# newest VS with the C++ toolset, x64
$vsPath = & $vswhere -latest -products * `
    -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
    -property installationPath

if (-not $vsPath) { throw "No Visual Studio with the C++ toolset found." }

$devCmd = Join-Path $vsPath "Common7\Tools\VsDevCmd.bat"
if (-not (Test-Path $devCmd)) { throw "VsDevCmd.bat not found at $devCmd" }

Write-Host "MSVC env from: $vsPath" -ForegroundColor DarkGray

# capture the environment VsDevCmd sets, then apply it to this session
$lines = cmd /c "`"$devCmd`" -arch=x64 -host_arch=x64 -no_logo && set"
foreach ($line in $lines) {
    if ($line -match '^([^=]+)=(.*)$') {
        $name = $matches[1]
        if ($name -notmatch '^(PROMPT|_)') {
            Set-Item -Path "env:$name" -Value $matches[2] -ErrorAction SilentlyContinue
        }
    }
}

Write-Host ("cl    : " + (Get-Command cl -ErrorAction SilentlyContinue).Source) -ForegroundColor DarkGray
Write-Host ("ninja : " + (Get-Command ninja -ErrorAction SilentlyContinue).Source) -ForegroundColor DarkGray
Write-Host "dev shell ready." -ForegroundColor Green
