param(
    [string]$RepoRoot = $PSScriptRoot,
    [string]$SdkZip = '',
    [string]$ToolchainZip = '',
    [string]$Architecture = 'x86',
    [string]$AimppackName = ''
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$work = Join-Path $RepoRoot 'work\toolchain'
$sdkWork = Join-Path $RepoRoot 'work\sdk'
New-Item -ItemType Directory -Force $work, $sdkWork | Out-Null

# Portable toolchain: Clang/LLD, MinGW-w64 headers and Windows import libraries.
if (-not $ToolchainZip) { $ToolchainZip = Join-Path $work 'llvm-mingw.zip' }
$toolchainDir = Join-Path $work 'llvm\llvm-mingw-20260616-ucrt-i686'
if (-not (Test-Path (Join-Path $toolchainDir 'bin\i686-w64-mingw32-clang++.exe'))) {
    if (-not (Test-Path $ToolchainZip)) {
        Invoke-WebRequest 'https://github.com/mstorsjo/llvm-mingw/releases/download/20260616/llvm-mingw-20260616-ucrt-i686.zip' -OutFile $ToolchainZip
    }
    Expand-Archive -LiteralPath $ToolchainZip -DestinationPath (Join-Path $work 'llvm') -Force
}

# Official AIMP SDK headers. v5.40 is architecture-neutral C++ interface headers.
if (-not $SdkZip) { $SdkZip = Join-Path $sdkWork 'aimp_sdk.zip' }
$sdkRoot = Join-Path $sdkWork 'extract'
if (-not (Test-Path (Join-Path $sdkRoot 'Sources\Cpp\apiPlugin.h'))) {
    if (-not (Test-Path $SdkZip)) {
        Invoke-WebRequest 'https://aimp.ru/?do=download.file&id=15' -OutFile $SdkZip
    }
    Expand-Archive -LiteralPath $SdkZip -DestinationPath $sdkRoot -Force
}
$sdkHash = (Get-FileHash -LiteralPath $SdkZip -Algorithm SHA256).Hash.ToLowerInvariant()
if ($sdkHash -ne '5ecf7225f522a4c2de45b7b958d0edb4363b218cacfd141289bd5e675bb50d1') {
    throw "Unexpected AIMP SDK archive SHA-256: $sdkHash"
}

# Install self-contained CMake and Ninja wheels into this project's work area.
$pyTarget = Join-Path $work 'python'
if (-not (Test-Path (Join-Path $pyTarget 'cmake\data\bin\cmake.exe')) -or
    -not (Test-Path (Join-Path $pyTarget 'bin\ninja.exe'))) {
    $python = Get-Command python -ErrorAction SilentlyContinue
    if (-not $python) { throw 'Python 3 is required for the one-time CMake/Ninja setup. Install Python, then rerun this script.' }
    & $python.Source -m pip install --disable-pip-version-check --target $pyTarget cmake==4.5.1 ninja==1.13.2
    if ($LASTEXITCODE -ne 0) { throw "CMake/Ninja setup failed ($LASTEXITCODE)" }
}

& (Join-Path $RepoRoot 'build.ps1') -RepoRoot $RepoRoot -Architecture $Architecture -SdkRoot $sdkRoot -ToolchainRoot $toolchainDir -AimppackName $AimppackName
if ($LASTEXITCODE -ne 0) { throw "Build/package failed ($LASTEXITCODE)" }
