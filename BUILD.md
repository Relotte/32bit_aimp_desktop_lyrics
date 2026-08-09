# 构建 / Build

[中文](#本地构建) | [English](#local-build) | [Русский](#сборка)

## 本地构建

环境要求：以下组合经测试通过（更高版本未实测，一般也可直接使用）：

- Visual Studio 2019 16.11.23
- Windows 10 SDK 10.0.19041
- CMake 3.28.1
- Ninja 1.11.1
- AIMP SDK v5.40（[下载](https://aimp.ru/?do=download&os=desktop&cat=sdk)）

AIMP SDK 的 C++ 头文件默认预期位于本仓库的 `../Sources/Cpp`
（即与 AIMP SDK 目录相邻）；如需指定其他位置，可传入
`-DAIMP_SDK_DIR=...`。

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

产物：`build/aimp_desktop_lyric.dll`（插件）与
`build/test_lyrics_window.exe`（独立测试程序）。

分发时请将插件打包为 `.aimppack`（一个 zip：内含 `aimp_desktop_lyric`
文件夹，其中 64 位 DLL 位于 `x64/` 下，另含 `Langs/`）。

---

## Local Build

Requirements: the following combination has been tested (newer versions
are not verified, but generally work as well):

- Visual Studio 2019 16.11.23
- Windows 10 SDK 10.0.19041
- CMake 3.28.1
- Ninja 1.11.1
- AIMP SDK v5.40 ([Download](https://aimp.ru/?do=download&os=desktop&cat=sdk))

The AIMP SDK C++ headers are expected at `../Sources/Cpp` relative to this
repository (i.e. the repository sits next to the AIMP SDK directory). Use
`-DAIMP_SDK_DIR=...` to point at a different location.

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Outputs: `build/aimp_desktop_lyric.dll` (plugin) and
`build/test_lyrics_window.exe` (standalone test).

To distribute, package the plugin as an `.aimppack` (a zip containing the
`aimp_desktop_lyric` folder with the 64-bit DLL under `x64/` and `Langs/`).

---

## Сборка

Требования: проверена следующая комбинация (более новые версии не
проверялись, но обычно тоже подходят):

- Windows 11
- Visual Studio 2019 (16.11.23)
- Windows 10 SDK (10.0.19041)
- CMake (3.28.1)
- Ninja (1.11.1)
- AIMP SDK v5.40 ([Скачать](https://aimp.ru/?do=download&os=desktop&cat=sdk))

Заголовочные файлы C++ из AIMP SDK ожидаются в `../Sources/Cpp`
относительно этого репозитория (т.е. репозиторий расположен рядом с
каталогом AIMP SDK). Чтобы указать другое расположение, передайте
`-DAIMP_SDK_DIR=...`.

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Результат: `build/aimp_desktop_lyric.dll` (плагин) и
`build/test_lyrics_window.exe` (автономный тест).

Для распространения упакуйте плагин в `.aimppack` (zip, содержащий папку
`aimp_desktop_lyric` с 64-битной DLL в `x64/` и папкой `Langs/`).