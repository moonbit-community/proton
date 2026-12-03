# 运行环境要求

本书面向 Proton 0.8.0。
从 0.7.0 升级的方法见 [Release Notes](../release-notes/releases.md)。
当前源码的异步运行时要求见 [0.9.0 迁移说明](../release-notes/releases.md#090)。

Proton 0.8.0 支持以下宿主构建环境。原生构建与打包面向当前操作系统，Proton CLI 不提供跨操作系统交叉编译流程。

| 平台 | 架构 | 构建要求 |
| --- | --- | --- |
| macOS | Apple Silicon | Xcode Command Line Tools、`clang` |
| Windows | x64 | Visual Studio C++ Build Tools、MSVC、Windows SDK；开发者终端 |
| Linux | x64 | C/C++ 构建工具、pkg-config、X11/RandR 和 GTK 开发库；执行时需要图形环境 |

Ubuntu 24.04 的依赖包括 `build-essential`、`pkg-config`、`libglib2.0-dev`、`libx11-dev`、`libxrandr-dev`、`libgtk-3-dev`、`libwebkit2gtk-4.1-dev`、`libnotify-dev`、`libnss3`、`libgbm1` 和 `libasound2t64`。不同发行版的包名及运行兼容性可能不同。

Linux shell 操作还依赖桌面服务：`open` 和 `trash_item` 使用 `gio` 可执行文件；`reveal_item` 使用 `dbus-send`，并要求文件管理器在会话总线上实现 `org.freedesktop.FileManager1`。电源事件监听使用 GIO 和系统总线。不监听电源事件的应用在运行时可以不安装 GIO，详见[监听可用性](application-api.md#扩展与能力)。

NSIS 仅用于 NSIS 格式产物。签名身份和公证凭据属于分发要求，不是本地开发的前置条件。

## 工具命令

| 工具 | 职责 | 安装或检查 |
| --- | --- | --- |
| MoonBit | 编译器、包管理器和运行工具 | [官方安装](https://www.moonbitlang.com/download/)；`moon version` |
| Proton CLI | 项目开发与打包 | `moon install moonbit-community/proton_cli@0.8.0`；`proton_cli --version` |
| Warren | isomorphic 前端开发服务器与构建 | `moon install moonbit-community/warren@0.4.5`；`warren --help` |
| Node.js / npm | Warren 的 JavaScript 构建工具 | [Node.js 安装](https://nodejs.org/en/download)；`node --version`、`npm --version` |

Proton 0.8.0 使用 MoonBit 的 `latest` 工具链通道。源码构建要求 `moonc` 0.10.19 或更新版本。用 `moon version --all` 检查已安装的工具链。

**0.11.1+** 原生构建使用 MoonBit 预构建脚本，请使用支持 `.mbtx` 预构建的 MoonBit 工具链。

MoonBit 二进制目录必须在 PATH 中。使用内联 HTML 的 minimal 应用不需要 Warren 或 Node.js。本文档的前端命令不依赖已弃用的 native `moonx` 模式。

## 自动准备环境

CLI 会在 `proton_cli dev`、`build`、`package` 中自动准备共享运行时和子进程程序。
首次使用需要网络及上文的原生构建工具；完整缓存直接复用。可选的 `proton_cli setup`
用于提前准备，可在任意目录执行。`doctor` 和 `package --dry-run` 不安装环境。
CLI 和应用依赖应保持相同 Proton 发行版本。

直接使用 `moon` 需要事先安装环境。

## 运行时安装

`proton_cli setup` 解析该版本的 Chromium 运行时及从源码构建的匹配子进程程序。首次执行需要网络，可能耗时数分钟。任意下载的 CEF 不能替代版本匹配的安装。

| 位置 | 内容 |
| --- | --- |
| `~/.proton/store/` | 不可变、共享的 CEF SDK／运行时安装 |
| `~/.proton/subprocesses/` | 按平台和 Proton 版本选择的子进程程序 |
| `PROTON_RUNTIME_STORE` | 可选的运行时存储绝对路径覆盖 |

运行时和子进程程序不写入项目源码，而是在打包时组装到应用产物中。CLI 和 Proton 模块版本应保持一致。`proton_cli doctor` 检查项目配置、工具、运行时和子进程程序，不修改它们。

工具安装完成后，可按[最小应用教程](../tutorial/first-app.md)创建自己的应用。下面的源码检出步骤用于运行本书的仓库示例，创建应用不需要检出 Proton 仓库。

## 源码与运行时

示例使用 0.8.0 发布提交的仓库工作区。安装[所需工具](installation.md)及匹配的 CLI，并准备该版本的运行时。

```sh
git clone https://github.com/moonbit-community/proton.git
cd proton
git checkout 9a0c5a9300f293015288acc1ff5f186f563e6a77
moon update
proton_cli setup
```

安装完成后，在此仓库根目录执行相应[示例页面](../examples/01_run.md)中的运行命令。这些命令使用仓库工作区，不应在自己创建的应用目录中执行。
