param(
    [string]$RepoRoot = $PSScriptRoot,
    [string]$SdkUrl = 'https://aimp.ru/?do=download.file&id=15',
    [string]$SdkZip = $null,
    [string]$AimppackName = 'aimp_desktop_lyric.aimppack',
    [switch]$SkipSdk
)

$ErrorActionPreference = 'Stop'

if (-not $SdkZip) {
    $SdkZip = Join-Path $env:TEMP 'aimp_sdk.zip'
}
$workRoot = Split-Path -Parent $RepoRoot
$sdkRoot = Join-Path $workRoot 'Sources'

if (-not $SkipSdk) {
    Write-Host "Downloading AIMP SDK from $SdkUrl ..."
    $ProgressPreference = 'SilentlyContinue'
    Invoke-WebRequest -Uri $SdkUrl -OutFile $SdkZip -UseBasicParsing

    Write-Host 'Extracting AIMP SDK ...'
    if (Test-Path $sdkRoot) {
        Remove-Item -LiteralPath $sdkRoot -Recurse -Force
    }
    Expand-Archive -LiteralPath $SdkZip -DestinationPath $sdkRoot -Force

    # The archive contains Sources/Cpp, Sources/Delphi etc.; un-nest if needed.
    if (-not (Test-Path (Join-Path $sdkRoot 'Cpp')) -and (Test-Path (Join-Path $sdkRoot 'Sources'))) {
        $nested = Join-Path $sdkRoot 'Sources'
        Get-ChildItem -LiteralPath $nested | Move-Item -Destination $sdkRoot -Force
        Remove-Item -LiteralPath $nested -Recurse -Force
    }
}

if (-not (Test-Path (Join-Path $sdkRoot 'Cpp'))) {
    throw "AIMP SDK C++ headers not found under '$sdkRoot'. Use -SdkZip or -SkipSdk to point at an existing SDK."
}

$buildDir = Join-Path $RepoRoot 'build'
Write-Host 'Configuring CMake ...'
cmake -S $RepoRoot -B $buildDir -A x64
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed ($LASTEXITCODE)" }

Write-Host 'Building (Release) ...'
cmake --build $buildDir --config Release
if ($LASTEXITCODE -ne 0) { throw "Release build failed ($LASTEXITCODE)" }

Write-Host 'Running unit tests ...'
$testExe = Join-Path $buildDir 'Release\test_parse_lrc.exe'
if (Test-Path $testExe) {
    & $testExe (Join-Path $RepoRoot 'test')
    if ($LASTEXITCODE -ne 0) { throw "test_parse_lrc failed ($LASTEXITCODE)" }
}
$chardetExe = Join-Path $buildDir 'Release\test_simple_chardet.exe'
if (Test-Path $chardetExe) {
    & $chardetExe (Join-Path $RepoRoot 'test')
    if ($LASTEXITCODE -ne 0) { throw "test_simple_chardet failed ($LASTEXITCODE)" }
}

$dll = Join-Path $buildDir 'Release\aimp_desktop_lyric.dll'
if (-not (Test-Path $dll)) { throw "Build output not found: $dll" }

$packRoot = Join-Path $env:TEMP 'aimp_desktop_lyric_pack'
if (Test-Path $packRoot) {
    Remove-Item -LiteralPath $packRoot -Recurse -Force
}
$pkg = Join-Path $packRoot 'aimp_desktop_lyric'
New-Item -ItemType Directory -Path (Join-Path $pkg 'Langs') -Force | Out-Null
New-Item -ItemType Directory -Path (Join-Path $pkg 'x64') -Force | Out-Null
New-Item -ItemType Directory -Path (Join-Path $pkg 'assets') -Force | Out-Null
Copy-Item -LiteralPath (Join-Path $RepoRoot 'assets\unlock.ico') -Destination (Join-Path $pkg 'assets\unlock.ico')

Copy-Item -LiteralPath (Join-Path $RepoRoot 'packaging\ReadMe.txt') -Destination $pkg
Copy-Item -LiteralPath (Join-Path $RepoRoot 'Langs\english.lng') -Destination (Join-Path $pkg 'Langs')
Copy-Item -LiteralPath (Join-Path $RepoRoot 'Langs\simplified_chinese.lng') -Destination (Join-Path $pkg 'Langs')
Copy-Item -LiteralPath $dll -Destination (Join-Path $pkg 'x64\aimp_desktop_lyric.dll')
Copy-Item -LiteralPath (Join-Path $RepoRoot 'packaging\manifest.xml') -Destination (Join-Path $pkg 'x64\aimp_desktop_lyric.dll.manifest')

$outPack = Join-Path $RepoRoot $AimppackName
if (Test-Path $outPack) {
    Remove-Item -LiteralPath $outPack -Force
}
$tmpZip = Join-Path $env:TEMP 'aimp_desktop_lyric.zip'
if (Test-Path $tmpZip) {
    Remove-Item -LiteralPath $tmpZip -Force
}
Compress-Archive -Path (Join-Path $packRoot '*') -DestinationPath $tmpZip -CompressionLevel Optimal
Move-Item -LiteralPath $tmpZip -Destination $outPack -Force
Write-Host "Packaged: $outPack"
