param(
    [string]$CommitMessage = "",
    [switch]$SkipBuild,
    [switch]$SkipTests,
    [switch]$Push
)

$ErrorActionPreference = "Stop"
$Root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$BuildDir = Join-Path $Root "build"
$DistDir = Join-Path $Root "dist"
$VersionHeader = Join-Path $Root "src\core\Version.h"

$verContent = Get-Content $VersionHeader -Raw
if ($verContent -match '"v?(\d+\.\d+\.\d+)"') {
    $Version = $Matches[1]
} elseif ($verContent -match 'MAJOR\s*=?\s*(\d+)' -and $verContent -match 'MINOR\s*=?\s*(\d+)' -and $verContent -match 'PATCH\s*=?\s*(\d+)') {
    $verContent -match 'MAJOR\s*=?\s*(\d+)' | Out-Null; $maj = $Matches[1]
    $verContent -match 'MINOR\s*=?\s*(\d+)' | Out-Null; $min = $Matches[1]
    $verContent -match 'PATCH\s*=?\s*(\d+)' | Out-Null; $pat = $Matches[1]
    $Version = "$maj.$min.$pat"
} else {
    throw "Could not parse version string from $VersionHeader"
}

$Tag = "v$Version"
Write-Host "=== Preparing Windows Release $Tag ===" -ForegroundColor Cyan

if (-not $SkipBuild) {
    Push-Location $Root
    & (Join-Path $PSScriptRoot "build.bat")
    $buildCode = $LASTEXITCODE
    Pop-Location
    if ($buildCode -ne 0) { throw "Build failed with exit code $buildCode" }
}

if (-not $SkipTests) {
    & (Join-Path $PSScriptRoot "test_smoke.ps1") -BuildDir $BuildDir
}

$Stage = Join-Path $DistDir "stage_$Tag"
$ZipPath = Join-Path $DistDir "SW-MP-$Tag-win-x86.zip"

if (Test-Path $Stage) { Remove-Item -Recurse -Force $Stage }
if (Test-Path $ZipPath) { Remove-Item -Force $ZipPath }
New-Item -ItemType Directory -Force -Path $Stage | Out-Null

foreach ($bin in @("sw_mp_launcher.exe", "sw_mp.dll", "WebView2Loader.dll")) {
    $src = Join-Path $BuildDir $bin
    if (Test-Path $src) { Copy-Item $src $Stage -Force }
}
foreach ($doc in @("README.md", "LICENSE")) {
    $src = Join-Path $Root $doc
    if (Test-Path $src) { Copy-Item $src $Stage -Force }
}
foreach ($d in @("ui", "lang", "assets", "mod_data")) {
    $srcSub = Join-Path $BuildDir $d
    if (Test-Path $srcSub) { Copy-Item -Recurse -Force $srcSub (Join-Path $Stage $d) }
}

Compress-Archive -Path "$Stage\*" -DestinationPath $ZipPath -CompressionLevel Optimal
Remove-Item -Recurse -Force $Stage

$zi = Get-Item $ZipPath
Write-Host ("Created ZIP: {0} ({1:N2} MB)" -f $zi.FullName, ($zi.Length / 1MB)) -ForegroundColor Green

if ($Push) {
    if ([string]::IsNullOrWhiteSpace($CommitMessage)) { $CommitMessage = "Release $Tag" }
    git -C $Root status --short
    git -C $Root add -A
    git -C $Root commit -m "$CommitMessage ($Tag)"
    git -C $Root tag -a $Tag -m "SW-MP $Tag"
    git -C $Root push origin main $Tag
    Write-Host "Pushed commit and tag $Tag to origin!" -ForegroundColor Green
}