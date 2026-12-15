# 狂热运输时刻表工具箱 (TPF Timetable Toolkit)

[English](./README.md) | [简体中文](./README_zh.md)

> **开发预告**：《狂热运输 3（Transport Fever 3）》适配版本正在制作中。

**狂热运输时刻表工具箱（TPF Timetable Toolkit）** 是一套面向《狂热运输 2（Transport Fever 2）》的时刻表建模与自动化工具链，由 **桌面端应用** 与 **游戏内配套 Mod** 组成，覆盖标尺测算、站场建模、站台自动分配以及时刻表批量导入导出全流程。

## 核心功能

- **标尺测算与全局线路**：通过游戏内录制标杆车（直达标杆 + 站站停；若该标尺仅有一种固定停站模式也可单录），自动反推任意停站与通过组合的精确区间运行时间，并一键导出 Excel 时刻表。
- **开关门动画库**：自动从游戏存档采集或手动维护各车型开关门动画时长，确保停站与运行时分测算与游戏内实际表现一致。
- **动力标准化（Mod）**：可选统一同标尺测试车辆的动力特性，避免标尺测算受车组差异干扰。
- **站场结构与站台自动分配**：基于游戏内真实道岔与咽喉拓扑、全局线路及行车制式（左/右行），自动分配站台并标记未解决的进路冲突，支持动态咽喉回放与站细规则干预（不需要自动排站台时也可跳过此环节）。
- **时刻表批量导入与 CSV 转换**：读取 Excel 时刻表与 `*_list.xlsx` 映射配置，严格校验站点/线路 ID 与站台号后批量写入 `.sav.lua`（自动备份），并支持按列表批量导出 UTF-8 CSV 文件。
- **中英双语与内置手册**：桌面端支持一键切换中英文，游戏内 Mod 跟随游戏语言；内置完整图文使用手册（按 `F1` 随时定位当前页面说明）与自动更新检测。

## 仓库结构

```text
tpf-timetable-toolkit/
├── desktop/                       # 跨平台 Qt 6 (C++17) 桌面端源码
│   ├── CMakeLists.txt
│   ├── tpf_timetable_toolkit.pro
│   ├── docs/                      # 内置中英文使用手册
│   ├── resources/                 # 应用图标与资源文件
│   ├── scripts/                   # Windows 发布打包脚本 (pack_release.ps1)
│   ├── src/                       # 核心算法与 UI 源码
│   └── third_party/QXlsx/         # 内置 QXlsx 库 (MIT)
└── mod/
    └── tpf2_timetable_toolkit_1/  # 《狂热运输 2》游戏内配套 Mod
```

## 快速开始

1. **下载桌面端**：前往 [Releases](https://github.com/zm043/tpf-timetable-toolkit/releases) 下载最新版本压缩包，解压即可运行。
2. **安装配套 Mod（推荐创意工坊）**：在 Steam 创意工坊搜索 **`timetable toolkit`**，订阅并启用「狂热运输时刻表工具箱配套 Mod」。GitHub 仓库中的 `mod/` 目录仅作为备份和开发参考，不是首选安装来源。将 Mod 放入目标存档的 Mod 列表后，移动到**最底部**加载。
3. **新建项目**：打开 `tpf_timetable_toolkit`，新建 `.tpft` 项目并关联目标存档的 `.sav.lua`，随时按 **`F1`** 打开内置使用手册查看详细操作流程。
   - 也可以直接在线浏览中文文档：[`desktop/docs/00_quickstart.md`](./desktop/docs/00_quickstart.md)。

### 按目标选择文档

- 第一次使用：阅读[快速上手与整体工作流](./desktop/docs/00_quickstart.md)和[项目与存档管理](./desktop/docs/09_project.md)。
- 已经有 Excel 时刻表：直接阅读[Excel 编图与文件规范](./desktop/docs/11_excel.md)，再看[时刻表导入](./desktop/docs/07_timetable_import.md)。
- 要自动排站台：按[快速上手](./desktop/docs/00_quickstart.md)完成标尺、全局线路和站场结构，再看[站台分配自动化](./desktop/docs/06_platform_scheduler.md)。
- 遇到错误：先看[常见问题与排查](./desktop/docs/08_faq.md)。
- 担心误改文件：先看[数据备份与恢复](./desktop/docs/12_recovery.md)。

给游戏线路写入时刻还需启用兼容的时刻表 Mod。试填可下载[列表](./examples/Demo.sav_list.xlsx)和[两班车次表](./examples/R1.xlsx)。

## 从源码构建

### 环境要求
- 支持 C++17 的编译器（Windows 下为 MSVC 2022+，macOS 下为 Clang）
- CMake 3.16+ 与 Ninja（或使用 Qt Creator 打开 `desktop/tpf_timetable_toolkit.pro`）
- Qt 6（Core、Gui、Network、Widgets、Xml、GuiPrivate；Windows 另需 OpenGLWidgets）

### 编译命令（CMake）

```bash
cd desktop
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

> 构建只生成桌面端程序；游戏内配套 Mod 推荐从 Steam 创意工坊搜索 **`timetable toolkit`** 安装。GitHub 中的 Mod 目录主要用于备份、开发和源码审阅。

## 联系与反馈

- **B站主页**：[今天学高代了吗](https://space.bilibili.com/352468871)
- **GitHub Issues**：[提交问题或建议](https://github.com/zm043/tpf-timetable-toolkit/issues)
- **邮箱**：15800733391@163.com

## 开源协议

本项目基于 [MIT License](./LICENSE) 开源。
第三方依赖许可说明见 [THIRD_PARTY.md](./THIRD_PARTY.md)。
