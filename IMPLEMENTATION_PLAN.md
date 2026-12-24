# 7-Zip WinUI 3 重写实现方案

> 仓库结构：本仓库为 WinUI 3 重写项目，**自身代码直接位于仓库根目录**；7-Zip 作为第三方库，通过 git submodule 位于 `Contrib/7zip`（只读引用，不修改）。
> 技术决策（已确认）：**C++/WinRT** · **7-Zip 源码静态编入 `7zip.Core`** · **MSIX 打包（self-contained）** · **Windows App SDK 2.7.2（最新稳定版）** · **7zFM 与 7zG 一起重写** · **支持 Windows 11 新版右键菜单**
> 打包方式更新（取代下文中的脚本方案）：MSIX 打包改为由 WinUI 3 项目 `7zip.WinUI.Fm.vcxproj` 的单项目 MSIX 项目设置驱动（`WindowsPackageType=MSIX`、`EnableMsixTooling=true`、`GenerateAppxPackageOnBuild=true`、`AppxBundle`/`AppxBundlePlatforms`、`PackageCertificateKeyFile` 等），`build/package_msix.py`、`build/sign_msix.ps1`、`build/gen_msix_assets.py` 与 `build/create_dev_cert.ps1` 已移除；详见 [README.md](README.md) 与 [docs/INSTALL.md](docs/INSTALL.md)。下文历史阶段记录中的脚本描述仅作存档。
> 状态：**Phase 0 基建已完成**（解决方案、`7zip.Core` 静态编入、`7zip.UI` 共享库、`7zFM`/`7zG` WinUI 3 骨架、`7zipShellExt` COM 骨架、MSIX 打包脚本与 CI）；**Phase 1 只读浏览与解压已实现**：
> - `7zip.Core/Bridge`：`ListArchive`（多格式/密码回调）、`ExtractArchive`（解压/测试、覆盖确认、密码、取消、进度、按条目过滤、`e` 平铺模式）、`ListDirectory`/`GetDrives`、7zG 兼容命令行解析 `ParseCommandLine`/`SplitCommandLine`；静态注册单元由 `Generated/SevenZipRegistrations.cpp` 统一拉入，解决静态库丢弃注册对象的问题。
> - `tests/7zip.Core.Tests`：76 项断言覆盖归档列表/解压/覆盖/取消/测试/平铺/目录枚举/命令行解析。
> - `7zip.WinUI.Fm`（7zFM）：本地目录与归档浏览（面包屑/地址栏/驱动器/前进后退/上级）、列排序与过滤、双击打开、提取（选择目录/当前目录/子目录、测试）、进度覆盖层+取消、密码/覆盖确认覆盖层、复制路径、属性、右键菜单、拖入打开与拖出文件。
> - `7zip.WinUI.Gui`（7zG）：`x`/`e`/`t` 命令行开关（`-o`/`-p`/`-y`/`-ao*`/`-i`/`-t` 等）与进度窗口、取消、密码/覆盖确认。
> - **Phase 2 归档编辑已实现**：
>   - `7zip.Core/Bridge/CoreUpdate.cpp`：`UpdateArchive` 支持新建/添加/更新（`Add`/`Update`）、删除（`Delete`，支持通配符或精确条目）、重命名（`Rename`，文件与文件夹递归）、`deleteAfterCompressing`（移动入归档）；压缩参数（级别/方法/字典/字/固实/线程/卷大小/7z 头加密/zip AES-256/原始 `-m` 属性）、进度节流、取消、错误与警告统计；`CrcGenerateTable()` 在核心入口初始化。
>   - 静态注册调整：`gen_sevenzip_sources.py` 将带内联 `REGISTER_ARC/REGISTER_CODEC` 的处理器源文件与 `*Register.cpp` 统一收进 `Generated/SevenZipRegistrations.cpp`（按单元重命名冲突的静态名并清理宏），使 Split/GZip/XZ/RAR 等全部格式在静态库链接下可用，卷归档（`.001`）可正常打开。
>   - 命令行：`ParseCommandLine` 支持 `a/u/d/rn`、`-mx…`/`-m<prop>[=<val>]`、`-v<size>`、`-sdel`，`rn` 旧/新名成对解析。
>   - `7zip.UI`：新增 `CompressSettings`（格式表、设置→Core 属性映射、卷/高级参数解析）与 `UpdateService`；修复 `FormatByteSize`。
>   - `7zG`：新增 `a`/`u`/`d`/`rn` 命令行执行与更新进度/取消/完成汇总。
>   - `7zFM`：压缩对话框覆盖层（归档名、格式、级别、方法、字典、字长、固实、线程、分卷、密码/头加密/AES、高级参数、确认密码）；新增/粘贴入归档、归档内删除/重命名、本地删除/重命名、复制/剪切/粘贴（含归档条目粘贴到本地解压、本地条目粘贴到本地/归档、剪切移动、自动重命名）、右键菜单与工具栏 Add；操作后自动刷新归档/目录。
>   - 测试：`tests/7zip.Core.Tests` 扩展至 **149 项断言**（新建 7z/zip、Deflate/Copy、添加、更新、重命名文件/文件夹、删除、通配符删除、移动、zip AES、7z 头加密、分卷、取消、校验错误、命令行压缩开关、共享 UI 设置映射/格式化/路径工具）。
>   - 冒烟：`7zG.exe a/rn/d` 与 Python `zipfile` 校验一致，`x` 解压正常；`7zFM.exe --open` 启动正常；MSIX 重新打包成功。
> - **Phase 3 辅助工具已实现**：
>   - `7zip.Core/Bridge/CoreHash.cpp`：`ComputeHashes` 复用 `HashCalc`/`CHashBundle`，支持自定义方法列表（`-scrc` / `*` 全部）、文件/目录/通配符扫描、逐文件与汇总摘要（CRC32/CRC64/MD5/SHA1/SHA256/XXH64/BLAKE2sp 等，哈希器通过生成注册单元统一注册，入口初始化 CRC32/CRC64 表）、进度/取消/错误回调。
>   - `7zip.Core/Bridge/CoreBench.cpp`：`RunBenchmark` 复用 `Bench()`/`IBenchCallback`/`IBenchPrintCallback`，透传 `-m` 属性（`m`/`mt`/`d`/`timems`/`file` 等）与迭代次数，输出压缩/解压速度、CPU 占用、迭代次数与日志行，支持取消。
>   - 命令行：`ParseCommandLine` 支持 `-scrc[method,...]`/`-scrc*` 与 `b` 迭代次数参数。
>   - `7zG`：新增 `h`（哈希进度、逐文件结果与汇总、取消、错误汇总）与 `b`（基准进度、日志/结果输出区、取消）界面。
>   - `7zFM`：工具栏新增“关于”按钮，显示 7-Zip 核心版本、WinUI 3/Windows App SDK 信息与许可证说明。
>   - 测试：`tests/7zip.Core.Tests` 扩展至 **177 项断言**（含 CRC32/CRC64/MD5/SHA1/SHA256/XXH64/BLAKE2sp 已知向量、目录递归与汇总语义、默认方法与 `*`、错误/取消、`-scrc` 解析、Benchmark 结果/日志/取消）。
>   - 冒烟：`7zG.exe h`、`7zG.exe b` 与 `7zFM.exe --open` 启动正常；全量构建、测试与 MSIX 打包通过。
> - **Phase 4 Windows 11 新版右键菜单 Shell 扩展已实现**：
>   - `src/7zip.ShellExt/CommandTable.h/.cpp`：纯逻辑命令表（无 COM 依赖，可单测）——命令集合（打开压缩包、解压到当前文件夹、解压到 `<名称>\`、测试压缩包、分隔符、添加到 `<名称>.7z`、添加到 `<名称>.zip`、`CRC SHA` 级联子菜单含 CRC-32/CRC-64/SHA-1/SHA-256/BLAKE2sp/`*`）；根据 `IShellItemArray` 选择动态计算可见/可用状态与标题（文件/文件夹/归档/多选/非文件系统/驱动器）；中英文文案按系统 UI 语言切换；命令行参数构造（`7zFM.exe --open`、`7zG.exe x/t/a/h`，多归档批量解压/测试逐个拉起）；`QuoteArgument` 符合 `CommandLineToArgvW` 转义规则。
>   - `src/7zip.ShellExt/ExplorerCommand.cpp`：实现 `IExplorerCommand` + `IEnumExplorerCommand`（`Next/Skip/Reset/Clone`），`GetFlags`（`ECF_HASSUBCOMMANDS`/`ECF_ISSEPARATOR`）、稳定且互异的 `GetCanonicalName`、`GetIcon` 返回包内 `Assets\7zip.ico`、`GetToolTip`、`GetState` 动态状态、`Invoke` 解析包内 `FM\7zFM.exe` / `Gui\7zG.exe`（`ShellExecuteEx`，找不到时回退到清单声明的 `AppExecutionAlias`）；所有 COM 入口带异常边界。
>   - `Package.appxmanifest`：声明 `com:SurrogateServer`（`FM\7zipShellExt.dll`, STA）与 `desktop4:windows.fileExplorerContextMenus` → `desktop5:ItemType` 覆盖 `*`、`Directory` 及 `.7z/.zip/.rar/.tar/.gz/.bz2/.xz/.001`，仅 Windows 11 新菜单、不写任何经典注册表项；`IgnorableNamespaces` 补齐 `desktop4 desktop5 com`。
>   - 图标与打包：`build/gen_msix_assets.py` 生成 `Assets\7zip.ico`（PNG-ICO），`package_msix.py` 复制 `.png`/`.ico` 资产。
>   - 测试：新增 `tests/7zip.ShellExt.Tests`（**128 项断言**）覆盖纯命令表（路径/归档识别、选择状态、中英文标题、全部命令命令行构造、参数转义）与真实加载 `7zipShellExt.dll` 的 COM 接口测试（`DllGetClassObject`、根/子命令枚举、分隔符、级联哈希子菜单、动态状态与标题、规范 GUID、`Skip/Reset/Clone`、`Invoke` 防护），已加入解决方案与 CI。
>   - 全量构建、Core 177 项 + ShellExt 128 项测试通过，包含新清单与新资产的 MSIX 重新打包成功。
>   - 实机 Explorer 菜单显示/点击（需 `Add-AppxPackage` 安装到 Win11 22H2+）未在本次环境中验证。
> - **Phase 5 打磨与 MSIX 集成已实现**：
>   - `7zip.UI/Settings.h/.cpp`：包内 `settings.json`（`ApplicationData.LocalSettings` 同级的 LocalState 目录，独立开发运行时回退 `%LOCALAPPDATA%\SevenZipWinUI`）扁平 JSON 持久化，保存窗口尺寸、排序列/方向、主题、语言、显示隐藏文件、压缩默认参数（格式/级别/固件/线程/7z 头加密/zip AES）、默认哈希算法、最近文件；原子写入与损坏 JSON 容错；`NormalizeSettings` 范围校验。
>   - `7zip.UI/Localization.h/.cpp`：中英文 UI 字符串表；`7zFM`/`7zG` 主界面、右键菜单、压缩对话框、设置对话框、密码/覆盖提示、关于对话框按系统语言或用户设置切换（FM 即时生效，7zG 启动时生效）。
>   - 7zFM：Mica 背景（`SystemBackdrop(MicaBackdrop)`）+ 系统/浅色/深色主题即时切换；窗口尺寸/排序/设置持久化；设置覆盖层（主题、语言、显示隐藏文件、默认压缩格式/级别、默认哈希算法）；隐藏/系统文件过滤；键盘快捷键（F5、Alt+←/→/↑、Ctrl+L/F/N/E、列表内 Enter/Delete/F2/Ctrl+C/X/V/A）；图标按钮/列表/输入控件 `AutomationProperties`；关于对话框本地化。
>   - 7zG：读取同一份设置（主题/Mica/语言/默认哈希算法，`h` 未指定 `-scrc` 时使用默认哈希算法）；Escape 取消/关闭；进度条/按钮无障碍名称；任务栏进度。
>   - 任务栏进度：`TaskbarProgress`（`ITaskbarList3`）接入 7zFM 解压/更新与 7zG 解压/更新/哈希/基准的进度与完成清理；动态加载 FrameworkUdk `Windowing_GetWindowFromWindowId` 获取 HWND。
>   - 最近文件/跳转列表：7zFM 打开归档、7zG 解压/测试/更新归档时写入最近列表；7zFM 通过 `Windows.UI.StartScreen.JumpList` 更新跳转列表（包身份下生效，异常时静默忽略）。
>   - Toast 通知：7zFM 解压/更新完成与 7zG 解压/更新/哈希/基准完成时尽力发送 `ToastNotification`（失败静默，不影响主流程）。
>   - 清单：新增 `uap:Extension windows.fileTypeAssociation`，声明 `.7z/.zip/.rar/.tar/.gz/.bz2/.xz/.zst/.cab/.iso/.wim`，启动路径兼容位置参数（关联打开直接传入归档路径）；保留 `AppExecutionAlias`（`7zFM.exe`/`7zG.exe`）；`app.manifest` 继续使用 `PerMonitorV2`。
>   - 测试：`tests/7zip.Core.Tests` 增至 **195 项断言**（新增 Settings JSON 往返/转义/损坏容错/规范化/最近文件去重与上限/文件保存加载、Localization 中英文、Formatting 等）；ShellExt 128 项测试保持通过。
>   - 验证：全量构建、195+128 项测试、MSIX 重新打包成功；`7zFM --open` 与 `7zG h` 启动冒烟通过；FM 正常关闭后在回退目录生成 `settings.json`。
>   - 未实现/说明：列宽目前为固定布局（未做拖拽列宽与持久化）；Toast/跳转列表仅在包身份完整环境可靠，本次未安装 MSIX 实测；所有样式/交互未做截图级人工验收。
> - **Phase 6 发布与 CI 已实现**：
>   - 多架构：为 `7zip.Core`/`7zip.UI`/`7zFM`/`7zG`/`7zipShellExt` 及测试工程新增 `arm64` Debug/Release 配置，`RuntimeIdentifiers` 支持 `win10-x64;win10-arm64`；x64 与 arm64 的 Release 全量构建均通过。
>   - 版本与打包：`Directory.Build.props` 新增唯一版本源 `<AppPackageVersion>1.0.0.0</AppPackageVersion>`；`build/package_msix.py` 支持按平台生成 manifest（`ProcessorArchitecture`、`Version` 同步）、独立布局目录 `layout_<platform>_<config>`、将 `THIRD-PARTY-NOTICES.md` 与 `docs/licenses/*` 收入包内 `Notices/`、`--bundle` 生成 x64+arm64 `.msixbundle`，以及 `--sign-pfx/--sign-password/--sign-thumbprint/--timestamp-url` 签名（含环境变量回退与 signtool 查找）。
>   - 签名脚本：`build/create_dev_cert.ps1`（生成 Subject=`CN=SevenZipWinUI` 的自签名代码签名证书 PFX/CER，可选 `-Install` 信任）、`build/sign_msix.ps1`（独立签名 msix/msixbundle）。
>   - CI：`.github/workflows/winui-build.yml` 重写为 `build-x64`（Debug+Release 构建、Core/ShellExt 测试、Debug/Release MSIX 打包上传）、`build-arm64`（Release arm64 构建与打包）、`bundle`（下载双架构包生成 `.msixbundle`）；各 job 检查 `Contrib/7zip` 子模块未被修改；配置 `MSIX_SIGN_PFX_BASE64`/`MSIX_SIGN_PASSWORD`/`MSIX_TIMESTAMP_URL` secrets 时自动签名，否则产出未签名包。
>   - 文档与许可证：新增 `README.md`、`docs/INSTALL.md`（构建/打包/证书/签名/安装/CI secrets/发布检查清单）、`docs/CLI.md`（7zG 开关兼容说明）、`THIRD-PARTY-NOTICES.md` 与 `docs/licenses/`（7-Zip License、unRAR License、LGPL-2.1 副本）。
>   - 验证：Release x64 与 Release arm64 全量构建成功；x64 Release 测试 195+128 项通过；生成 x64/arm64 Release MSIX 与 `.msixbundle` 成功，包内 `Notices/` 与按架构/版本修正的 manifest 已确认。本地签名脚本因权限策略未实际执行证书创建/签名（脚本语法与参数已按 MakeAppx/signtool 标准实现）。
>   - 开发文档：新增 `docs/DEVELOPMENT.md`（开发指南与扩展流程/排查）、`docs/ARCHITECTURE.md`（架构与内部机制）、`docs/CORE_API.md`（Core API 参考与示例），并在 `README.md` 建立文档索引。
>   - 至此 Phase 0–6 全部完成。仍建议在 Windows 11 22H2+ 实机安装已签名 MSIX 做端到端验收（右键菜单、文件关联、Toast/跳转列表、arm64 实机运行）。

## 1. 目标与范围

**重写（WinUI 3 桌面 GUI，同一 MSIX 包内交付）：**

- `7zFM.exe` 文件管理器 —— 双面板、目录/归档浏览、拖放、压缩/解压/更新、搜索/排序、选项
- `7zG.exe` 独立 GUI 宿主 —— 所有对话框（压缩、解压、进度、密码、覆盖确认、基准测试、哈希计算），并兼容原 `7zG` 的命令行开关，供右键菜单、文件关联和脚本调用
- `7zipShellExt.dll` Shell 扩展 —— 实现 `IExplorerCommand`，提供 **Windows 11 新版右键菜单**（支持多选、级联子命令）；仅注册新版菜单，不做经典菜单回退

**直接复用（不重写，来自 `Contrib/7zip` 子模块）：**

- 所有编解码器与归档处理器（`Contrib/7zip/CPP/7zip/Archive`、`Contrib/7zip/CPP/7zip/Compress`、`Contrib/7zip/C`、`Contrib/7zip/Asm`）
- `Contrib/7zip/CPP/7zip/UI/Common` 的业务逻辑：`OpenArchive`、`Extract`、`Update`、`Bench`、`HashCalc`、`LoadCodecs`、`SetProperties`、`CompressCall2`（命令行开关解析）
- 文件系统层 `Contrib/7zip/CPP/Windows/FileDir`、`FileFind`、`FileLink` 等（已处理长路径、junction、AltStream、网络路径）
- 控制台 `7z.exe`、Far 插件不在本次重写范围，保持 `Contrib/7zip` 原样

**第三方库约束（`Contrib/7zip`）：**

- `Contrib/7zip` 是只读子模块，指向 `https://github.com/wamaqa/7zip`，当前固定在提交 `d3296e3`（26.06）。
- 不在子模块内新增、修改或删除任何文件，也不把构建产物输出到子模块目录。
- 所有集成适配代码放在本仓库 `src/7zip.Core/Bridge/`；若确需上游行为修补，优先在 Bridge 层适配，无法避免时以独立补丁文件 `patches/*.patch` 管理并记录原因。
- 子模块升级通过 `git submodule update --remote` / 修改 gitlink 提交进行，升级后跑全量回归。

## 2. 技术选型（已确认）

| 项 | 选择 | 理由 |
|---|---|---|
| 语言/投影 | **C++/WinRT + WinUI 3 XAML（C++20，MSVC）** | 直接复用 7-Zip C++ 源码，无 IPC/序列化边界，性能和语义与原版最接近 |
| 7-Zip 集成 | **源码静态编入 `7zip.Core`**（不采用动态加载 `7z.dll`） | 单进程内完成归档读写，无 DLL 分发与版本错配问题，Bridge 可直接调用 `CPP/7zip/UI/Common` 逻辑 |
| 7-Zip 来源 | git submodule `Contrib/7zip`（当前 `d3296e3`，26.06） | 第三方库独立版本管理，可跟进上游 |
| Windows App SDK | **2.7.2**（NuGet 最新稳定版，2026-12-24 查询确认；本机缓存有 2.7.0） | 使用最新稳定版，首次 restore 会从 NuGet 拉取 2.7.2 |
| 打包方式 | **MSIX 打包，self-contained 部署** | 包身份是 Windows 11 新版右键菜单的前提；统一分发 `7zFM.exe` + `7zG.exe` + Shell 扩展；self-contained 免去用户单独安装 Runtime |
| 应用架构 | 两个可执行文件 + 共享 UI 库 + 一个 Shell 扩展 DLL，打进同一 MSIX | `7zFM`/`7zG` 职责与原版一致，命令行与右键菜单调用链兼容 |
| 右键菜单 | **`IExplorerCommand`（Windows 11 新版菜单）** | Windows 11 的 `IExplorerCommand` 是官方新菜单接口，需包身份；默认仅注册新菜单，要求 Windows 11 22H2+ |
| 架构 | x64 优先，预留 arm64（MSIX 可打 `.msixbundle`） | 与 7-Zip 构建目标一致 |
| 工具链 | VS 2022 / 18，Windows SDK 10.0.26100，Windows SDK BuildTools（NuGet） | 本机已具备 |

## 3. 架构分层

```
┌──────────────────────────────────────────────────────────────┐
│ 7zFM.exe (WinUI 3)                7zG.exe (WinUI 3)          │
│  MainWindow / 双面板 / 设置页     对话框宿主 / 进度 / 基准 / 哈希│
│            └──────────┬──────────────────┘                   │
│                  src/7zip.UI (共享库)                         │
│   Views / ViewModels / Services / Dialogs (C++/WinRT)        │  UI 线程
├──────────────────────────────────────────────────────────────┤
│ src/7zip.Core (静态库，本仓库)                                │
│  ├─ Bridge/  回调桥接、命令行解析、Core 封装                  │
│  └─ 编译 Contrib/7zip 中的 Archive / Compress / C / Asm /     │ 工作线程
│     UI/Common / CPP/Windows 源码                              │
└──────────────────────────────────────────────────────────────┘
                 ↑ 只读引用
        Contrib/7zip (git submodule)

┌──────────────────────────────────────────────────────────────┐
│ 7zipShellExt.dll (in-proc COM, IExplorerCommand)             │
│  Win11 新版菜单 → 通过包内路径/执行别名启动 7zG.exe / 7zFM.exe  │
└──────────────────────────────────────────────────────────────┘
```

关键点：

- **源码静态编入**：`7zip.Core.vcxproj` 通过 MSBuild 属性 `SevenZipRoot = $(RepoRoot)Contrib\7zip\` 以相对路径引用子模块源码；源文件清单集中在 `src/7zip.Core/SevenZipSources.props`（由 `Contrib/7zip` 的 `.mak` 文件清单映射而来，路径均以 `$(SevenZipRoot)` 开头）；中间产物与 obj 输出到本仓库自己的 `obj/`，不写入子模块。归档加载通过 `LoadCodecs`/静态注册表完成，不依赖外部 `7z.dll`。
- **7zFM 与 7zG 的协作**：
  - `7zFM` 内的压缩/解压/测试默认在进程内直接调用 `ExtractService`/`UpdateService`，进度以 WinUI 进度窗口呈现（无需再像原版那样拉起 `7zG.exe` 子进程）。
  - `7zG.exe` 作为独立入口保留，解析与原版兼容的开关（`-a`/`-x`/`t`/`-o<dir>`/`-p<pass>` 等，复用 `CompressCall2`/`ArchiveCommandLine` 的解析逻辑，去掉依赖 HWND 消息的部分），被右键菜单、文件关联或脚本调用时显示对应的 WinUI 对话框/进度窗口；无参数或出错时给出提示。
  - 两者共享 `src/7zip.UI` 中的 Views/ViewModels/Services/Dialogs 与 `src/7zip.Core`。
- **回调桥接**：在 `src/7zip.Core/Bridge/` 中实现 `IArchiveOpenCallback`、`IExtractCallbackUI`、`IProgress`、`IUpdateCallbackUI2`。这些回调在 7-Zip 工作线程触发，通过 `winrt::Microsoft::UI::Dispatching::DispatcherQueue::TryEnqueue` 投递到 UI 线程；进度更新做约 50ms 合流节流，避免 UI 队列爆炸。
- **取消**：用 `std::atomic_flag` 实现 `ICanceled::QueryCanceled()`，取消只置标志，由进度回调自然退出。
- **异步模型**：界面层用 `co_await` 包装 `winrt::Windows::Foundation::IAsyncOperation`；实际工作在专用线程（`std::thread` / thread pool）执行，禁止阻塞 UI 线程。
- **打开归档/目录**：直接调用 `Contrib/7zip` 中的 `COpenArchive`、`COpenCallback`、`CFolder` 系列，不重写解析逻辑；目录枚举沿用 `CFSFolder` / `CFSDrives` 的 `IFolder` 抽象。
- **MSIX 应用模型**：应用为 full-trust 打包桌面应用，有独立包身份（Package Family Name）和虚拟化的注册表/本地存储；文件系统访问不受 UWP 沙箱限制。

### 与原版 7-Zip 共存与隔离（设置/注册表不冲突）

- 原版 7-Zip 的设置与集成写在 `HKCU\Software\7-Zip`（以及 `HKCU\Software\Classes` 下的 Shell 菜单/文件关联等键）；**本应用不读取、不修改、不删除这些键**，也不调用原版 `RegistryUtils`/`RegistryAssociations` 的注册逻辑。
- 新设置只存在 MSIX 包容器内：
  - `Windows.Storage.ApplicationData.Current.LocalSettings`（落在包私有注册表 hive，随包身份隔离），或
  - `%LOCALAPPDATA%\Packages\<PFN>\LocalState\settings.json`（包内 JSON）。
  - 该位置由包身份隔离，与原版 Win32 7-Zip 不存在共享或覆盖关系；卸载本包时随之清理，不影响原版配置。
- 即便个别场景必须直接调用注册表 API，也只允许写包内虚拟化 hive 下的私有子键（`HKCU\Software\<包私有命名空间>\...`），严禁写入 `HKCU\Software\7-Zip`。
- 右键菜单与文件关联只通过 `Package.appxmanifest` 声明，由系统按包身份管理；不写 `HKCU\Software\Classes\*\shell\7-Zip`、`Directory\shell\7-Zip` 等经典注册表项，避免与原版菜单重复或互相覆盖。
- 不修改原版安装目录及文件；两者可并存。`AppExecutionAlias` 仅在本包激活链路中使用，不与原版 `7zFM.exe`/`7zG.exe` 的安装路径发生关系。

## 4. Windows 11 新版右键菜单方案

**机制：**

- 在 `src/7zip.ShellExt/` 用 ATL/WRL 实现进程内 COM 服务器 `7zipShellExt.dll`：
  - `IExplorerCommand`：`GetTitle` / `GetIcon` / `GetToolTip` / `GetState` / `Invoke` / `GetFlags` / `EnumSubCommands`（返回 `IEnumExplorerCommand` 提供级联子命令，如“打开压缩包”“解压到当前文件夹”“解压到 <名称>\”“测试压缩包”“添加到压缩包…”“添加到 <名称>.7z”“压缩并邮寄”等）。
  - 多选（`IShellItemArray`）支持：批量压缩/解压；`GetState` 根据选中项类型（文件/文件夹/归档/是否可写）决定 `ECS_ENABLED`/`ECS_HIDDEN`。
  - 子命令的执行：通过包安装路径下的 `7zG.exe`（命令行兼容原版开关）或 `7zFM.exe --open <path>` 启动；使用 `ShellExecuteEx` 或 `IApplicationActivationManager` 激活同包应用。
  - 图标：使用包内 `.ico`/PNG 资源；`IExplorerCommand::GetIcon` 返回 `IShellItemImageFactory` 或资源路径。
- **Windows 11 新菜单注册（声明式，无需写注册表）**：在 MSIX 的 `Package.appxmanifest` 中声明：
  - `<com:Extension Category="windows.comServer">` → `<com:ComServer>` → `<com:SurrogateServer>` 内的 `<com:Class Id="{CLSID}" Path="7zipShellExt.dll" ThreadingModel="STA"/>`（打包应用进程内 COM 的标准声明方式）。
  - `<desktop4:Extension Category="windows.fileExplorerContextMenus">` → `<desktop4:FileExplorerContextMenus>` → `<desktop5:ItemType Type="*">`（以及 `Directory`、`*` 归档扩展名等）→ `<desktop5:Verb Id="7-Zip" Clsid="{CLSID}"/>`。
  - 需要 `desktop5`/`desktop6` 命名空间并设置相应的 `MinVersion`/`TargetDeviceFamily`（Windows 11 22H2+ 即 `10.0.22621` 起支持打包的 `IExplorerCommand`）。
- **仅注册 Windows 11 新菜单**：不实现、不默认注册 Windows 10 经典菜单回退，也不写入任何 `HKCU\Software\Classes\...\shell` 传统注册表项；右键菜单集成仅在 Windows 11 22H2+ 生效。
- **菜单项动态文案**：顶层级联菜单标题固定为“7-Zip”，子项由 `IEnumExplorerCommand` 动态生成；文案先沿用原 `Explorer` 模块的字符串定义并迁入 `.resw`/PRI 以支持中英文。
- 说明：Windows 11 新菜单条目显示在顶层菜单（“显示更多选项”之外）；Windows 11 设置为“经典菜单”模式时不显示，也不做回退处理。

**与原有实现的关系：**

- `Contrib/7zip/CPP/7zip/UI/Explorer` 中的 `ContextMenu.cpp`、`MyExplorerCommand.h`、`RegistryContextMenu.cpp` 只作参考，**不修改**；新实现全部位于本仓库 `src/7zip.ShellExt/`。
- 命令开关与原版 `7zG` 命令行保持兼容，便于用户脚本和现有文档复用。

## 5. 目录结构（建议）

```
7zip-WinUI/                          # 本仓库根目录（WinUI 项目自身代码）
  7zip.WinUI.sln
  Directory.Build.props              # 公共属性、RepoRoot/SevenZipRoot、WASDK 版本、Warning 配置
  Directory.Packages.props           # 中央包管理：Microsoft.WindowsAppSDK 2.7.2、BuildTools 等
  IMPLEMENTATION_PLAN.md
  .gitmodules                        # 定义 Contrib/7zip 子模块
  Contrib/
    7zip/                            # 第三方库（git submodule，只读，勿改）
      CPP/  C/  Asm/  DOC/  .github/
  patches/                           # 仅在确需修补第三方库时使用的补丁（默认空）
  build/                             # 签名证书模板、打包与发布脚本
  src/
    7zip.Core/                       # 静态库：Bridge 代码 + 编译 Contrib/7zip 源码
      SevenZipSources.props          # 7-Zip 源文件清单（路径基于 $(SevenZipRoot)）
      7zip.Core.vcxproj
      StdAfx.h / pch.h               # 隔离 7-Zip 宏与 WinRT 头冲突
      Bridge/ CoreOpen.cpp  CoreExtract.cpp  CoreUpdate.cpp
              CoreBench.cpp CoreHash.cpp  CoreCommandLine.cpp
    7zip.UI/                         # 共享 UI 库（C++/WinRT）
      Views/      FilePanelView.xaml  FolderTreeView.xaml
                  ArchiveView.xaml    AddressBar.xaml
      ViewModels/ FilePanelViewModel.cpp  FileItem.cpp  ...
      Services/   ArchiveService.cpp  ExtractService.cpp
                  UpdateService.cpp   ShellIconService.cpp
                  SettingsService.cpp LocalizationService.cpp
      Dialogs/    CompressDialog.xaml ExtractDialog.xaml
                  ProgressDialog.xaml PasswordDialog.xaml
                  OverwriteDialog.xaml BenchmarkDialog.xaml
                  OptionsDialog.xaml  AboutDialog.xaml
      Controls/   FileListView.xaml   ColumnHeader.xaml
      Strings/    en-US/Resources.resw, zh-CN/Resources.resw
    7zip.WinUI.Fm/                   # 7zFM.exe（WinUI 3，主窗口）
      7zip.WinUI.Fm.vcxproj
      App.xaml(.cpp)  MainWindow.xaml(.cpp)
    7zip.WinUI.Gui/                  # 7zG.exe（WinUI 3，对话框/进度宿主，兼容 7zG 命令行）
      7zip.WinUI.Gui.vcxproj
      App.xaml(.cpp)  GuiHost.cpp
    7zip.ShellExt/                   # 7zipShellExt.dll（in-proc COM，IExplorerCommand）
      7zip.ShellExt.vcxproj
      ExplorerCommand.cpp           # IExplorerCommand / IEnumExplorerCommand
      CommandTable.cpp              # 菜单项定义、开关映射、图标/文案
      dllmain.cpp  ShellExt.def
    7zip.Package/                    # 打包工程：聚合两个 exe + ShellExt + 资源
      Package.appxmanifest           # 包身份、双 Application、AppExecutionAlias、
                                     # 文件关联、comServer + fileExplorerContextMenus
      Assets/                        # 包 Logo、图标
      app.manifest                   # PerMonitorV2 DPI
  tests/
    7zip.Core.Tests/                  # 对 Bridge 的单元/冒烟测试
    7zip.ShellExt.Tests/              # IExplorerCommand 的单元/集成测试（可选）
```

> 打包工程说明：优先采用 Windows Application Packaging Project（`.wapproj`）聚合多个可执行文件与 Shell 扩展 DLL；若 `.wapproj` 与 C++/WinRT 项目集成有问题，则用 MSBuild 自定义目标 + `MakeAppx.exe`（`build/` 下的脚本）直接生成 MSIX，`Package.appxmanifest` 仍放在 `src/7zip.Package/`。

## 6. 控件与功能映射（原 Win32 → WinUI 3）

| 原实现（`Contrib/7zip/CPP/7zip/UI/FileManager` / `GUI`） | WinUI 3 对应 |
|---|---|
| 双面板（`Panel.cpp` + `ListView`） | 两个 `FilePanelView`，`Grid` 可调分隔条 |
| `SysListView32` 报表视图、列排序 | `ListView` + `ItemsRepeater` 虚拟化 + 自定义列头（点击排序） |
| 地址栏 / 驱动器下拉 | `AutoSuggestBox` + `ComboBox` / `BreadcrumbBar` |
| 目录树 / 文件夹导航 | `TreeView`（懒加载）或 `NavigationView` |
| 菜单栏、右键菜单 | `CommandBar` + `MenuBar` + `MenuFlyout` |
| 工具栏 BMP 图标（`Add.bmp` 等） | `FontIcon`（Segoe Fluent Icons）或复制原 `*.bmp` 为 `BitmapIcon`，保持视觉一致 |
| RC 对话框（`IDD_*`，20+ 个） | 简单确认/输入类 → `ContentDialog`；复杂（压缩、解压、进度、选项）→ 独立 `Window` 或 `ContentDialog` 内嵌自定义布局 |
| `ProgressDialog2`（双向进度、速度、剩余时间） | 独立 `ProgressWindow`：`ProgressBar` 双条 + 文本 + 取消按钮；同时用 `ITaskbarList3::SetProgressValue` 显示任务栏进度 |
| 覆盖确认 / 密码 / 链接 / 组合框 / 消息框 | `ContentDialog`（`OverwriteDialog` 提供“全部/跳过/自动重命名”按钮组） |
| 属性页 `SettingsPage` / `SystemPage` / `FoldersPage` 等 | `NavigationView` 设置页，按类别分区，使用 `ToggleSwitch` / `ComboBox` / `NumberBox` |
| 语言 `.txt` 文本对（`LangUtils`） | 初期保留原语言文件解析（兼容 7-Zip 语言包），`LangSetDlgItemText` 映射为 ViewModel 属性绑定；新 UI 自身文案使用 `.resw`；后续可统一迁到 `.resw`/PRI |
| 拖拽（`PanelDrag.cpp`，3006 行） | `UIElement.AllowDrop` + `DragStarting` / `Drop`，`DataPackageOperation.Copy/Move/Link`，`DragUIOverride` |
| 剪贴板、复制粘贴路径 | `Windows.ApplicationModel.DataTransfer.Clipboard` |
| 图标提取（`SysIconUtils`） | `IShellItemImageFactory::GetImage` 转 `SoftwareBitmapSource`，带缓存 |
| `CompressDialog`（3821 行，参数最多） | 分组表单：格式、压缩级别、字典大小、单词数、固实块、线程数、分卷、密码、参数，`Expander` 折叠高级选项 |
| 文件选择器（Win32 通用对话框） | WASDK 2.x `Microsoft.Windows.Storage.Pickers`（`FileOpenPicker`/`FolderPicker`，以 `WindowId` 构造，无需 `InitializeWithWindow`） |
| 设置持久化（注册表） | 全新设置体系，只存包内 `ApplicationData.LocalSettings` 或 `%LOCALAPPDATA%\Packages\<PFN>\LocalState\settings.json`；**不读写原版的 `HKCU\Software\7-Zip` 与 `HKCU\Software\Classes` 项**，与原版设置完全隔离 |
| Explorer 上下文菜单（`UI/Explorer/ContextMenu.cpp`） | `src/7zip.ShellExt` 的 `IExplorerCommand`，经 MSIX 清单声明暴露为 Win11 新版菜单 |

## 7. 分阶段实施路线

每个 Phase 结束都应有一个可运行的交付物，建议按 Phase 逐个提交 PR。**7zFM 与 7zG 并行推进**：Phase 1 起两个可执行文件同时具备可运行形态，对话框与服务在 `src/7zip.UI` 中共享。

### Phase 0 — 基建（约 2–3 天）

- 在仓库根目录新建 `7zip.WinUI.sln`：`7zip.Core`、`7zip.UI`、`7zip.WinUI.Fm`、`7zip.WinUI.Gui`、`7zip.ShellExt`（先空壳）、`7zip.Package`、`tests`。
- 配置 `Directory.Build.props`、`Directory.Packages.props` 与 `SevenZipRoot`，通过 `SevenZipSources.props` 以相对路径引入 `Contrib/7zip` 所需源码（不做任何子模块内改动）。
- 补齐 `Package.appxmanifest`（包身份、两个 `Application` 条目、`AppExecutionAlias`、Assets 图片），自签名开发证书；生成 MSIX，通过 `Add-AppxPackage` 安装，`7zFM.exe` 与 `7zG.exe` 均能启动。
- 验证 7-Zip 源码在 C++20 / WinRT 下编译通过（处理宏冲突，见第 8 节）。
- 新增根目录 `.github/workflows/winui-build.yml`（checkout 使用 `submodules: recursive`），构建 MSIX 产物并冒烟启动。

### Phase 1 — 只读浏览与解压（核心闭环）

- `7zFM`：打开本地目录 + 归档文件；文件列表（名称/大小/修改时间/属性/CRC）、排序、过滤搜索；地址栏、上级、历史前进后退、驱动器列表、面包屑。
- `7zFM`：双击打开归档/文件夹；提取到指定目录、进度窗口 + 取消、覆盖/密码确认、解压完成后打开文件夹。
- `7zG`：命令行入口（兼容 `-x`/`t`/`-o`/`-p` 等常用开关），解析后弹出提取对话框/进度窗口并完成解压。
- 拖放入/拖放出、复制路径、右键菜单（打开、提取、测试、复制、属性）。

### Phase 2 — 归档编辑

- `7zFM`：新建归档、添加/删除/更新条目、重命名、粘贴/复制/移动/删除。
- `7zFM` + `7zG` 共享完整 `CompressDialog`（格式、级别、方法、字典、单词、固实、线程、分卷、加密、参数）。
- `7zG`：`-a` 添加/压缩/更新命令行的完整支持。
- 分卷切分、CRC/测试。

### Phase 3 — 辅助工具

- Benchmark 对话框（复用 `Bench.cpp` 的 `CBenchProgressInfo` 与速度/CPU 图表，可由 `7zG` 以 `b` 开关启动）。
- 哈希计算（CRC32/CRC64/SHA1/SHA256/BLAKE2 等，复用 `HashCalc`，可由 `7zG` 以 `h` 开关启动）。
- 关于对话框、版本信息。

### Phase 4 — Windows 11 新版右键菜单（Shell 扩展）

- `src/7zip.ShellExt`：实现 `IExplorerCommand` + `IEnumExplorerCommand`（级联子菜单）、多选支持、`GetState` 动态启用/隐藏、图标与本地化文案。
- `Package.appxmanifest`：声明 `windows.comServer`（`SurrogateServer`/`Class`）与 `desktop4:Extension Category="windows.fileExplorerContextMenus"` / `desktop5:Verb`，覆盖 `*`、`Directory` 与常见归档扩展名。
- 命令执行：通过包内 `7zG.exe` / `7zFM.exe`（及 `AppExecutionAlias`）启动，验证多选压缩、解压到、添加到压缩包、测试等动作。
- 仅注册 Win11 新版菜单：不添加经典菜单注册路径，不写任何传统 Shell 注册表项。
- 在 Windows 11 22H2+ 实机上验证新菜单显示与运行；检查包升级后菜单注册仍有效。

### Phase 5 — 打磨与 MSIX 集成

- 深浅主题、Mica/Acrylic 标题栏、高 DPI、键盘快捷键、无障碍（`AutomationProperties`）。
- 设置页全部选项、语言切换、记住窗口布局/列宽/排序（存 `ApplicationData.LocalSettings` 或本地 JSON）。
- 任务栏进度、Toast 通知、最近文件/跳转列表。
- `Package.appxmanifest` 中配置 `.7z`/`.zip` 等文件关联、`7zFM`/`7zG` 执行别名。

### Phase 6 — 发布与 CI（约 2–3 天）

- 生成 MSIX / `.msixbundle`（x64 + arm64），self-contained 自包含运行时。
- 完善 `.github/workflows/winui-build.yml`：子模块拉取、Debug/Release 构建、测试、MSIX 产物上传（注意：`Contrib/7zip/.github/workflows/build.yml` 属于上游子模块，只构建 macOS `7zz`，不覆盖 UI，不要依赖或修改它）。
- 签名流程（开发证书/Microsoft Store/企业内部证书）与安装说明；版本号与 `Package.appxmanifest` 保持同步。
- 许可证/署名（7-Zip 为 LGPL + unRAR 限制）。

## 8. 主要风险与对策

| 风险 | 说明 | 对策 |
|---|---|---|
| **宏/头冲突** | 7-Zip 的 `MyWindows.h`、`UTF` 宏、`new` 重载、`min/max` 与 WinRT 头文件（`interface` 宏等）易冲突 | `7zip.Core` 单独静态库，`#define NOMINMAX`，预编译头隔离；Bridge 的 TU 内先包含 7-Zip 头再包含 `winrt/Windows.Foundation.h` |
| **第三方库只读约束** | 修改 `Contrib/7zip` 会导致子模块 dirty、上游升级困难 | 所有适配放 `src/7zip.Core/Bridge/`；确有上游补丁时写入 `patches/` 并记录；CI 检查子模块未变脏 |
| **子模块与构建路径** | 子模块未初始化时相对路径源码不存在；不同机器路径大小写/分隔符差异 | CI 与本地克隆使用 `git submodule update --init --recursive`；统一使用 MSBuild 属性 `$(SevenZipRoot)`；在 `Directory.Build.props` 中校验 `SevenZipRoot` 存在 |
| **MSIX 签名与安装** | 未签名 MSIX 无法安装；开发证书需受信任；企业/商店签名流程不同 | 开发环境使用自签名证书并导入受信任根；CI 用证书 secrets 签名；发布文档写明签名与 `Add-AppxPackage` 步骤 |
| **多可执行文件打包** | 同一 MSIX 需声明多个 `Application` 条目与多个 `AppExecutionAlias`，别名不能冲突；打包工程对 C++/WinRT 项目的支持需验证 | Phase 0 先打通最小打包流程；别名使用 `7zFM`、`7zG`；`.wapproj` 不可行时回退到 MSBuild + `MakeAppx` 脚本 |
| **Win11 新菜单的限制** | 仅 Windows 11 22H2+ 且需要包身份；显示在顶层菜单但受 Explorer 缓存/签名信任影响；每个条目是独立 `IExplorerCommand` 实例；多选与不同文件类型的状态需逐一验证 | 清单用 `desktop5:Verb` + `SurrogateServer` 声明；实机验证各文件类型/多选；不做经典菜单回退；菜单项逻辑集中在 `CommandTable.cpp` 便于测试 |
| **Shell 扩展稳定性** | 进程内 DLL 崩溃会导致 Explorer 异常 | 扩展只做轻量参数组装，耗时的压缩/解压全部在 `7zG.exe`/`7zFM.exe` 进程内完成；异常边界内不抛 C++ 异常；考虑可选的 out-of-proc 代理验证 |
| **MSIX 虚拟化与兼容** | 打包应用的注册表写入与部分路径会被重定向到包私有位置；若误用原版 7-Zip 的注册表路径或 Shell 注册逻辑，会与原版设置/菜单冲突或互相覆盖 | 设置只存 `ApplicationData.LocalSettings`/包内 JSON，不读写 `HKCU\Software\7-Zip`、`HKCU\Software\Classes`；菜单与文件关联仅走 MSIX 清单声明；与原版 7-Zip 可并存安装；文件路径访问为 full-trust，不受影响 |
| **命令行与集成** | MSIX 打包后不能像普通 exe 一样随意被外部按路径调用；右键菜单和文件关联需要稳定的启动方式 | 清单中声明 `AppExecutionAlias` 与文件关联；Shell 扩展通过包安装路径或激活管理器启动包内 exe；`7zG` 开关与原版兼容 |
| **包体积** | self-contained 会把 WASDK 运行时打入 MSIX（约 +50MB） | 初版接受；如需缩减可改 framework-dependent 并要求安装 Windows App Runtime 2.7 |
| **大量条目性能** | 数万条目的目录/归档用 `ObservableCollection` 会卡 | `ItemsRepeater` / 增量虚拟化，仅构造可视项；排序/枚举放后台线程 |
| **回调线程** | 7-Zip 回调来自工作线程，直接改 UI 会崩溃 | 统一经 `DispatcherQueue::TryEnqueue`，ViewModel 状态只在 UI 线程修改 |
| **WASDK C++ 开发体验** | C++/WinRT 写 XAML 绑定比 C# 繁琐 | 多用 `x:Bind`、`IVector`、轻量 ViewModel；必要时使用 `midlrt` 生成的投影 |
| **文件系统语义** | 长路径、junction、AltStream、UNC 路径行为需与 7-Zip 一致 | 复用 `Contrib/7zip/CPP/Windows` 文件层和 `CFSFolder`，不要换成 WinRT `StorageFile` |
| **7-Zip 版本跟踪** | 上游频繁更新（如 26.06），且当前子模块指向 fork `wamaqa/7zip` | Bridge 只依赖稳定的 `IInArchive` / `IOutArchive` 公开接口，不依赖 UI 内部类；升级子模块后跑全量回归；明确 fork 与上游的同步节奏 |

## 9. 已确认决策

1. 语言/投影：**C++/WinRT**
2. 7-Zip 集成方式：**源码静态编入 `7zip.Core`**
3. 打包方式：**MSIX 打包**，self-contained（自包含 WASDK 运行时）
4. Windows App SDK：**最新稳定版 2.7.2**
5. 第一版范围：**7zFM 与 7zG 一起做**
6. **支持 Windows 11 新版右键菜单**（`IExplorerCommand` + MSIX 声明）
7. 设置：**全新设置体系**，只存包内 `ApplicationData.LocalSettings`/包内 JSON；**不读写原版 `HKCU\Software\7-Zip` 与 `HKCU\Software\Classes` 项**，与原版 7-Zip 设置/菜单/文件关联完全隔离、可并存
8. 右键菜单：**仅注册 Windows 11 新菜单**，不做 Windows 10 经典菜单回退