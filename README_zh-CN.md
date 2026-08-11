# AIMP Desktop Lyrics

[English](README.md) | 简体中文 | [Русский](README_ru-RU.md)

![Language](https://img.shields.io/badge/language-C%2B%2B-00599C)
![Version](https://img.shields.io/github/v/release/cirtuslab/aimp_desktop_lyrics?label=version&color=blue)
![License](https://img.shields.io/badge/license-MIT-green)
![AIMP](https://img.shields.io/badge/AIMP-5%2B-orange)

适用于 [AIMP](https://www.aimp.ru/) 5.x 的桌面歌词悬浮插件。

参考网易云音乐桌面歌词开发，以半透明、置顶窗口同步显示卡拉 OK 式歌词，支持逐行配色、渐变、描边等样式，
长句以 ~60fps 平滑滚动。


## 更新日志（v1.0.2）

- CUE 曲目内嵌歌词为空时，回退读取本地 `.lrc`，不再显示空白歌词。
- 本地 `.lrc` 查找顺序：先按音频文件名（如 `Disc 1.lrc`），再按条目名
  （`歌手 - 歌名.lrc`），CUE 曲目按标题命名的 LRC 也能被找到。
- 可用的本地 `.lrc` 歌词文件现在优先于内嵌歌词；在逐字高亮实现前，增强
  LRC 的字词时间标签不会再显示在歌词文本中。
- 长句滚动加入 seek 感知的时钟重锚与暂停/恢复冻结，修复暂停时向后回弹。
- 右键菜单增加本地化播放控制；锁定模式支持点击穿透，并加入适配 DPI、带交互反馈的悬停解锁按钮。
- AIMP 设置新增可选的窗口背景颜色与不透明度；歌词换行可使用短暂交叉淡入淡出，默认开启，可在“窗口 > 显示”中关闭；暂停时冻结，seek 时立即完成，并能正确处理相邻歌词切换时延迟或重复的位置回报。
- 描边改用 DirectWrite 字形几何单次绘制，避免多次平移叠加透明度；渲染器优先使用 Direct2D 1.3，并依次回退到 1.1 和 1.0。Windows 7 缺少平台更新时会显示可永久关闭的安装指引。
- 插件设置按“窗口 / 样式 / 关于”拆分为标签页：显示、背景与窗口行为归入“窗口”，字体与歌词颜色归入“样式”；“关于”页说明右键菜单、默认热键与锁定后的解锁方式，并提供项目链接。
- 为迁移后的 `cirtuslab/aimp_desktop_lyrics` 项目完善 CI/Release 打包及中、英、俄文档。

完整历史见 [CHANGELOG.md](CHANGELOG.md)。

## 功能特性

- 同步 LRC 歌词：内嵌、本地 `.lrc`、AIMP 歌词服务
  （本地 `.lrc` 文件优先级高于内嵌歌词）
- 支持双语歌词，自动识别 `GBK`、`UTF-8` 和 `Shift-JIS` 编码
- 无歌词时显示“歌手 - 歌名”
- 预置配色方案及自定义调色板
- 在 AIMP 设置中调整字体 / 颜色 / 不透明度 / 渐变 / 窗口背景
- 可选的歌词换行平滑交叉淡入淡出，播放暂停时动画同步冻结
- 置顶、锁定、拖动与快捷键（`Ctrl+D` 切换显示）

## 安装

双击 `.aimppack` 即可完成安装。

也可通过 AIMP 安装打包好的 `.aimppack`：主菜单 -> 选项... -> 插件 -> 安装，选择 `.aimppack`，重启 AIMP 生效。

## 使用

- `Ctrl+D` 切换显示/隐藏桌面歌词。
- 右键点击桌面歌词可打开菜单，进行设置、置顶与锁定。

## 其他

作者：0x114514BB

由 DeepSeek V4 Flash 与 Codex 协助开发。

构建说明见 [BUILD.md](BUILD.md)。
