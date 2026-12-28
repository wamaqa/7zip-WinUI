# 开发指南（DEVELOPMENT）

本文面向参与 `7zip-WinUI` 开发与维护的工程师，覆盖环境搭建、仓库结构、构建与测试、架构约定、常用扩展流程、调试技巧与发布流程。更深入的内部原理见 [ARCHITECTURE.md](ARCHITECTURE.md)，Core C++ API 参考见 [CORE_API.md](CORE_API.md)；用户侧安装/签名说明见 [INSTALL.md](INSTALL.md)，7zG 命令行说明见 [CLI.md](CLI.md)，方案与阶段记录见 [../IMPLEMENTATION_PLAN.md](../IMPLEMENTATION_PLAN.md)。

---

## 1. 项目概况

- **目标**：使用 C++/WinRT + WinUI 3 实现 7-Zip 图形界面，交付 `7zFM.exe`（文件管理器）、`7zG.exe`（对话框/进度/命令行宿主）和 `7zipShellExt.dll`（Windows 11 新版右键菜单）。
- **7-Zip 核心**：`Contrib/7zip` 是只读 git 子模块（`https://github.com/wamaqa/7zip`，固定提交 `d3296e3`，版本 26.06），其归档处理器、编解码器、哈希器、`UI/Common` 业务逻辑通过源码静态编入 `7zip.Core.lib`。**禁止修改子模块内任何文件**。
- **打包**：MSIX 打包、self-contained 部署 Windows App SDK 2.7.2；支持 x64 与 arm64，可生成 `.msixbundle`。
- **与原版隔离**：不使用/不写入 `HKCU\Software\7-Zip`、`HKCU\Software\Classes` 等原版路径；设置只存放于包内 `LocalState\settings.json`（或开发运行时回退到 `%LOCALAPPDATA%\SevenZipWinUI\settings.json`）；Shell 集成只通过 `Package.appxmanifest` 声明。

### 技术栈与工具链

| 项 | 版本 / 约定 |
|---|---|
| 语言 | C++20（Core 为 C++17，其余 `stdcpp20`），MSVC |
| 工具集 | VS 2026 → `v145`；VS 2022 → `v143`（由 `Directory.Build.props` 自动选择） |
| Windows SDK | 10.0.26100.0（最低目标 10.0.22621.0） |
| Windows App SDK / WinUI 3 | 2.7.2 |
| C++/WinRT | 3.0.260818.1 |
| 包版本 | `src/7zip.WinUI.Package/Package.appxmanifest` 的 `<Identity Version>`（当前 `1.0.0.0`） |
| 测试框架 | 自带轻量控制台断言（`Check`/`CheckEq`，无外部依赖） |
| 打包 | 独立的 Windows Application Packaging Project `7zip.WinUI.Package`（`src/7zip.WinUI.Package/7zip.WinUI.Package.wapproj`），无打包脚本 |

---

## 2. 环境准备

### 2.1 必备软件

1. Visual Studio 2022 或 2026，安装“使用 C++ 的桌面开发”与 Windows SDK 10.0.26100（WinUI/Windows App SDK 通过 NuGet 还原，无需单独安装工作负载，但 XAML 编译器随 MSBuild 提供）。
2. .NET SDK 10（MSBuild 还原 C++ NuGet `PackageReference` 需要）。
3. Python 3.10+。
4. Windows 11 22H2+（运行与验证 Shell 扩展/右键菜单/文件关联时需要；编译本身在 Windows 10/11 x64 即可）。

### 2.2 拉取代码

```powershell
git clone --recursive <repo-url> 7zip-WinUI
# 已有克隆但子模块为空时：
git submodule update --init --recursive
```

`Directory.Build.props` 中的 `ValidateSevenZipSubmodule` 目标会在构建前检查 `Contrib/7zip/CPP/7zip/7zip.mak` 是否存在，缺失会报错并提示执行子模块初始化命令。

### 2.3 构建入口

使用 “Developer PowerShell for VS” 或显式调用 MSBuild（建议 VS 18 自带 `amd64\MSBuild.exe`）：

```powershell
# x64 Debug
msbuild 7zip.WinUI.sln -t:Restore -p:Configuration=Debug -p:Platform=x64
msbuild 7zip.WinUI.sln -p:Configuration=Debug -p:Platform=x64 -m

# x64 Release
msbuild 7zip.WinUI.sln -t:Restore -p:Configuration=Release -p:Platform=x64
msbuild 7zip.WinUI.sln -p:Configuration=Release -p:Platform=x64 -m

# arm64 Release（交叉编译；首次需 restore arm64 资产）
msbuild 7zip.WinUI.sln -t:Restore -p:Configuration=Release -p:Platform=arm64
msbuild 7zip.WinUI.sln -p:Configuration=Release -p:Platform=arm64 -m
```

> 单独构建某个工程：`msbuild src\7zip.Core\7zip.Core.vcxproj -p:Configuration=Debug -p:Platform=x64 -m`。
> 修改了 `*.vcxproj` 中 `RuntimeIdentifiers`/`PackageReference` 后需要重新执行 `-t:Restore`。

### 2.4 输出目录

所有产物留在各自工程目录内（`Directory.Build.props` 统一设置）：

```
src/<Project>/bin/<Platform>/<Configuration>/   # exe/dll/lib/pdb
src/<Project>/obj/<Platform>/<Configuration>/   # 中间产物与 C++/WinRT 生成文件
tests/<Tests>/bin/<Platform>/<Configuration>/   # 测试可执行文件
artifacts/msix/                                 # MSIX/msixbundle 与布局目录（已 gitignore）
```

---

## 3. 仓库导航

```
7zip.WinUI.sln                 解决方案（Core/UI/Fm/Gui/ShellExt + 两个测试工程；x64/arm64）
Directory.Build.props          工具集/版本/输出目录/子模块校验
README.md                      项目说明与快速开始
IMPLEMENTATION_PLAN.md         设计决策与 Phase 0–6 实施记录
THIRD-PARTY-NOTICES.md         第三方声明（7-Zip LGPL + unRAR 等）
docs/                          本文档、架构、Core API、安装/签名、CLI、许可证副本
build/
  gen_sevenzip_sources.py      从 7-Zip makefile 生成源文件清单与注册 TU
src/7zip.Core/
  CoreApi.h                    公共 C++ API（无 7-Zip/WinRT 头依赖）
  SevenZipSources.props        自动生成：编译进静态库的 7-Zip 源文件清单
  Generated/SevenZipRegistrations.cpp  自动生成：注册单元（勿手改）
  Bridge/
    BridgeInternal.h           内部 7-Zip 桥接头（仅 Bridge .cpp 包含）
    CoreCodecs.cpp             全局 CCodecs 单例、CRC 表初始化、错误格式化
    CoreApi.cpp                版本与 Crc32 冒烟
    CoreList.cpp               目录枚举/驱动器/归档列表
    CoreExtract.cpp            解压与测试（Extract + 回调桥）
    CoreUpdate.cpp             新建/添加/更新/删除/重命名（UpdateArchive + 回调桥）
    CoreHash.cpp               哈希计算（HashCalc 回调桥）
    CoreBench.cpp              基准测试（Bench 回调桥）
    CoreCommandLine.cpp        7zG 兼容命令行解析
    CoreGuids.cpp              7-Zip COM IID 定义与 g_hInstance
src/7zip.UI/                   共享纯 C++ 服务（不依赖 WinRT）
  Settings.*                   settings.json 读写与规范化
  Localization.*               中英文 UI 字符串表
  CompressSettings.*           格式表、压缩设置→Core 属性映射、大小/高级参数解析
  Formatting.*                 大小/时间/属性/CRC/百分比格式化
  PathUtil.*                   路径拆分/拼接/过滤器
  NavigationHistory.h          前进/后退历史模板
  ExtractService.* / UpdateService.*  后台线程执行 Core 解压/更新
  TaskbarProgress.*            ITaskbarList3 封装
  AppInfo.*                    关于文本
src/7zip.WinUI.Fm/             7zFM（WinUI 3，见 §6）
src/7zip.WinUI.Gui/            7zG（WinUI 3，见 §7）
src/7zip.ShellExt/             Shell 扩展（见 §8）
  CommandTable.*               纯逻辑命令表（可单测）
  ExplorerCommand.cpp          COM 实现、IShellItemArray 解析、进程启动
src/7zip.WinUI.Package/        Windows Application Packaging Project（wapproj）、Package.appxmanifest 与 Assets
tests/7zip.Core.Tests/         Core + UI 服务测试（195 项断言）
tests/7zip.ShellExt.Tests/     命令表 + 加载真实 DLL 的 COM 测试（128 项断言）
```

---

## 4. 分层与模块约定

```
7zFM / 7zG（WinUI 3 XAML + C++/WinRT）
        │  调用
        ▼
7zip.UI（纯 C++ 共享服务：设置/本地化/格式化/后台任务/任务栏）
        │  调用
        ▼
7zip.Core（CoreApi.h；内部 Bridge 调用 Contrib/7zip 的 UI/Common 与静态编入的 7-Zip 源码）
```

### 4.1 `7zip.Core`

- 对外只暴露 `SevenZip::Core` 命名空间的纯 C++ 类型（`std::wstring`/`std::vector`/`std::function`），不暴露 7-Zip 或 WinRT 类型，方便被 UI 与测试引用。
- Bridge `.cpp` 内部包含 `BridgeInternal.h` 与 7-Zip 头；**std 头必须放在 7-Zip 头之前**（避免 Windows/7-Zip 宏污染标准库）。
- 编译设置：`/utf-8`，`NOMINMAX`，`Z7_WIN32`，禁用 RTTI，`/EHa`（异步异常），关闭语言扩展一致性（`ConformanceMode=false`），C++17；MSVC 特定告警已禁用。
- 所有入口都应保证不向调用方抛异常（内部 `try/catch (...)` 并转换为 `exitCode=2` 与 `errorMessage`）。
- **UI 线程禁止同步调用** `Core::ListArchive/ExtractArchive/UpdateArchive/ComputeHashes/RunBenchmark`（会阻塞界面）。列表打开可通过协程切后台线程，耗时操作统一用 `UI::ExtractService`/`UI::UpdateService` 或自建 `std::thread`。

### 4.2 `7zip.UI`

- 纯 C++（无 WinRT 头），可被两个 WinUI 可执行文件链接，也可被 `7zip.Core.Tests` 直接测试。
- 不持有 UI 控件；只提供算法/模型/OS 封装。
- 需要 UI 线程交互的回调（密码、覆盖确认）由 exe 提供阻塞桥接函数（见 §6.3）。

### 4.3 `7zFM` / `7zG`（XAML 工程）

- C++/WinRT + XAML，`WindowsPackageType=None` + `WindowsAppSDKSelfContained=true`（开发时可直接运行 exe；交付通过 MSIX 打包）。
- `LanguageStandard=stdcpp20`，`/utf-8 /bigobj`。
- 预编译头 `pch.h` 汇总 Windows/WinRT 头；**不要**在 `pch.h` 中包含 7-Zip 头。
- XAML 中 `x:Name` 控件由生成代码提供同名访问器（`FileList()`、`SettingsOverlay()` 等）。
- 新增运行时数据类（如 `FileItem`）时：在 `Project.idl` 声明，在 `*.h` 继承 `XxxT<Xxx>` 并实现属性方法，在 `*.cpp` 包含 `Xxx.g.cpp` 并加入 `.vcxproj`（参考 `FileItem.h/.cpp`）。
- 协程中使用 `Microsoft::UI::Dispatching::DispatcherQueue` 恢复 UI 上下文时没有现成的 `resume_foreground`，FM 中提供了 `ResumeOnQueue` 等待器（见 `MainWindow.xaml.cpp`）；后台线程回到 UI 的常规做法是 `dispatcher.TryEnqueue([...]{ ... })` 并通过 `m_alive` 原子标志防止窗口关闭后访问悬空 `this`。

---

## 5. Core 开发要点

### 5.1 全局初始化与静态注册（最容易踩坑）

`Contrib/7zip` 的归档/编解码器/哈希器通过静态初始化器调用 `RegisterArc`/`RegisterCodec`/`RegisterHasher`。静态库默认会丢弃“没有被符号引用”的目标文件，因此：

1. `build/gen_sevenzip_sources.py` 解析 `Contrib/7zip` 的 makefile 清单，生成：
   - `SevenZipSources.props`：编入 `7zip.Core.lib` 的普通源文件；
   - `Generated/SevenZipRegistrations.cpp`：把所有 `*Register.cpp` 及带内联 `REGISTER_ARC_/REGISTER_CODEC_/REGISTER_FILTER_/REGISTER_HASHER` 的源文件包含进同一个 TU，并导出锚点 `SevenZipCore_LinkRegistrations()`。
2. `Bridge/CoreCodecs.cpp` 的 `Internal::GetCodecs()` 在首次调用时：
   - 调用 `SevenZipCore_LinkRegistrations()` 强制链接注册 TU；
   - 调用 `CrcGenerateTable()` 与 `Crc64GenerateTable()`（7-Zip 可执行程序原本在入口处初始化，库宿主必须自行初始化，否则 ZIP 写入 CRC 会变成 `0xFFFFFFFF`、哈希校验失败）；
   - `new CCodecs()` 并 `Load()`，进程生命周期内单例复用。
3. 生成 TU 对每个注册单元应用宏重命名（`rename_names`，如 `g_ArcInfo`、`CRegisterArc`、`CreateArc`、`g_HasherInfo` 等），并自动 `#undef` 该文件定义的宏（部分处理器定义了 `Get16/Get32` 等宏且未清理）；若新增源文件导致静态名冲突，在生成器的 `rename_names` 或 `static ... (Get\w+)` 规则中补充。

**禁止手改** `SevenZipSources.props` 与 `Generated/SevenZipRegistrations.cpp`；需要调整源文件集合或下载更新子模块后，重新运行：

```powershell
python build\gen_sevenzip_sources.py
```

`Bridge/CoreGuids.cpp` 是唯一包含 `Common/MyInitGuid.h` 的 TU，负责发出 7-Zip 接口 IID 定义，并定义 7-Zip `Windows/DLL.cpp` 需要的全局 `g_hInstance`。`CoreBench.cpp` 定义了 `Bench.cpp` 引用的全局 `g_LargePagesMode`。新增 7-Zip 模块若引用其他全局符号，注意在 Bridge 中补齐定义（参考链接错误）。

### 5.2 回调查询与线程模型

- Core 的所有函数是同步的，在**调用线程**执行并在该线程触发回调。
- 回调类型（`PasswordCallback`、`isCanceled`、`onProgress`、`onMessage`、`onEntry`、`onLogLine`）：
  - `isCanceled()`：被频繁轮询，返回 `true` 后核心通过 `E_ABORT` 退出，结果 `canceled=true`、`exitCode=255`；取消不会回滚已写入文件/已修改归档。
  - `getPassword(password, previousFailed)`：同步阻塞回调；返回 `false` 表示取消。`previousFailed=true` 表示上一次尝试失败（可用于提示重试）。
  - `onProgress` / `onMessage` / `onEntry` / `onLogLine`：核心已做节流（解压/更新/哈希约 50 ms，基准约 100 ms），但仍从工作线程触发。UI 层必须先 `TryEnqueue` 到 UI 线程，不要直接操作控件；耗时处理放在回调内也会拖慢核心进度。
- `ExtractArchive` / `UpdateArchive` 返回 `ok`、`canceled`、`exitCode`、`errorMessage` 与统计字段。退出码约定：`0` 成功、`1` 完成但有警告/非致命错误、`2` 致命错误、`7` 用户错误（参数/输入非法）、`255` 用户取消。`ok` 仅在无错误时为 `true`；`canceled=true` 时 `ok=false`。

### 5.3 命令行解析

`ParseCommandLine(args)` 模拟 7zG 语法：命令为第一个非开关参数，归档路径为第二个（`b`/`h` 不需要归档），其余为条目/重命名对。支持的开关见 [CLI.md](CLI.md)。新增开关时同步更新：
1. `CoreApi.h` 中 `ParsedCommandLine` 字段；
2. `Bridge/CoreCommandLine.cpp` 的 switch 分支与 `-m` 属性解析；
3. `tests/7zip.Core.Tests/test.cpp` 的 CLI 断言；
4. `docs/CLI.md`。

### 5.4 扩展 Core 功能（配方）

1. 在 `CoreApi.h` 声明输入/输出结构体与函数（只使用标准 C++ 类型）。
2. 在 `Bridge/` 新建或修改 `.cpp`：先包含标准头与 `BridgeInternal.h`，调用 `Internal::GetCodecs()` 获取 `CCodecs*`，用 7-Zip 既有类完成业务（如 `CArchiveLink`、`Extract`、`UpdateArchive`、`HashCalc`、`Bench`）。
3. 把新 `.cpp`/`.h` 加入 `src/7zip.Core/7zip.Core.vcxproj`（所有平台通用条目，无需按架构区分）。
4. 在 `tests/7zip.Core.Tests/test.cpp` 增加覆盖成功/错误/取消/边界的断言。
5. 若新增 7-Zip 外部依赖，检查是否需要补充全局符号定义或初始化（CRC 表、IID、`g_hInstance`、`g_LargePagesMode` 等）。

---

## 6. 7zFM 开发指南

`src/7zip.WinUI.Fm/MainWindow.xaml(.h/.cpp)` 是主要实现（约 3.4k 行 cpp）。核心状态与方法：

- **位置与列表**：`Location { path, isArchive, innerPath }`；`RawEntry` 表示本地或归档条目；`m_entries` 是当前目录/归档子目录的原始条目，`RebuildView()` 负责排序/过滤/隐藏文件过滤并生成 `FileItem` 集合。归档内导航会从 `m_archiveListing` 中按前缀筛选并补全隐式目录。
- **导航**：`NavigateLocal`、`LoadArchiveInner`、`NavigateArchiveInner`、`OpenArchiveAsync`（协程，后台 `ListArchive`，成功后写入最近文件与跳转列表）、`m_history`（`NavigationHistory<Location>`）。
- **覆盖层（Overlay）**：`ProgressOverlay`、`PasswordOverlay`、`OverwriteOverlay`、`InfoOverlay`、`InputOverlay`、`CompressOverlay`、`SettingsOverlay`。所有覆盖层都定义在同一 `RootGrid` 中，通过 `Visibility` 显示/隐藏；后声明的覆盖层位于上层。避免使用嵌套 `ContentDialog`。
- **后台任务与阻塞提示**：
  - `UI::ExtractService` / `UI::UpdateService` 在线程中调用 Core，回调通过 `m_dispatcher.TryEnqueue` 回到 UI，并用 `m_alive` 判断窗口是否仍存活。
  - 工作线程需要密码或覆盖确认时调用 `PromptPasswordBlocking` / `PromptOverwriteBlocking`：创建 `std::promise/future`，`TryEnqueue` 弹出覆盖层，等待 UI 线程点击按钮后 `set_value`。UI 线程此时未被阻塞（协程已让出），所以不会死锁。**不要在 UI 线程调用这些阻塞函数**。
  - 关闭窗口时 `OnClosed` 会先解析所有待决提示、取消并 `Wait()` 所有后台服务、置 `m_alive=false`，避免回调访问已销毁对象。
- **提取/更新入口**：`StartExtraction(items, outputDir, testMode)`、`StartExtractionFrom(archivePath, ...)`、`StartUpdate(request, reloadArchiveAfter)`；进度更新同步到进度覆盖层与任务栏（`m_taskbar`）。
- **剪贴板**：`m_clipboard` 保存本地/归档条目与 cut 标志；支持本地复制/剪切/粘贴、归档条目粘贴到本地解压、本地条目粘贴/剪切入归档。
- **设置/主题/本地化**：
  - `LoadSettings`/`SaveSettings` 读写 `settings.json`（`ResolveSettingsFilePath()`：优先 `ApplicationData.Current().LocalFolder()`，未打包开发运行时回退 `%LOCALAPPDATA%\SevenZipWinUI`）；正常关闭（含 `WM_CLOSE`）与设置/压缩/最近文件变化时保存。
  - `ApplyTheme` 设置 `RootGrid().RequestedTheme`；`ApplyBackdrop` 设置 `MicaBackdrop`；根 Grid 背景为 `Transparent` 以透出 Mica。
  - `ApplyLanguage` 统一更新所有已命名控件的 `Text`/`ToolTip`/占位符/`AutomationProperties.Name` 与下拉项；新增可见文案时请在此登记，并在 `Localization.h/.cpp` 填充中英文。
  - 压缩默认值来自 `m_settings.compressFormat/compressLevel/...`，确认压缩后在 `OnCompressOkClick` 回写并保存。

### 6.1 新增界面文案/本地化

1. 在 `src/7zip.UI/Localization.h` 的 `UiString` 枚举中加项（注意保持已有项不变，避免表错位）。
2. 在 `Localization.cpp` 的 `switch` 中同时提供中英文（`zh ? ... : ...`）。
3. XAML 控件添加 `x:Name`，在 `ApplyLanguage`（或 `ApplyLanguageToCompressDialog`）里赋值。
4. 若为动态文案，使用 `UI::GetUiString(id, m_uiLanguage)`；若含格式参数（如 `FormatCount`），在代码中拼接本地化单位。

### 6.2 新增设置项

1. 在 `UI::AppSettings` 加字段并给默认值；在 `NormalizeSettings` 做范围校验；在 `SerializeSettings`/`DeserializeSettings` 加入键名（保持向后兼容：缺失键使用默认值）。
2. FM `OnSettingsClick` 打开时回填控件，`OnSettingsOkClick` 读取并 `ApplySettingsToUi()` + `SaveSettings()`。
3. 在 `tests/7zip.Core.Tests/test.cpp` 的设置往返用例中增加断言。

### 6.3 调试技巧

- 最快的反馈路径是 `7zip.Core.Tests`（秒级运行，覆盖 Core 行为）。
- UI 启动冒烟：`.\src\7zip.WinUI.Fm\bin\x64\Debug\7zFM.exe --open <目录或归档>`；可传位置参数验证文件关联路径。
- 运行目录就是 exe 所在目录，Windows App SDK 运行时 DLL 已复制到输出目录；从其他目录手动拷贝 exe 会因缺少运行时/资源失败。
- `OnClosed` 中保存设置/等待线程；若关闭时卡住，检查是否有工作线程阻塞在提示回调上且未在 `OnClosed` 中被解析。
- 可用 `OutputDebugString`/IDE 断点；XAML 加载异常在 Debug 下会由 `UnhandledException` 触发断点。

---

## 7. 7zG 开发指南

- 入口：构造函数中 `RunFromCommandLine()` 解析 `GetCommandLineW()`，分派到：
  - 提取/测试：`StartOperation(Core::ExtractRequest, testMode)` → `UI::ExtractService`；
  - 更新组：`StartUpdateOperation(Core::UpdateRequest)` → `UI::UpdateService`；
  - 辅助：`StartHash(Core::HashRequest)`、`StartBenchmark(Core::BenchmarkRequest)`（独立工作线程 `m_auxThread` + `m_auxCancel`，共享 `AuxMode` 状态）。
- 结果展示：`ProgressBar`、`CurrentItemText`、`StatusText`、`MessageText`（错误/提示，红色可滚动）、`OutputText`（哈希/基准日志，等宽字体）。完成后保持窗口打开，提供“打开文件夹/关闭”；`Escape` 取消操作或关闭完成窗口。
- 提示覆盖层与 FM 同构（`PasswordPromptRequest` / `OverwritePromptRequest` + `future`）；`PromptPasswordBlocking` 同样只能在非 UI 线程调用。
- 共享设置：读取同一 `settings.json`（主题、语言、默认哈希算法；`h` 未提供 `-scrc` 时使用 `m_settings.hashMethods`），并在处理现有归档时写入最近文件。
- 新增支持的命令：
  1. `CoreApi.h` 的 `CommandType` 与 `ParseCommandLine`；
  2. `RunFromCommandLine` 中构造请求并启动对应服务；
  3. 添加/复用结果与进度 UI、任务栏进度与通知；
  4. 在 `docs/CLI.md` 与测试中补充。

---

## 8. Shell 扩展（7zipShellExt）开发指南

### 8.1 结构

- **CommandTable.h/.cpp（纯 C++，无 COM/WinRT 依赖，直接被测试工程编译）**
  - `CommandId`：Root、OpenArchive、OpenAsGroup + OpenAsAll/Hash/HashExtract/7z/Zip/Cab/Rar、ExtractFiles、ExtractHere、ExtractToFolder、TestArchive、Separator1、AddToArchive、Compress7z、CompressZip、Separator2、HashGroup、HashCRC32/64/XXH64/MD5/SHA1/SHA256/SHA384/SHA512/SHA3_256/BLAKE2sp/All、Separator3、HashGenerateSHA256、HashTestArchive。
  - `SelectionInfo` 根据 `MenuItemInfo`（路径、是否目录、是否文件系统、是否驱动器）计算 `AllEligible/AllFiles/AllArchives/SingleArchive/SingleOpenable/ParentDirectory/BaseName/HashBaseName`。
  - `GetTitle/GetToolTip`（中英文由 `Language` 决定）、`GetState`（Enabled/Hidden）、`HasSubCommands`、`IsSeparator`、`GetSubCommands`。
  - `BuildInvocations(id, selection, itemListFile = {})` 返回 `{executable, arguments}` 列表（批量解压/测试对每个归档各生成一个 7zG 调用；`itemListFile` 非空时 `a`/`h`/哈希生成改用 `-i@<list>` 传参），并用 `QuoteArgument` 按 `CommandLineToArgvW` 规则转义。
  - 辅助：`IsArchivePath`（原版排除表启发式：不在 `kExtractExcludeExtensions` 即归档候选）、`GetExtractFolderName`（原版 `GetSubFolderNameForExtract`：`.tar.gz`→保留 `.tar`、`.zip.001`→去两段、`.rar` part 分卷、无扩展名补 `~`）、`GetArchiveTargetPath`/`GetHashTargetPath`（原版 `CreateArchiveName` 冲突命名 `name_2`）、`QuoteArgument`。
- **ExplorerCommand.cpp（COM 层）**
  - `ExplorerCommand` 实现 `IExplorerCommand`；`ExplorerCommandEnumerator` 实现 `IEnumExplorerCommand`（`Next/Skip/Reset/Clone`）。
  - 根对象由 `DllGetClassObject(CLSID_SevenZipShellExt)` 工厂创建；子命令由 `EnumSubCommands` 内部创建同类型对象并携带 `CommandId`。
  - `GetCanonicalName`：根为 `{8A2C9F5B-1E6D-4B3F-9C2D-7A4B6C8D9E01}`，子命令派生为相同 GUID 且 `Data4[6]=0x5E`、`Data4[7]=CommandId`（因此 `CommandId` 必须保持 < 256）。
  - `LoadSelection(IShellItemArray*)` 将 Shell 项转换为 `MenuItemInfo`（`SIGDN_FILESYSPATH` + `GetAttributes(SFGAO_FOLDER|SFGAO_FILESYSTEM)`，本地存在的路径再用 `GetFileAttributesW` 判定是否目录，并按路径识别驱动器根）。
  - 图标：`FM\..\Assets\7zip.ico`（或 `FM\Assets\7zip.ico`），找不到图标时 `GetIcon` 返回 `S_OK` + 分配的空字符串（不能返回 `S_FALSE`/空指针）。
  - 启动：`ResolveExecutable` 在 DLL 所在目录解析 `7zFM.exe` 与 `..\Gui\7zG.exe`，通过 `ShellExecuteExW`（`SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC | SEE_MASK_NOCLOSEPROCESS`）启动；未找到时回退到清单声明的执行别名。所有 COM 方法带 `try/catch` 返回 `E_FAIL`。
  - 列表文件：`Invoke` 发现 item 路径总长 > 8000 时写临时 UTF-16LE 列表文件（BOM 开头），以 `-i@<file>` 重建命令；工作线程等待子进程结束（最多 60 秒）后删除列表文件。
- **清单与注册**：`Package.appxmanifest` 中 `com:SurrogateServer` 注册 `FM\7zipShellExt.dll`（STA），`desktop4:windows.fileExplorerContextMenus` 下只声明 `desktop5:ItemType` `*` 与 `Directory`（`*` 已覆盖所有文件；不要再并列声明 `.zip`/`.7z` 等扩展名，否则同一文件命中多个 ItemType，资源管理器会显示两个 “7zip-WinUI” 子菜单）。不写经典注册表项。
- **zip 的文件夹标志**：资源管理器会把可浏览的归档文件（如 `.zip`）标记为 `SFGAO_FOLDER`；`LoadSelection` 对存在的本地路径改用 `GetFileAttributesW` 的 `FILE_ATTRIBUTE_DIRECTORY` 判定是否目录，虚拟项才回退到 `SFGAO_FOLDER`，否则 zip 的打开/解压/测试项会被当成文件夹而隐藏。

### 8.2 新增菜单命令的步骤

1. 在 `CommandTable.h` 增加 `CommandId`，在 `GetSubCommands` 中加入层级位置。
2. 在 `GetTitle`/`GetToolTip`（中英文）、`GetState`、`BuildInvocations` 中实现逻辑；新可执行文件只需返回文件名与参数，路径解析由 COM 层负责（必要时扩展 `ResolveExecutable`）。
3. 在 `tests/7zip.ShellExt.Tests/test.cpp` 更新子命令数量/顺序断言、状态/标题断言与 `BuildInvocations` 精确参数断言；如变更 COM 行为补充对应断言。
4. 菜单对所有文件生效（`ItemType Type="*"`）；只有需要区分目录/非文件系统项时才扩展清单，不要为具体扩展名重复声明 ItemType。归档候选的判定表在 `CommandTable.cpp` 的 `kExtractExcludeExtensions`。

### 8.3 ShellExt 测试注意事项

- 测试工程直接编译 `CommandTable.cpp`，并通过 `LoadLibraryW` 加载 `src\7zip.ShellExt\bin\x64\<Debug|Release>\7zipShellExt.dll`，用 `GetProcAddress("DllGetClassObject")` 创建根命令。
- 使用 `MockShellItem` / `MockShellItemArray`（WRL `RuntimeClass`）模拟 `IShellItemArray`。
- 测试结束不要 `FreeLibrary`（仍有 COM 包装器对象存活会崩溃）；进程退出自然释放。
- 调用 `IEnumExplorerCommand::Next(celt, rgelt, &fetched)` 时 `rgelt` 必须能容纳 `celt` 个 `IExplorerCommand*`（否则栈越界）。

---

## 9. 测试

### 9.1 运行

```powershell
# 在仓库根目录
.\tests\7zip.Core.Tests\bin\x64\Debug\7zip.Core.Tests.exe
.\tests\7zip.ShellExt.Tests\bin\x64\Debug\7zip.ShellExt.Tests.exe
# Release 同理将 Debug 换成 Release
```

测试通过输出 `OK: ...`，失败输出 `FAIL: ...` 并以非零退出码结束（最终一行 `All Core tests passed.` / `All ShellExt tests passed.`）。当前断言数约 Core 240 项、ShellExt 190 项（以实际运行输出为准）。

### 9.2 覆盖范围

- **Core.Tests**（`tests/7zip.Core.Tests/test.cpp`）：版本/CRC32；命令行解析（全部开关与错误，含 `-ad`/`-spe`/`-saa`/`-sae`/`-i@` 列表文件/`-thash`）；驱动器/目录枚举；ZIP 夹具（自建存储/Deflate 压缩包）列表与解压、CRC 错误、取消、覆盖模式（Skip/Ask/YesToAll/Cancel）、条目/文件夹过滤、平铺模式、测试模式；创建 7z/zip、添加、更新、重命名文件/文件夹、删除/通配符删除、移动、zip AES、7z 头加密、分卷、校验错误；哈希归档（`a -thash` 生成 `.sha256`、`t -thash` 校验/篡改失败、`ListArchive(..., "hash")`）；`-o<dir>\*` 归档名替换与 `-spe` 消除重复根目录；哈希（已知向量 CRC32/CRC64/MD5/SHA1/SHA256、XXH64/BLAKE2sp 存在性、目录递归、汇总语义、错误/取消/空输入）；Benchmark（Deflate:x1 条目/日志/取消）；UI 服务（格式化、路径、压缩设置映射、大小/高级参数解析、Settings JSON 往返/损坏容错/规范化/最近文件/文件读写、Localization）。
- **ShellExt.Tests**：命令表纯逻辑（排除表归档判定、`CreateArchiveName` 冲突命名与哈希命名、提取子目录名、选择规则、中英文标题、全部 Invocation 参数、`-i@` 列表文件参数、转义、隐藏命令）；真实 DLL 的 COM 行为（类工厂、未知 CLSID、12 个根子命令、OpenAs 子菜单 7 项、哈希子菜单 14 项、分隔符、状态/标题、规范 GUID、`Skip/Reset/Clone`、`Invoke` 防护）。

### 9.3 新增测试

- 在相应测试 `main()` 中按现有 `Check(cond, L"描述")` / `CheckEq(actual, expected, L"描述")` 追加；测试夹具使用 `root = root()/TempRoot()`（带进程号，结束时 `DeleteTree` 清理）。
- Core 测试中 `Crc32()` 会初始化 CRC 表；GUI 路径不调用 `Crc32()`，因此 `GetCodecs()` 中显式初始化两张 CRC 表，不要在测试里依赖未初始化状态。
- ShellExt 测试加载的 DLL 路径基于测试 exe 所在目录向上 5 级推导仓库根；保持 `tests/7zip.ShellExt.Tests/bin/x64/<Debug|Release>` 目录布局不变。

---

## 10. 打包、版本与发布

详见 [INSTALL.md](INSTALL.md)，开发相关要点：

- 打包方式：由独立的 Windows Application Packaging Project `7zip.WinUI.Package`（`src/7zip.WinUI.Package/7zip.WinUI.Package.wapproj`）完成，**不再使用打包脚本**。`7zip.WinUI.Fm`/`7zip.WinUI.Gui` 保持 `WindowsPackageType=None`（VS 中可直接启动调试）；WAP 通过 `GenerateAppxPackageOnBuild=true`、`EntryPointExe=FM\7zFM.exe`、`AppxManifest=Package.appxmanifest` 等项目设置驱动打包，内部目标 `_BuildSevenZipApps` 构建三个应用工程，`_AddSevenZipAppPayload` 以 `Content/Link` 将 `FM\`、`Gui\` 负载加入包，`_AddSevenZipAppPriPayload` 补回各应用自己的 PRI。
- 修改版本：编辑 `src/7zip.WinUI.Package/Package.appxmanifest` 的 `<Identity Version>`（当前 `1.0.0.0`）；`ProcessorArchitecture` 由 WAP 按构建平台自动写入生成的 `AppxManifest.xml`。
- 资源：`src/7zip.WinUI.Package/Assets` 下的 Logo 与 `7zip.ico` 由主方案 `docs/logo-candidates/big7/03-zipper-w7z.svg` 导出（脚本 `docs/logo-candidates/big7/export_msix_icons.py`，需要 Chrome/Edge + Pillow）；也可直接替换/编辑其中的 PNG 与 ICO。WAP 工程以 `Assets\*.png` 通配包含全部 Logo 与 `scale-*` / `targetsize-*` 变体。**包内刻意不含包根 `resources.pri`**（`_DropSevenZipPackagePri` 丢弃打包管线自带的那个）：实测即使额外放入一个只索引 `Assets\` 的根 `resources.pri`，`7zFM.exe` 也会在 `Microsoft.UI.Xaml.dll` 启动崩溃（`0xc000027b`）；因此 `scale-*` / `targetsize-*` 变体目前仅随包携带，清单直接引用的基础文件（`Square150x150Logo.png`、`Square44x44Logo.png`、`StoreLogo.png`、`Wide310x150Logo.png`）是实际生效的开始菜单 / 任务栏图标。
- 打包（构建即打包）：
  ```powershell
  msbuild 7zip.WinUI.sln -p:Configuration=Release -p:Platform=x64 -m
  msbuild 7zip.WinUI.sln -p:Configuration=Release -p:Platform=arm64 -m
  msbuild src\7zip.WinUI.Package\7zip.WinUI.Package.wapproj -p:Configuration=Release -p:Platform=x64 -p:AppxBundle=Always -m
  ```
  产物位于 `artifacts\msix\`：`7zip.WinUI.Package_<版本>_x64_Test\7zip.WinUI.Package_<版本>_x64.msix`、`..._arm64_Test\..._arm64.msix`、`7zip.WinUI.Package_<版本>_Test\7zip.WinUI.Package_<版本>_x64_arm64.msixbundle`。
- 包内容：`FM\7zFM.exe`（主应用）、`FM\7zipShellExt.dll`、`Gui\7zG.exe`、各应用自己的 `*.pri`/XBF、`Assets\*.png|7zip.ico`、`Notices\`（第三方声明与许可证副本）；WAP 生成的包根 `resources.pri` 由 `_DropSevenZipPackagePri` 丢弃（与各应用 PRI 冲突会导致 XAML 启动崩溃）。
- 签名：通过 MSBuild/项目属性 `-p:PackageCertificateKeyFile=... -p:PackageCertificatePassword=...`（或 `-p:AppxPackageSigningEnabled=true -p:PackageCertificateThumbprint=<SHA1>`、`-p:AppxPackageSigningTimestampServerUrl=...`）；本地开发证书用 PowerShell `New-SelfSignedCertificate` 手动生成并信任，命令见 [INSTALL.md](INSTALL.md)。
- CI（[.github/workflows/winui-build.yml](../.github/workflows/winui-build.yml)）：`build-x64`（Debug/Release 构建与测试、随构建生成 Debug/Release x64 MSIX）、`build-arm64`（Release arm64 构建与打包）、`bundle`（以 `AppxBundle=Always` 重新构建生成双架构 `.msixbundle`），并在配置对应 secrets 时于构建前设置证书环境变量自动签名；每个 job 检查 `Contrib/7zip` 子模块未被修改。

---

## 11. 代码约定与检查清单

- **子模块只读**：不修改 `Contrib/7zip`；需要调整 7-Zip 编译集合时改生成器并重新生成；若确需补丁，按方案放入 `patches/*.patch` 并记录原因。
- **命名空间**：本仓库代码使用 `SevenZip::Core`、`SevenZip::UI`、`SevenZip::ShellExt` / `SevenZip::Fm`、`SevenZip::Gui`（XAML 运行时类位于 `winrt::SevenZip::*`）。C++/WinRT 代码中引用全局命名空间用 `::SevenZip::` 或头文件中的 `Core`/`UI` 别名，避免在 `winrt::SevenZip::...` 内误解析。
- **异常边界**：Core 公开函数、ShellExt COM 方法不得向外抛异常；线程回调外层均有 `try/catch`。
- **字符串/路径**：统一使用 `std::wstring`；路径分隔符 `\`；`Formatting`/`PathUtil` 提供展示与路径工具，避免在 UI 中重复实现。
- **本地化**：新增静态文案同时补齐 `Localization.h/.cpp` 与 `ApplyLanguage`；7zG 关键提示同理。中文注释/文档可用于说明，但源码标识符使用英文。
- **XAML**：新增可本地化/需编程访问的控件必须命名；覆盖层放在 `RootGrid` 内便于统一管理；避免阻塞 UI 线程。
- **测试**：任何 Core/命令表改动都需在对应测试工程补断言；修复 Bug 先写能复现的断言再做红-绿验证。
- **提交前自检**：
  1. `msbuild 7zip.WinUI.sln -p:Configuration=Debug -p:Platform=x64 -m` 与 `Release x64`（如涉及跨架构）构建通过；
  2. 运行两个测试可执行文件全部通过；
  3. `git -C Contrib/7zip status --short` 为空；
  4. 如改动打包/清单：`msbuild 7zip.WinUI.sln -p:Configuration=Release -p:Platform=x64 -m` 成功生成 MSIX；
  5. 如改动界面：用 `7zFM.exe --open ...`、`7zG.exe x/t/a/h/b ...` 做基本冒烟；
  6. 文档（`docs/CLI.md`、本文档、`README.md`）与实现保持同步。

---

## 12. 常见问题排查

| 现象 | 可能原因与处理 |
|---|---|
| 构建报 `7-Zip submodule not found` | 未初始化子模块：`git submodule update --init --recursive`。 |
| 静态库链接后无法识别压缩格式 / 哈希器缺失 | 新增的注册源未进入 `Generated/SevenZipRegistrations.cpp`；运行 `python build\gen_sevenzip_sources.py` 重新生成并重建。注意生成器对 `*Register.cpp` 与内联 `REGISTER_ARC_/REGISTER_CODEC_/REGISTER_FILTER_/REGISTER_HASHER` 的识别规则。 |
| 生成的 ZIP CRC 全为 `0xFFFFFFFF` 或哈希/解压 CRC 失败 | 初始化顺序问题：确认走 `Internal::GetCodecs()`（会调用 `CrcGenerateTable`/`Crc64GenerateTable`）；不要在 `GetCodecs()` 之前直接调用 7-Zip 处理器。 |
| 链接缺少 `g_hInstance` / `g_LargePagesMode` / `IID_*` | 分别由 `CoreGuids.cpp`、`CoreBench.cpp`、`CoreGuids.cpp` 提供；新增 7-Zip 源码若引用其他全局，按同样模式在 Bridge 补齐。 |
| `win10-arm64` 不在 RuntimeIdentifier 列表 | 运行 `msbuild 7zip.WinUI.sln -t:Restore -p:Configuration=Release -p:Platform=arm64`；确认 FM/Gui 的 `RuntimeIdentifiers` 为 `win10-x64;win10-arm64`。 |
| 覆盖提示/密码提示卡死 | 工作线程调用阻塞提示时 UI 线程必须空闲；不要在 UI 线程直接调用 `Core::ExtractArchive/UpdateArchive` 或 `PromptPasswordBlocking`。 |
| UI 关闭时崩溃/卡住 | 检查 `OnClosed` 是否取消并等待所有服务、解析待决提示、置 `m_alive=false`；回调入队 lambda 必须先检查 `m_alive`。 |
| ShellExt 测试进程挂起/崩溃 | 测试中不要 `FreeLibrary` 仍在使用的 DLL；`Next` 调用传入的数组容量必须 ≥ `celt`；测试按 `_DEBUG` 选择 Debug/Release DLL 目录（Release 工程未定义 `NDEBUG`）。 |
| Explorer 右键（7zip-WinUI 子菜单）卡死/崩溃 | `GetTitle/GetToolTip/GetIcon` 返回 `S_FALSE`/`S_OK` 时输出字符串必须非空指针（空串也要 `SHStrDupW` 分配），否则 Windows.UI.FileExplorer 会对 `nullptr` 调 `wcslen`（崩溃偏移 0x8043）；`DllCanUnloadNow` 必须在所有 COM 对象释放后才返回 `S_OK`；`Invoke` 不要在调用线程同步 `ShellExecuteEx`。详见 [ARCHITECTURE.md](ARCHITECTURE.md) 第 7 节。 |
| 中文界面未生效 | 确认 `settings.json` 的 `language` 与系统语言；7zFM 设置确认后立即刷新，7zG 在下次启动读取；检查对应控件是否在 `ApplyLanguage` 中赋值。 |
| 开发者证书/签名失败 | Subject 必须为 `CN=SevenZipWinUI`；证书需在 `TrustedPeople`（必要时 `Root`）受信任；用 `msbuild ... -p:PackageCertificateKeyFile=<pfx> -p:PackageCertificatePassword=<pwd>` 重新构建签名的 MSIX；确认 Windows Kits `signtool.exe` 存在。 |

---

## 13. 已知限制（截至 Phase 6）

- 文件列表列宽为固定布局，未实现拖拽调宽与持久化；已持久化窗口尺寸、排序列/方向、主题/语言与压缩/哈希默认值。
- `7zG` 尚未支持 `l`/`i`/MAPI 邮件命令（原版右键菜单的 `Compress and email...` 等邮件项因此不提供）；`-b*`/部分 `-s*` 开关按兼容需要忽略。
- 7zFM 应用内右键菜单未实现 `Comment...`（归档注释）、`Diff`、`Alternate streams`；归档内条目不提供 `CRC SHA`/`System` 子菜单/`Open Outside`/`View`/`Edit`；Explorer 菜单未实现原版选项页的逐项开关（默认全开、级联）与 `Drive` 项类型。
- 归档条目的“剪切”与“归档 → 归档”粘贴未实现（仅本地文件可剪切/粘贴入归档，归档条目可复制并粘贴到本地解压）。
- 设置页语言切换已覆盖 FM/Gui 主要静态界面与提示，部分动态状态/错误消息仍为英文。
- Toast、跳转列表为尽力实现（依赖包身份；失败静默）；Shell 右键菜单/文件关联/Toast/跳转列表需安装 MSIX 后在 Windows 11 22H2+ 实机验证；arm64 测试可执行文件需在 arm64 主机运行（x64 CI 仅构建不运行）。
- 静态链接 7-Zip 的分发需遵守 GNU LGPL 与 unRAR 限制，见 [../THIRD-PARTY-NOTICES.md](../THIRD-PARTY-NOTICES.md)。
