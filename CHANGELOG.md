# Changelog / 更新日志

## v1.1.0 (2026-12-15)

### 中文
- **车站关系与客货站合并机制升级**：重构了客货共站及距离较近的客货站合并与管理机制，提升站场识别与排站台稳定性（详情请查看内置使用手册）。
- **使用手册全面重写与扩充**：大幅修订并补全了全部章节文档，涵盖项目与存档管理、Excel 编图规范、备份与恢复、常见报错排查及术语表；如仍有任何疑问，欢迎随时发送邮件至 `15800733391@163.com` 反馈。
- **游戏内配套 Mod 修复**：修复了配套 Mod 中的若干已知 Bug（请同步更新创意工坊或本地 Mod）。
- **新增 macOS 版本支持**：现已支持 macOS 平台（macOS 压缩包将随后补充至本 Release）。
  > **macOS 首次打开提示**：由于未进行 Apple 公证签名，下载解压后首次打开如提示「已损坏」或「无法验证开发者」，请在终端执行 `xattr -cr tpf_timetable_toolkit.app`（或在「系统设置 → 隐私与安全性」中点击「仍要打开」）即可正常使用。

### English
- **Improved Station Relationship & Passenger/Cargo Merging**: Reworked the merging and management mechanism for co-located and nearby passenger/cargo stations for cleaner layout recognition and scheduling (see the built-in User Manual for details).
- **Comprehensive Documentation Overhaul**: Substantially revised and expanded all manual chapters (including Project & Save Management, Excel Authoring, Backup & Recovery, FAQ, and Glossary). If anything remains unclear, please reach out via email at `15800733391@163.com`.
- **Companion Mod Bug Fixes**: Fixed several bugs in the in-game companion mod (please update the mod accordingly).
- **macOS Support Added**: Added support for macOS (the macOS package will be attached to this release shortly).
  > **macOS First Launch Note**: Because the app is not notarized with an Apple Developer certificate, if macOS warns that the app is damaged or from an unidentified developer, run `xattr -cr tpf_timetable_toolkit.app` in Terminal (or click **Open Anyway** in *System Settings → Privacy & Security*).

## v1.0.1 (2026-12-13)

- **热修复 / Hotfix**：修复站台写回与排站台相关问题。
- Fixed platform write-back and platform scheduling issues.

## v1.0 (2026-12-13)

- **首次正式发布 / Initial Release**：
  - 标尺测算与全局线路（Running Time Profiler & Global Corridors）
  - 开关门动画库与动力标准化配置（Door Animation Library & Power Standardization）
  - 站场结构与站台自动分配（Station Layout & Auto Platform Assignment）
  - 时刻表批量导入与 CSV 转换（Timetable Import & Batch CSV Conversion）
  - 中英双语界面、内置使用手册与在线自动更新（Bilingual UI, Built-in Manual & Auto-Updater）
