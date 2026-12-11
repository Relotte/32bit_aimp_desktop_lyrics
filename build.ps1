param(
    [string]$RepoRoot = $PSScriptRoot,
    [ValidateSet('x86', 'x64')][string]$Architecture = 'x64',
    [string]$SdkRoot = (Join-Path $PSScriptRoot 'work\sdk\extract'),
    [string]$ToolchainRoot = '',
    [string]$AimppackName = '',
    [switch]$SkipTests
)

$ErrorActionPreference = 'Stop'
$RepoRoot = (Resolve-Path -LiteralPath $RepoRoot).Path
$SdkCpp = if (Test-Path (Join-Path $SdkRoot 'Cpp\apiPlugin.h')) {
    Join-Path $SdkRoot 'Cpp'
} elseif (Test-Path (Join-Path $SdkRoot 'Sources\Cpp\apiPlugin.h')) {
    Join-Path $SdkRoot 'Sources\Cpp'
} else { '' }
if (-not $SdkCpp) {
    $siblingSdk = Join-Path (Split-Path -Parent $RepoRoot) 'Sources'
    if (Test-Path (Join-Path $siblingSdk 'Cpp\apiPlugin.h')) {
        $SdkRoot = $siblingSdk
        $SdkCpp = Join-Path $SdkRoot 'Cpp'
    }
}
if (-not $SdkCpp) { throw "AIMP SDK C++ headers not found under '$SdkRoot'. Run setup-x86.ps1 or pass -SdkRoot." }

$cmake = (Get-Command cmake -ErrorAction SilentlyContinue).Source
$ninja = (Get-Command ninja -ErrorAction SilentlyContinue).Source
if (-not $cmake -or -not $ninja) {
    $localBin = Join-Path $RepoRoot 'work\toolchain\python\cmake\data\bin'
    $localNinja = Join-Path $RepoRoot 'work\toolchain\python\bin\ninja.exe'
    if (-not $cmake -and (Test-Path (Join-Path $localBin 'cmake.exe'))) { $cmake = Join-Path $localBin 'cmake.exe' }
    if (-not $ninja -and (Test-Path $localNinja)) { $ninja = $localNinja }
}
if (-not $cmake -or -not $ninja) { throw 'CMake and Ninja are required. Run setup-x86.ps1 or install them and add them to PATH.' }

$buildDir = Join-Path $RepoRoot "build-$Architecture"
$configure = @('-S', $RepoRoot, '-B', $buildDir, ('-DAIMP_SDK_DIR={0}' -f $SdkCpp), '-DCMAKE_BUILD_TYPE=Release')
if (-not $ToolchainRoot) { $ToolchainRoot = Join-Path $RepoRoot 'work\toolchain\llvm\llvm-mingw-20260616-ucrt-i686' }
$target = if ($Architecture -eq 'x86') { 'i686' } else { 'x86_64' }
$compiler = Join-Path $ToolchainRoot "bin\$target-w64-mingw32-clang++.exe"
if (Test-Path $compiler) {
    $env:PYTHONPATH = Join-Path $RepoRoot 'work\toolchain\python'
    $configure += @('-G', 'Ninja', '-DCMAKE_SYSTEM_NAME=Windows', ('-DCMAKE_MAKE_PROGRAM={0}' -f $ninja), ('-DCMAKE_CXX_COMPILER={0}' -f $compiler))
} else {
    throw "$Architecture LLVM-MinGW compiler not found: $compiler. Run setup-x86.ps1 for the portable toolchain or install Visual Studio 2022 C++ tools."
}
Write-Host "Configuring Release $Architecture ..."
& $cmake @configure
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed ($LASTEXITCODE)" }
Write-Host 'Building plugin and test targets ...'
& $cmake --build $buildDir --config Release --target aimp_desktop_lyric --parallel
if ($LASTEXITCODE -ne 0) { throw "Release build failed ($LASTEXITCODE)" }

$exe = Get-ChildItem -LiteralPath $buildDir -Recurse -Filter test_parse_lrc.exe | Select-Object -First 1
if (-not $SkipTests -and $exe) {
    & $exe.FullName (Join-Path $RepoRoot 'test')
    if ($LASTEXITCODE -ne 0) { throw "test_parse_lrc failed ($LASTEXITCODE)" }
}
$dll = Get-ChildItem -LiteralPath $buildDir -Recurse -Filter aimp_desktop_lyric.dll | Select-Object -First 1
if (-not $dll) { throw "Build output aimp_desktop_lyric.dll not found under $buildDir" }

# Verify the PE machine field instead of trusting the folder/build label.
$stream = [IO.File]::OpenRead($dll.FullName)
try {
    $reader = [IO.BinaryReader]::new($stream)
    $stream.Position = 0x3C; $peOffset = $reader.ReadInt32()
    $stream.Position = $peOffset
    if ($reader.ReadUInt32() -ne 0x00004550) { throw 'Output is not a valid PE image.' }
    $machine = $reader.ReadUInt16()
} finally { $stream.Dispose() }
$expectedMachine = if ($Architecture -eq 'x86') { 0x014c } else { 0x8664 }
if ($machine -ne $expectedMachine) { throw ('Architecture mismatch: expected {0}, got PE machine 0x{1:X4}' -f $Architecture, $machine) }

if (-not $AimppackName) { $AimppackName = "aimp_desktop_lyric_$Architecture.aimppack" }
$packageRoot = Join-Path $RepoRoot "work\package-$Architecture"
if (Test-Path $packageRoot) { Remove-Item -LiteralPath $packageRoot -Recurse -Force }
$pluginDir = Join-Path $packageRoot 'aimp_desktop_lyric'
$archDir = if ($Architecture -eq 'x86') { $pluginDir } else { Join-Path $pluginDir 'x64' }
New-Item -ItemType Directory -Path (Join-Path $pluginDir 'Langs'), (Join-Path $pluginDir 'assets'), $archDir -Force | Out-Null
Copy-Item (Join-Path $RepoRoot 'packaging\ReadMe.txt') $pluginDir
Copy-Item (Join-Path $RepoRoot 'Langs\english.lng'), (Join-Path $RepoRoot 'Langs\simplified_chinese.lng') (Join-Path $pluginDir 'Langs')
Copy-Item (Join-Path $RepoRoot 'assets\unlock.ico') (Join-Path $pluginDir 'assets')
Copy-Item $dll.FullName (Join-Path $archDir 'aimp_desktop_lyric.dll')
Copy-Item (Join-Path $RepoRoot 'packaging\manifest.xml') (Join-Path $archDir 'aimp_desktop_lyric.dll.manifest')
# LLVM-MinGW's libc++ runtime is dynamically linked; ship its two runtime DLLs
# beside the plugin so AIMP can load it on machines without this toolchain.
foreach ($runtime in @('libc++.dll', 'libunwind.dll')) {
    $runtimePath = Join-Path $ToolchainRoot "bin\$runtime"
    if (Test-Path $runtimePath) { Copy-Item $runtimePath $archDir }
}

$outPack = Join-Path $RepoRoot $AimppackName
if (Test-Path $outPack) { Remove-Item -LiteralPath $outPack -Force }
Compress-Archive -Path (Join-Path $packageRoot '*') -DestinationPath $outPack -CompressionLevel Optimal
Write-Host "Verified PE machine: 0x$('{0:X4}' -f $machine); package: $outPack"
