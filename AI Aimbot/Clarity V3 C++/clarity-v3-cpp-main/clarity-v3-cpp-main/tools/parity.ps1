<#
.SYNOPSIS
  The C0 gate: regenerate parity fixtures from the pinned oracle and run every test.

.DESCRIPTION
  Fixtures are always regenerated from the oracle submodule, never hand-edited. If the
  submodule has uncommitted changes, this fails first - otherwise a "green" run could be
  proving parity against a locally modified reference (docs/DECISIONS.md D1).

.USAGE
  .\tools\parity.ps1                 # full gate
  .\tools\parity.ps1 -SkipDump       # just build + test (fast loop while editing)
  .\tools\parity.ps1 -Preset vs      # pick the generator preset
#>

[CmdletBinding()]
param(
    [string]$Preset = 'vs',
    [switch]$SkipDump,
    [switch]$KeepGoing
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

function Step($text) { Write-Host "== $text" -ForegroundColor Cyan }
function Ok($text)   { Write-Host "   $text" -ForegroundColor Green }
function Bad($text)  { Write-Host "   $text" -ForegroundColor Red }

$cmake = (Get-Command cmake -ErrorAction SilentlyContinue).Source
if (-not $cmake -or $cmake -like '*devkitPro*') {
    # this machine ships devkitPro's msys2 first on PATH; its cmake has no VS generator
    $real = "$env:ProgramFiles\CMake\bin\cmake.exe"
    if (Test-Path $real) {
        $env:PATH = "$env:ProgramFiles\CMake\bin;$env:PATH"
        $cmake = $real
        Write-Host "   using $real (PATH cmake was unusable)" -ForegroundColor DarkGray
    } else {
        Bad "no usable cmake found (PATH cmake is devkitPro's msys2 build)"
        exit 1
    }
}

# ---------------------------------------------------------------------------
# 1. oracle must be present, pinned, and clean
# ---------------------------------------------------------------------------
Step "oracle state"
$oracle = Join-Path $root 'oracle'
if (-not (Test-Path (Join-Path $oracle 'source'))) {
    & git -C $root submodule update --init --recursive
    if ($LASTEXITCODE -ne 0) { Bad "submodule init failed"; exit 1 }
}

$dirty = & git -C $oracle status --porcelain
if ($dirty) {
    Bad "oracle submodule is dirty - parity would compare against a modified reference:"
    $dirty | ForEach-Object { Bad "  $_" }
    if (-not $KeepGoing) { exit 1 }
}

$commit = (& git -C $oracle rev-parse --short HEAD).Trim()
Ok "oracle @ $commit (clean)"

# ---------------------------------------------------------------------------
# 2. regenerate fixtures from the oracle
# ---------------------------------------------------------------------------
if (-not $SkipDump) {
    Step "regenerating fixtures"
    $changed = & git -C $root status --porcelain -- tests/parity/fixtures
    py -3.10 (Join-Path $PSScriptRoot 'oracle_dump.py')
    if ($LASTEXITCODE -ne 0) { Bad "oracle_dump failed"; exit 1 }

    $after = & git -C $root status --porcelain -- tests/parity/fixtures
    if ($after) {
        $before = ($changed | Sort-Object) -join "`n"
        $now = ($after | Sort-Object) -join "`n"
        if ($before -ne $now) {
            Write-Host "   fixtures changed vs the last commit:" -ForegroundColor Yellow
            $after | ForEach-Object { Write-Host "     $_" -ForegroundColor Yellow }
        } else {
            Ok "fixtures regenerated, byte-identical"
        }
    } else {
        Ok "fixtures regenerated, no diffs"
    }

    Step "verifying protocol vectors"
    py -3.10 (Join-Path $PSScriptRoot 'protocol_vectors.py') --check
    if ($LASTEXITCODE -ne 0) {
        Bad "protocol vectors changed - regenerate and commit, or the spec drifted"
        if (-not $KeepGoing) { exit 1 }
    } else {
        Ok "protocol vectors match the committed copies"
    }
} else {
    Step "fixtures + vectors (skipped regeneration)"
}

# ---------------------------------------------------------------------------
# 3. build
# ---------------------------------------------------------------------------
Step "configure + build ($Preset)"
& $cmake --preset $Preset | Out-Host
if ($LASTEXITCODE -ne 0) { Bad "configure failed"; exit 1 }

& $cmake --build (Join-Path $root "build/$Preset") --config Debug | Out-Host
if ($LASTEXITCODE -ne 0) { Bad "build failed"; exit 1 }
Ok "build clean"

# ---------------------------------------------------------------------------
# 4. tests
# ---------------------------------------------------------------------------
Step "parity + unit tests"
& (Join-Path (Split-Path $cmake -Parent) 'ctest.exe') `
    --test-dir (Join-Path $root "build/$Preset") -C Debug --output-on-failure | Out-Host
$rc = $LASTEXITCODE

if ($rc -eq 0) {
    Ok "GATE PASSED - oracle @ $commit, all fixtures green"
} else {
    Bad "GATE FAILED - see the failing fixture(s) above"
}
exit $rc
