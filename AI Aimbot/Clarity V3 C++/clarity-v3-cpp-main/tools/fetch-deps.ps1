<#
.SYNOPSIS
  Fetch and pin the tier-1 dependencies that are NOT managed by vcpkg
  (docs/DECISIONS.md D7): vcpkg itself, Qt6, and the GPU inference runtime.

.DESCRIPTION
  Everything lands under third_party/ (gitignored) and is recorded in
  third_party/PINS.json so a rebuild months later gets the same bytes.

  This script is the ONLY writer of third_party/. If a version needs to change,
  change it here so the pin is updated with it.

.USAGE
  .\tools\fetch-deps.ps1            # all
  .\tools\fetch-deps.ps1 -Only qt   # one component
#>

[CmdletBinding()]
param(
    [ValidateSet('all', 'vcpkg', 'qt', 'ort')]
    [string]$Only = 'all',
    [switch]$Force
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$third = Join-Path $root 'third_party'
$pinsFile = Join-Path $third 'PINS.json'
New-Item -ItemType Directory -Force -Path $third | Out-Null

# --- pins ------------------------------------------------------------------
# ort version MUST match the oracle's onnxruntime-directml (see PARITY: inference parity
# is only meaningful against the same runtime build). Oracle currently: 1.23.0.
# DirectML has no GitHub release zip any more - it ships as a NuGet package.
$PINS = @{
    vcpkg = @{ repo = 'https://github.com/microsoft/vcpkg'; commit = 'PIN_AT_FIRST_RUN' }
    qt    = @{ version = '6.8.3'; arch = 'win64_msvc2022_64'; archives = 'qtbase', 'qtsvg' }
    ort   = @{ version = '1.23.0'; package = 'Microsoft.ML.OnnxRuntime.DirectML'; directml = '1.15.4' }
}

if (Test-Path $pinsFile) {
    $saved = Get-Content $pinsFile -Raw | ConvertFrom-Json
    Write-Host "loaded pins from third_party/PINS.json" -ForegroundColor DarkGray
}

function Save-Pins {
    param([hashtable]$Extra)
    $obj = @{}
    if (Test-Path $pinsFile) {
        (Get-Content $pinsFile -Raw | ConvertFrom-Json).PSObject.Properties |
            ForEach-Object { $obj[$_.Name] = $_.Value }
    }
    foreach ($k in $Extra.Keys) { $obj[$k] = $Extra[$k] }
    $obj | ConvertTo-Json -Depth 6 | Set-Content $pinsFile -Encoding utf8
}

# --- vcpkg -----------------------------------------------------------------
function Get-Vcpkg {
    $dir = Join-Path $third 'vcpkg'
    if ($Force -and (Test-Path $dir)) { Remove-Item -Recurse -Force $dir }
    if (-not (Test-Path $dir)) {
        Write-Host "[vcpkg] cloning..." -ForegroundColor Cyan
        git clone --depth 1 $PINS.vcpkg.repo $dir
    }
    $boot = Join-Path $dir 'bootstrap-vcpkg.bat'
    if (-not (Test-Path $dir 'vcpkg.exe')) {
        Write-Host "[vcpkg] bootstrapping..." -ForegroundColor Cyan
        & $boot -disableMetrics | Write-Host
    }
    $commit = (git -C $dir rev-parse HEAD)
    Write-Host "[vcpkg] ready @ $commit" -ForegroundColor Green
    Save-Pins @{ vcpkg = @{ repo = $PINS.vcpkg.repo; commit = $commit } }
}

# --- Qt6 -------------------------------------------------------------------
function Get-Qt {
    $dir = Join-Path $third 'Qt'
    if ($Force -and (Test-Path $dir)) { Remove-Item -Recurse -Force $dir }
    if (Test-Path (Join-Path $dir $PINS.qt.version)) {
        Write-Host "[qt] already present @ $($PINS.qt.version)" -ForegroundColor Green
        return
    }
    Write-Host "[qt] installing Qt $($PINS.qt.version) ($($PINS.qt.arch)) via aqtinstall..." -ForegroundColor Cyan
    py -3.10 -m pip install --quiet --upgrade aqtinstall
    # --archives keeps it to what the menu + overlay actually need: qtbase (Core/Gui/
    # Widgets) and qtsvg (icon rendering). No quick3d, no webengine, no examples.
    py -3.10 -m aqt install-qt windows desktop $PINS.qt.version $PINS.qt.arch `
        -O $dir --archives @($PINS.qt.archives)
    if ($LASTEXITCODE -ne 0) { throw "aqtinstall failed" }
    Write-Host "[qt] ready" -ForegroundColor Green
    Save-Pins @{ qt = @{ version = $PINS.qt.version; arch = $PINS.qt.arch } }
}

# --- onnxruntime + DirectML ------------------------------------------------
function Get-Ort {
    $dir = Join-Path $third 'onnxruntime'
    if ($Force -and (Test-Path $dir)) { Remove-Item -Recurse -Force $dir }
    if (Test-Path $dir) { Write-Host "[ort] already present" -ForegroundColor Green; return }

    # vcpkg's onnxruntime has no DirectML provider, and DirectML stopped shipping a
    # release zip after ~1.21 - it is a NuGet package now. A .nupkg is a zip.
    $ver = $PINS.ort.version
    $pkg = $PINS.ort.package
    $lower = $pkg.ToLowerInvariant()
    $url = "https://api.nuget.org/v3-flatcontainer/$lower/$ver/$lower.$ver.nupkg"
    $nupkg = Join-Path $third "ort-$ver.nupkg"

    Write-Host "[ort] downloading $pkg $ver ..." -ForegroundColor Cyan
    Invoke-WebRequest -Uri $url -OutFile $nupkg
    $sha = (Get-FileHash $nupkg -Algorithm SHA256).Hash
    Write-Host "[ort] sha256 $sha" -ForegroundColor DarkGray
    if (Test-Path $dir) { Remove-Item -Recurse -Force $dir }
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    # Expand-Archive on PS5.1 only accepts .zip, and a .nupkg keeps its extension
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [System.IO.Compression.ZipFile]::ExtractToDirectory($nupkg, $dir)
    Remove-Item $nupkg

    # flatten to include/ + lib/ + bin/ so CMake has one obvious place to look
    $native = Join-Path $dir 'runtimes/win-x64/native'
    $include = Get-ChildItem $dir -Recurse -Filter 'onnxruntime_cxx_api.h' |
        Select-Object -First 1 -ExpandProperty DirectoryName
    if (-not $native -or -not (Test-Path $native)) { throw "unexpected nupkg layout (no $native)" }
    Move-Item $native (Join-Path $dir 'bin') -Force
    if ($include) { Copy-Item $include (Join-Path $dir 'include') -Recurse -Force }

    $dll = Get-ChildItem (Join-Path $dir 'bin') -Filter '*.dll' | Select-Object -ExpandProperty Name
    Write-Host "[ort] binaries: $($dll -join ', ')" -ForegroundColor DarkGray

    # onnxruntime.dll needs DirectML.dll at runtime; it is a separate Microsoft package.
    # Pin it to the version the oracle's python wheel bundles (currently 1.15.4) so the
    # provider behaves identically on both sides.
    $dmlVer = $PINS.ort.directml
    $dmlLower = 'microsoft.ai.directml'
    $dmlUrl = "https://api.nuget.org/v3-flatcontainer/$dmlLower/$dmlVer/$dmlLower.$dmlVer.nupkg"
    $dmlPkg = Join-Path $third "directml-$dmlVer.nupkg"
    Write-Host "[ort] downloading Microsoft.AI.DirectML $dmlVer ..." -ForegroundColor Cyan
    Invoke-WebRequest -Uri $dmlUrl -OutFile $dmlPkg
    $dmlSha = (Get-FileHash $dmlPkg -Algorithm SHA256).Hash
    $tmp = Join-Path $third '_directml_tmp'
    if (Test-Path $tmp) { Remove-Item -Recurse -Force $tmp }
    [System.IO.Compression.ZipFile]::ExtractToDirectory($dmlPkg, $tmp)
    $dmlDll = Get-ChildItem $tmp -Recurse -Filter 'DirectML.dll' |
        Where-Object { $_.FullName -match 'x64' } | Select-Object -First 1
    if (-not $dmlDll) { throw "DirectML.dll not found in the package" }
    Copy-Item $dmlDll.FullName (Join-Path $dir 'bin') -Force

    # dml_provider_factory.h includes DirectML.h; MinGW resolves it through the include
    # path, MSVC happens to find it elsewhere. Ship the headers with the runtime.
    $dmlHeaders = Get-ChildItem $tmp -Recurse -Filter '*.h' |
        Where-Object { $_.Name -match '^DirectML|^DirectX' }
    foreach ($hdr in $dmlHeaders) {
        Copy-Item $hdr.FullName (Join-Path $dir 'include') -Force
    }
    Remove-Item -Recurse -Force $tmp, $dmlPkg
    Write-Host "[ort] DirectML.dll $dmlVer ($(($dmlDll.VersionInfo.FileVersion)))" -ForegroundColor DarkGray

    Save-Pins @{ ort = @{ version = $ver; package = $pkg; url = $url; sha256 = $sha;
                          directml = $dmlVer; directml_sha256 = $dmlSha } }
    Write-Host "[ort] ready" -ForegroundColor Green
}

switch ($Only) {
    'vcpkg' { Get-Vcpkg }
    'qt'    { Get-Qt }
    'ort'   { Get-Ort }
    'all'   { Get-Vcpkg; Get-Qt; Get-Ort }
}

Write-Host "`nfetch-deps done. Next: . .\tools\dev-shell.ps1  then  cmake --preset default" -ForegroundColor Green
