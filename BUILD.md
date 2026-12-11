# Build AIMP Desktop Lyrics

## Requirements

- Windows 10 or later
- Python 3 with `pip` (used only to install portable CMake and Ninja into `work/`)
- PowerShell 5.1 or later
- Internet access for the one-time downloads

The project uses the official AIMP SDK v5.40 C++ headers. The SDK interfaces are architecture-neutral; CMake compiles them for the selected target. The x86 and x64 builds use the matching LLVM-MinGW compiler and Windows import libraries. Visual Studio and Visual Studio Build Tools are not required.

## Automated x86 setup and build

From this directory, run:

```powershell
powershell -ExecutionPolicy Bypass -File .\setup-x86.ps1
```

The script downloads the portable LLVM-MinGW toolchain and AIMP SDK, installs CMake and Ninja under `work/toolchain`, builds the plugin in Release mode, checks the PE machine type, and creates `aimp_desktop_lyric_x86.aimppack`. No files are installed system-wide. The SDK archive is checked against AIMP's published SHA-256 (`5ecf7225f522a4c2de45b7b958d0edb4363b218cacfd141289bd5e675bb50d1`).

To rebuild after setup:

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Architecture x86
```

The installer contains the 32-bit DLL directly under `aimp_desktop_lyric/`, its Windows manifest, both language files, the unlock icon, and the LLVM-MinGW C++ runtime DLLs needed by the plugin. This is AIMP's package convention: the 32-bit DLL is at the plugin folder root and x64 DLLs go in `x64/`. The system DLL imports (Direct2D, DirectWrite, Direct3D 11, Common Controls, and core Win32 APIs) are provided by Windows.

## Build x64

The same toolchain supports the existing x64 target. After running the setup script once:

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Architecture x64
```

This creates `aimp_desktop_lyric_x64.aimppack`, with the DLL under `x64/`. The CMake project also remains usable with an MSVC generator and `-A Win32` or `-A x64`; the architecture directory is selected from the compiler's pointer size.

## SDK/tool locations

The default paths are under `work/`:

- `work/sdk/extract/Sources/Cpp`: AIMP SDK headers
- `work/toolchain/llvm/llvm-mingw-20260616-ucrt-i686`: portable compiler and Windows headers/import libraries
- `work/toolchain/python`: portable CMake and Ninja installed by pip

Use `-SdkRoot`, `-ToolchainRoot`, and `-SdkZip` / `-ToolchainZip` to supply existing copies. `CMakeLists.txt` also accepts `-DAIMP_SDK_DIR=<path-to-Cpp>`.

## Install

In AIMP, open **Options → Plugins → Install**, select `aimp_desktop_lyric_x86.aimppack`, and restart AIMP. You can also double-click the `.aimppack` and confirm the AIMP installer prompt. Install the x86 package only into 32-bit AIMP; x64 AIMP requires the x64 package.

The build script validates the DLL's PE machine field (`0x014C` for x86 and `0x8664` for x64) before creating the archive. The plugin target is built directly. The archive's unrelated window-demo test has an existing wide-path portability issue with LLVM-MinGW and is not included in this plugin build.
