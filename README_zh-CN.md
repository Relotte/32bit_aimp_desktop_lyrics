# AIMP Desktop Lyric

[English](README.md) | 简体中文

![Language](https://img.shields.io/badge/language-C%2B%2B-00599C)
![Version](https://img.shields.io/badge/version-v1.0.1-blue)
![License](https://img.shields.io/badge/license-MIT-green)
![AIMP](https://img.shields.io/badge/AIMP-5%2B-orange)

适用于 [AIMP](https://www.aimp.ru/) 5.x 的桌面歌词悬浮插件。

以半透明、置顶窗口显示同步的卡拉 OK 式歌词，支持逐行配色、渐变、描边，
长句以 ~60fps 平滑滚动。

## 功能特性

- 同步 LRC 歌词：内嵌、本地 `.lrc`、AIMP 歌词服务
- 迟到的本地 `.lrc` 自动重载（5 次重试，间隔 250 ms 至 5 s）
- 长前奏占位（首句歌词出现前显示“歌手 - 歌名”）
- 预置配色方案，以及可备份的自定义调色板
- 在 AIMP 设置中调整字体 / 颜色 / 不透明度 / 渐变
- 置顶、锁定、拖动与 Ctrl+D 开关

## 构建

环境要求：Visual Studio 2019、Windows 10 SDK、CMake、Ninja。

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

## 安装

通过 AIMP 安装打包好的 `.aimppack`：

主菜单 -> 选项... -> 插件 -> 安装，选择 `.aimppack`，然后重启 AIMP。

## 使用

- `Ctrl+D` 切换歌词悬浮窗。
- 右键点击悬浮窗可打开设置、置顶与锁定。
- “Desktop Lyric” 页面位于 AIMP 设置中。

作者：0x114514BB
