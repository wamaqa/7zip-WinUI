# 架构说明（ARCHITECTURE）

本文描述 `7zip-WinUI` 的静态/动态结构、模块依赖、关键数据流、线程与生命周期模型，以及几个容易误解的实现机制。日常开发操作见 [DEVELOPMENT.md](DEVELOPMENT.md)，Core API 逐项说明见 [CORE_API.md](CORE_API.md)。

## 1. 总体结构

```
┌─────────────────────────────────────────────────────────────────────┐
│ MSIX 包（SevenZipWinUI）                                            │
│                                                                     │
│  FM\7zFM.exe（WinUI 3）        Gui\7zG.exe（WinUI 3）               │
│  MainWindow.xaml + C++/WinRT   MainWindow.xaml + C++/WinRT         │
│  FileItem / 覆盖层 / 设置      进度/日志/哈希/基准 UI                │
│            │                            │                           │
│            └─────────────┬──────────────┘                           │
│                          ▼                                          │
│                7zip.UI.lib（静态库，纯 C++）                         │
│   Formatting / PathUtil / Settings / Localization /                 │
│   CompressSettings / ExtractService / UpdateService / TaskbarProgress│
│                          │                                          │
│                          ▼                                          │
│                7zip.Core.lib（静态库）                               │
│   CoreApi.h 公开 API                                                │
│   Bridge/*.cpp ──调用──▶ Contrib/7zip UI/Common + 静态注册处理器     │
│                                                                     │
│  FM\7zipShellExt.dll（in-proc COM，经 ComServer SurrogateServer）    │
│   CommandTable（纯逻辑） + ExplorerCommand（IExplorerCommand）       │
└─────────────────────────────────────────────────────────────────────┘
              │                              ▲
              │ 文件关联/执行别名/右键菜单     │ Explorer / 用户
              ▼                              │
         Windows Shell（文件资源管理器）
```

Shell 扩展**不链接** `7zip.Core`/`7zip.UI`，只负责菜单/状态与组装 7zG/7zFM 命令行，然后在包内定位并启动对应 exe。

## 2. 构建产物与静态链接

### 2.1 工程与依赖

| 工程 | 类型 | 依赖 | 说明 |
|---|---|---|---|
| `7zip.Core` | 静态库 | 无（仅 Windows SDK/CRT） | 编译 7-Zip 源码子集 + Bridge |
| `7zip.UI` | 静态库 | `7zip.Core` | 纯 C++ 共享服务 |
| `7zip.WinUI.Fm` | WinUI 3 exe (`7zFM.exe`) | `7zip.UI` | C++/WinRT、XAML、Windows App SDK |
| `7zip.WinUI.Gui` | WinUI 3 exe (`7zG.exe`) | `7zip.UI` | 同上 |
| `7zip.ShellExt` | DLL (`7zipShellExt.dll`) | 无（WRL/COM、shlwapi） | `IExplorerCommand` 实现 |
| `7zip.Core.Tests` | 控制台 exe | `7zip.Core`、`7zip.UI`（直接编译 `CommandTable` 除外） | Core 与 UI 服务测试 |
| `7zip.ShellExt.Tests` | 控制台 exe | 编译 `CommandTable.cpp`；引用 ShellExt 工程保证先构建 DLL，运行时 `LoadLibrary` | 命令表 + COM 测试 |

所有工程支持 `Debug|Release` × `x64|arm64`；`Directory.Build.props` 统一设置工具集、输出目录、Windows SDK 版本、Windows App SDK / C++/WinRT 版本与包版本。

### 2.2 7-Zip 源码编译与注册机制

`Contrib/7zip` 是只读子模块，其源文件由 `build/gen_sevenzip_sources.py` 从 7-Zip 的 makefile（`Format7zF/Arc.mak`、`FileManager/FM.mak` 等）解析得到。生成两份产物：

1. **`SevenZipSources.props`**：普通编译单元（`C_*`、`COMMON_OBJS`、`WIN_OBJS`、`7ZIP_COMMON_OBJS`、`AR_*`、`COMPRESS_OBJS`、`CRYPTO_OBJS`、`UI_COMMON_OBJS` 等），用相对路径 `$(SevenZipRoot)` 引用，输出到本仓库 `obj/`。
2. **`Generated/SevenZipRegistrations.cpp`**：合并所有依赖静态初始化器的注册单元：
   - 文件名以 `Register.cpp` 结尾的（7z、Cab、Iso、Nsis、Tar、Wim、Zip、各压缩算法注册等）；
   - 源文件中包含内联 `REGISTER_ARC_*` / `REGISTER_CODEC_*` / `REGISTER_FILTER_*` / `REGISTER_HASHER` 的处理器实现（Split、GZip、XZ、RAR 等大量 `*Handler.cpp` 以及 `CrcReg.cpp`、`Sha1Reg.cpp` 等哈希器）。

为什么需要合并：静态库只会拉入被其它目标文件符号引用的 `.obj`；纯靠静态构造器注册的 `.obj` 不会被拉入，导致运行时格式/编解码器/哈希器缺失。合并方案将所有这些源文件放进同一个 TU：

- 预包含它们各自的头文件（全局作用域），保证类定义仍在原命名空间；
- 对每个被包含的 `.cpp` 用 `#define` 临时重命名固定的静态符号（`g_ArcInfo`、`CRegisterArc`、`g_RegisterArc`、`CreateArc`、`CreateArcOut`、`CreateDec`、`CreateEnc`、`CreateCodec`、`CreateCodecOut`、`g_CodecsInfo`、`g_RegisterCodecs`、`CreateHasherSpec`、`g_HasherInfo`、`g_RegisterHasher`，以及检测到的文件级 `static ... GetXX(...)` 辅助函数）；
- 在包含后 `#undef` 重命名宏以及该文件自己 `#define` 的宏（一些处理器定义了无保护的 `Get16/Get32/...` 宏）；
- 导出 `extern "C" void SevenZipCore_LinkRegistrations() {}`，由 `CoreCodecs.cpp` 调用以保证该 TU 被链接器保留。

**注意**：不要使用 `/WHOLEARCHIVE:7zip.Core.lib`，它会拉入未使用的 Console/FileManager 对象（如 `CompressCall2.obj`、`ResourceString.obj`、`Net.obj`）并引入额外符号/库依赖。采用生成注册 TU + 锚点函数的方式即可只保留所需对象。

### 2.3 全局符号与初始化

- `Bridge/CoreGuids.cpp`：唯一包含 `Common/MyInitGuid.h` 的 TU，实例化 7-Zip 接口 IID；同时定义 `HINSTANCE g_hInstance`（`Windows/DLL.cpp` 需要，原由控制台程序入口定义）。
- `Bridge/CoreBench.cpp`：定义 `bool g_LargePagesMode = false;`（`Bench.cpp` 引用，原由 Console/FileManager 定义）。
- `Bridge/CoreCodecs.cpp` 的 `Internal::GetCodecs()`：
  - `std::call_once` 单例；
  - 调用 `SevenZipCore_LinkRegistrations()`；
  - 调用 `CrcGenerateTable()` 与 `Crc64GenerateTable()`（7-Zip 可执行程序原本在入口初始化；库宿主必须初始化，否则 ZIP 写入的 CRC 为占位值 `0xFFFFFFFF`，CRC32/CRC64 哈希不正确）；
  - `new CCodecs(); Load()`。读取后 `CCodecs` 只读，可跨线程共享。
- 被拉入的 7-Zip 对象可能使用异常（`/EHa` 编译）；Core 公开函数外层统一 `try/catch (...)` 转成返回结果。

### 2.4 头文件隔离

- 公共头 `CoreApi.h` 只依赖标准 C++。
- 内部头 `Bridge/BridgeInternal.h`（包含 7-Zip 的 `MyCom.h`、`MyString.h`、`LoadCodecs.h`、`OpenArchive.h` 等）**只能**在 `Bridge/*.cpp` 中、且在所有标准库头之后包含，避免 Windows/7-Zip 宏影响标准库声明。
- `7zip.UI` 不包含 7-Zip 或 WinRT 头；`7zFM`/`7zG` 的 `pch.h` 不包含 7-Zip 头。这是保持编译稳定的重要约束。

## 3. Core 桥接层内部

| 文件 | 职责 | 关键实现 |
|---|---|---|
| `CoreApi.cpp` | 版本、CRC 冒烟 | `Get7ZipVersion`、`Crc32`（调用 `CrcGenerateTable`） |
| `CoreCodecs.cpp` | 单例/初始化/错误文本 | `GetCodecs`、`FormatError`（`NError::MyFormatMessage`） |
| `CoreList.cpp` | 目录/驱动器/归档列举 | `NFind::CEnumerator`、`GetLogicalDriveStringsW`/`GetDriveVolumeInformationW`、`CArchiveLink::Open_Strict` + `CArc::GetItem`/`IInArchive::GetProperty` |
| `CoreExtract.cpp` | 解压/测试 | 构造 `CExtractOptions` + wildcard `CCensor`，调用 `Extract()`；回调对象同时实现 `IFolderArchiveExtractCallback`、`ICryptoGetTextPassword`、`IExtractCallbackUI`、`IOpenCallbackUI` |
| `CoreUpdate.cpp` | 新建/添加/更新/删除/重命名 | 构造 `CUpdateOptions`（`Commands[0].ActionSet`、`MethodMode.Properties`、`VolumesSizes`、`RenamePairs` 等）与 `CCensor`，调用 `UpdateArchive()`；回调实现 `IUpdateCallbackUI2` + `IOpenCallbackUI` |
| `CoreHash.cpp` | 哈希 | 构造 `CHashOptions` + `CCensor`，调用 `HashCalc()`；回调实现 `IHashCallbackUI`，用 `HashHexToString` 输出摘要 |
| `CoreBench.cpp` | 基准测试 | 调用 `Bench()`；`IBenchPrintCallback` 收集日志行，`IBenchCallback` 将 `CBenchInfo` 转为速度/CPU 占用 |
| `CoreCommandLine.cpp` | 7zG 风格命令行 | `CommandLineToArgvW` 包装与手写开关/位置参数解析 |

### 3.1 提取流程

```
UI 线程                      ExtractService 线程                      Core / 7-Zip
   │ Start(request, cbs, done)     │                                   │
   ├──────────────────────────────▶│ ExtractArchive(request, callbacks)│
   │                               ├──────────────────────────────────▶│ Extract()
   │                               │◀── onProgress/onMessage ──────────┤（节流后回调，工作线程）
   │◀── TryEnqueue(ui update) ─────┤                                   │
   │   ...                         │  getPassword/askOverwrite（阻塞）  │
   │   UI 覆盖层 → promise.set_value ──────────────────────────────────▶│
   │                               │◀── ExtractResult ─────────────────┤
   │◀── TryEnqueue(OnDone) ────────┤                                   │
```

- wildcard censor：用 `CCensor::AddPreItem` + `AddPathsToCensor(k_RelatPath)`；空条目列表生成 `*`（全部）。
- 条目过滤/平铺：`ExtractRequest::items` 经 censor 匹配；`extractFlat` 将 `PathMode` 设为 `kNoPaths`。
- 覆盖模式：`Ask` 时 7-Zip 通过 `IFolderArchiveExtractCallback::AskOverwrite` 查询；`YesToAll/NoToAll` 由 7-Zip 内部状态机记录后续行为。
- 密码：初始密码来自 `ExtractRequest::passwordDefined/password`，仅交给归档一次；之后如仍需要则通过 `getPassword(previousFailed)` 询问（若无回调且已有初始密码则重用）。打开阶段的密码走 `IOpenCallbackUI::Open_CryptoGetTextPassword`。
- 打开归档阶段与提取阶段共用同一回调对象（与 FileManager 做法一致），`Extract()` 需要的 `IExtractCallbackUI` 也由它实现。

### 3.2 更新流程

- `UpdateAction::Add/Update/Delete/Rename` 分别对应 `k_ActionSet_Add/Update/Delete`（Rename 使用 `k_ActionSet_Update` + `RenamePairs` + `RenameMode`）。
- 磁盘条目（Add/Update）用绝对/相对路径放入 `CCensor`，`k_RelatPath` 下绝对路径会拆分为“前缀 + 最后一段/目录名”，因此归档内保存的是项目基名（与 7zFM 添加行为一致）；Delete/Rename 使用归档内部路径，`wildcardItems=false`（FM 精确选择）或 `true`（CLI 通配符）。
- Rename：`CRenamePair{OldName, NewName, WildcardParsing=false, NonRecursed}`；`censor` 同时包含旧路径，使 `ai.Censored=true`，`GetNewPath` 对文件夹子项按前缀生成新路径，实现目录重命名。
- 压缩属性映射（`CompressOptions` 便捷字段通过 `CProperty` 交给 `SetProperties`）：
  - `level` → `x`；`method` → `0`；`dictionarySize` → `d`；`wordSize` → `fb`；
  - `solid`（仅当格式支持）→ `s=on/off`；`threads`（0 表示关闭）→ `mt=off/N`；
  - `encryptHeaders`（7z 或格式空）→ `he=on`；`zipAes`（仅 zip）→ `em=AES256`；
  - `CompressOptions::properties` 最后追加（CLI 原始 `-m` 属性优先）。
  - 加密数据本身由“提供密码”触发：`CryptoGetTextPassword2` 返回 `passwordIsDefined=1` 时 7z/zip 处理器启用加密；`askPassword` 为真且未提供密码时才提示。
- 分卷：`CompressOptions::volumeSizes` → `options.VolumesSizes`；7-Zip 生成 `name.7z.001`、`.002`…，打开 `.001` 由 Split 处理器自动串联。对已存在的多卷归档做更新会被 7-Zip 拒绝（`UpdateArchive` 返回 `E_NOTIMPL`）。
- `deleteAfterCompressing` 仅对 `Add` 动作集合有效（7-Zip 的校验规则要求除状态 0/1 外全部 `kCompress`），归档成功写入后删除源文件。

### 3.3 哈希与基准

- 哈希：`HashCalc` 扫描 `CCensor`（`EnumerateItems`），每个文件调用 `GetStream → SetOperationResult → SetCompleted`；回调在 `SetOperationResult` 读取 `CHashBundle::Hashers[i].Digests[k_HashCalc_Index_Current]`，`AfterLastFile` 读取 `k_HashCalc_Index_DataSum`。摘要字符串使用 `HashHexToString`：长度 ≤8 字节按大端数值逆序大写（CRC32 显示 `352441C2`），>8 字节小写十六进制。注意 7-Zip 的“汇总”CRC32 是**逐文件 CRC 之和**（`CHasherState::AddDigest` 的累加语义），不是拼接数据后的 CRC。
- 基准：`Bench()` 解析 `CProperty`（`m` 方法掩码、`mt`、`ds/df`、`timems`、`file` 等），通过 `IBenchCallback::SetEncodeResult/SetDecodeResult` 报告进度与最终结果（`final=true` 时记录一条 `BenchmarkEntry`）；`IBenchPrintCallback` 接收日志文本（按 `NewLine()` 分行）。取消通过 `IBenchPrintCallback::CheckBreak()` 和回调返回 `E_ABORT`。

## 4. UI 服务层（7zip.UI）

| 文件 | 职责 |
|---|---|
| `Formatting.*` | 二进制单位大小、千分位、FILETIME → 本地时间、属性字母、CRC/百分比/退出码格式化 |
| `PathUtil.*` | 规范化、拼接、父路径/根路径判断、扩展名、过滤匹配、归档内路径拆分 |
| `NavigationHistory.h` | 后退/前进栈（`PushBack` 清空前进栈） |
| `CompressSettings.*` | 格式表（7z/zip/tar/gzip/bzip2/xz 的方法、是否支持固实/加密/头加密/AES）、`BuildCompressOptions`、`ParseSizeText`/`FormatSizeText`、`ParseAdvancedProperties` |
| `Settings.*` | `AppSettings` 模型、扁平 JSON 序列化/反序列化（字符串转义、整数/布尔/字符串数组、未知键跳过、损坏容错）、`NormalizeSettings`、原子写文件（`.tmp` + `MoveFileExW(REPLACE_EXISTING|WRITE_THROUGH)`）、回退设置目录、最近文件去重/上限 |
| `Localization.*` | `UiLanguage` 枚举、系统语言解析、`UiString` 中英文表 |
| `ExtractService.*` / `UpdateService.*` | 单工作线程封装：组合调用方的 `isCanceled` 与内部取消标志，`Cancel()/Wait()` 永不忽略已有线程（析构自动取消并 join） |
| `TaskbarProgress.*` | `ITaskbarList3` 延迟创建；`SetIndeterminate/SetProgress/Clear` 按窗口句柄更新任务栏按钮 |
| `AppInfo.*` | 关于文本（`7-Zip <核心版本> (WinUI 3)`） |

### 4.1 设置文件格式与位置

- 打包运行：`ApplicationData.Current().LocalFolder().Path()\settings.json`；若 API 不可用（未打包开发运行）则 `%LOCALAPPDATA%\SevenZipWinUI\settings.json`。7zFM 与 7zG 同属一个包，共享该文件。
- 键与默认值（缺失键取默认值，保证向前兼容）：

```json
{
  "windowWidth": 1100,
  "windowHeight": 720,
  "sortColumn": 0,
  "sortAscending": true,
  "theme": "system",          // system | light | dark
  "language": "system",       // system | en-US | zh-CN
  "showHiddenFiles": true,
  "compressFormat": "7z",
  "compressLevel": 5,
  "compressEncryptHeaders": false,
  "compressZipAes": true,
  "compressThreads": -1,      // -1 自动, 0 关闭, >0 线程数
  "compressSolid": true,
  "hashMethods": "SHA256",    // 逗号/分号/空格分隔，h 未指定 -scrc 时使用
  "recentFiles": ["C:\\..."]  // 最新在前，最多 15 条
}
```

## 5. 7zFM 结构

### 5.1 状态

- `Location { path, isArchive, innerPath }` + `NavigationHistory<Location>`；本地目录与归档内位置共用同一历史栈。
- `m_entries: vector<RawEntry>` 当前视图的原始条目；归档浏览时按 `m_archiveListing` 的前缀提取直接子项，并为无显式目录项的中间路径合成目录条目。
- `RawEntry.hidden` 来源于本地属性；`RebuildView()` 按隐藏文件开关、过滤文本与排序（文件夹优先，再按 Name/Size/Modified/Attributes/CRC）生成 `FileItem` 集合并绑定到 `ListView`。
- `m_inArchive/m_archivePath/m_archiveListing/m_archivePassword`：归档上下文缓存；打开加密归档时记录成功使用的密码用于后续提取。
- `m_clipboard { entries: {archivePath, innerPath}[], cut }`：`archivePath` 为空表示本地磁盘路径。
- 后台与 UI 状态：`m_extract`（ExtractService）、`m_update`（UpdateService）、`m_extractActive/m_updateActive`、`m_updateReloadArchive`、`m_taskbar`、`m_settings/m_settingsPath/m_uiLanguage`。

### 5.2 覆盖层与交互

- 覆盖层全部位于 `RootGrid` 内（Grid.RowSpan="6"）：Progress / Password / Overwrite / Info / Input / Compress / Settings。`ProgressOverlay` 被解压与更新/重命名/删除共用，通过 `m_extractActive` 与 `m_updateActive` 区分取消目标。
- 重命名、输入等使用 `InputOverlay` + `m_inputCallback`；属性/错误/关于使用 `InfoOverlay`。
- 压缩对话框 `CompressOverlay` 从 `m_settings` 读取默认格式/级别/线程/固件/加密选项；格式改变时更新扩展名、方法列表与可用选项；确认后构建 `UI::CompressSettings` → `BuildCompressOptions` → `UpdateRequest(Add)`。
- `PickFolderAndExtractAsync` 使用 `Microsoft.Windows.Storage.Pickers::FolderPicker(AppWindow().Id())`。
- 拖放：`RootGrid` 接收 `StorageItems`（打开单个目录/归档）；本地视图 `DragItemsStarting` 异步填充 `DataPackage.SetStorageItems` 以支持拖出到 Explorer。

### 5.3 生命周期

- 构造：初始化 XAML → 读取设置 → 初始化任务栏/背景/主题/语言/窗口尺寸/快捷键 → 驱动器 → `NavigateInitial()`（解析 `--open <path>` 或第一个存在的位置参数）→ 更新跳转列表。
- 关闭：`SaveSettings()` → 置 `m_alive=false` → 解析待决密码/覆盖/输入提示 → 取消并 join `m_extract`/`m_update` → 停用辅助任务。

## 6. 7zG 结构

- `RunFromCommandLine()` 解析参数并按命令分派；更新组命令（`a/u/d/rn`）创建一个 `UpdateRequest`；`h`/`b` 走独立线程（`m_auxThread`）与原子取消标志 `m_auxCancel`。
- 三套结果视图共用同一套控件（`ProgressBar`/`CurrentItemText`/`StatusText`/`MessageText`/`OutputText`/`OutputScroll`/`OpenFolderButton`/`CancelButton`/`CloseButton`），由 `m_isUpdate`/`m_auxMode`/`m_active` 区分状态。
- 输出区 `m_outputLines` 限制最多 600 行（超出丢弃最旧 100 行）后整体刷新到等宽 `TextBlock`，避免频繁增量 DOM 操作。
- 提示覆层逻辑与 FM 独立实现（相同 promise/future 模式），不共享 XAML。

## 7. Shell 扩展结构

- `CommandTable` 是唯一的菜单逻辑来源：COM 层只做 `IShellItemArray → MenuItemInfo` 转换、调用 `GetTitle/GetState/GetFlags/EnumSubCommands/BuildInvocations`、以及进程启动。欢迎使用纯逻辑函数做扩展与测试。
- 命令树（对齐原版 7-Zip 26.06 `UI/Explorer/ContextMenu.cpp`）：根下 12 项 —— `OpenArchive`、`OpenAsGroup`（子菜单：`*`、`#`、`#:e`、`7z`、`zip`、`cab`、`rar`）、`ExtractFiles`（`Extract files...`，带 `-ad`）、`ExtractHere`、`ExtractToFolder`、`TestArchive`、`Separator1`、`AddToArchive`（`Add to archive...`，带 `-ad -saa`）、`Compress7z`、`CompressZip`、`Separator2`、`HashGroup`。`HashGroup` 枚举 14 项：CRC-32/CRC-64/XXH64/MD5/SHA-1/SHA-256/SHA-384/SHA-512/SHA3-256/BLAKE2sp/`*`、分隔符、`SHA-256 -> <name>.sha256`、`Test archive : Checksum`。分隔符通过 `GetFlags=ECF_ISSEPARATOR` 标识，`GetTitle/GetToolTip/GetIcon` 返回 `S_OK` 并分配空字符串（见下方字符串契约）。枚举器支持 `Next/Skip/Reset/Clone`。
- 状态规则（`GetState`，原版启发式）：
  - `AllEligible()`：非空、全部文件系统项、非驱动器根；Compress/AddToArchive/Hash 组依赖它；
  - 归档候选 `IsArchivePath`：文件名扩展名**不在**原版 `kExtractExcludeExtensions` 排除表（文档/媒体/源码等，且扩展名 ≤32 字符）即视为候选；无扩展名同样算候选；
  - `OpenArchive`/`OpenAsGroup`/OpenAs 子项：单选、非目录、归档候选；
  - `ExtractFiles`/`ExtractHere`/`ExtractToFolder`/`TestArchive`：非空、全部为文件（无目录）且全部是归档候选（多选 `Extract to "*\"`）；
  - `Compress7z`：目标名（`<BaseName>.7z`）与所选首项文件名相同则隐藏（实际由冲突命名 `name_2` 规避）。
- 归档命名（`SelectionInfo::BaseName/HashBaseName`）按原版 `CreateArchiveName`：单文件去掉唯一扩展名（多选/目录取父目录名，盘根取盘符，兜底 `Archive`），与所选条目已有 `name.<7z|zip|tar|wim>` 冲突时使用 `name_2`/`name_3`；哈希文件名沿用单文件全名并追加 `.sha256`。创建目录取首个选中项的父目录（原版 `folderPrefix`）。`GetExtractFolderName` 端口自原版 `GetSubFolderNameForExtract`（`.zip.001`→去两段；`.rar` 的 `.part1/.part01/.part001`；无扩展名补 `~`；非法字符替换 `_`）。
- `BuildInvocations(id, selection, itemListFile)` 生成 7zG/7zFM 调用：
  - `x`：`ExtractFiles` 追加 `-ad`（弹出解压对话框，多选输出目录为 `<父目录>\*`）；`ExtractToFolder` 追加 `-spe`（`-o` 为 `<父目录>\<子目录>`，多选为 `<父目录>\*`，由 Core 将 `*` 替换为归档名）；`ExtractHere` 以首个选中项的父目录为输出目录；每个归档各启动一个 7zG；
  - `t`：`TestArchive` → `t <archive>`；`HashTestArchive` → `t -thash <files...>`（校验 `.sha256` 哈希文件）；
  - `a`：`AddToArchive` → `a -ad -saa -- <父目录>\<base>`；`Compress7z/CompressZip` → `a -t7z|zip -sae -- <target> <items>`；`HashGenerateSHA256` → `a -thash -sae -- <target>.sha256 <items>`；
  - `h`：`h -scrc<Method> <items>`（`*` → `-scrc*`）；
  - `7zFM.exe --open <archive> [-t<type>]`（`OpenAs*` 传入 `*`/`#`/`#:e`/`7z`/`zip`/`cab`/`rar`）。
  - 大选择（所有 item 路径总长 > 8000 字符）：`ExplorerCommand::Invoke` 把路径写入临时 UTF-16LE 列表文件，改用 `-i@<listfile>` 传给 7zG（`BuildInvocations` 的 `itemListFile` 参数），启动后在工作线程等待进程退出再删除列表文件；等待期间持有 COM 自引用以保持 DLL 加载。
- `ExplorerCommand.cpp` 中 `ResolveExecutable` 依据 DLL 路径（使用 `GetModuleHandleExW(FROM_ADDRESS, &GetThisModulePath)` 定位自身模块）：
  - `7zFM.exe` → `<moduleDir>\7zFM.exe`
  - `7zG.exe` → `<moduleDir>\..\Gui\7zG.exe`（规范化后检查存在）
  - 找不到时 `ShellExecuteExW` 回退到执行别名（`7zFM.exe`/`7zG.exe`）。
- 图标路径：`<moduleDir>\..\Assets\7zip.ico`（或 `<moduleDir>\Assets\7zip.ico`），首次成功解析后在进程内缓存；找不到图标时返回 `S_OK` + 分配的空字符串。
- **字符串契约（避免 Explorer 崩溃/卡死）**：Windows 11 新版 `Windows.UI.FileExplorer.dll` 只要 `hr >= 0`（包括 `S_FALSE`）就视为成功，并立刻把输出字符串交给 `wcslen` 类辅助函数。`GetTitle/GetToolTip/GetIcon` 因此绝不能在返回非负 HRESULT 时输出 `nullptr`：所有字符串都经 `CopyString` 用 `SHStrDupW` 分配（空字符串也返回 `S_OK` + 非空指针），分隔符/无图标同样返回 `S_OK` + 空字符串。
- **DLL 生命周期**：所有 COM 对象（`ExplorerCommand`、枚举器、`Factory`）内嵌 `LiveObjectGuard` 维护全局存活计数；`DllCanUnloadNow` 仅在计数为 0 时返回 `S_OK`，避免 dllhost 代理宿主在 Explorer 仍持有接口时卸载 DLL（导致 `combase.dll` 访问冲突/挂起）。
- **异步启动**：`Invoke` 不在 COM 调用线程上同步调用 `ShellExecuteExW`（Explorer 正等待 `Invoke` 返回，经壳启动可能重入死锁/卡死）；改为在分离工作线程中执行，并持有一个指向自身的 COM 引用保证启动完成前 DLL 不被卸载。
- **选择缓存**：`SelectionCache` 按 `IShellItemArray` 身份缓存最近一次 `LoadSelection` 结果，避免子菜单构建时对同一批条目反复跨进程回调 Explorer；回调在锁外执行，防止与壳回调互相阻塞。
- 所有方法 `try/catch` 兜底为 `E_FAIL`；扩展不做耗时工作，避免在 Explorer 进程中崩溃或卡顿。
- **zip 等归档文件的目录判定**：资源管理器会把可浏览的归档文件（`.zip`）标记为 `SFGAO_FOLDER`；`LoadSelection` 对磁盘上存在的路径用 `GetFileAttributesW`（`FILE_ATTRIBUTE_DIRECTORY`）判定目录，虚拟项才回退 `SFGAO_FOLDER`，避免 zip 被当作文件夹而丢失 Open archive / Extract / Test 项。
- **与原版的取舍**：不提供邮件项（`Compress and email...` 等，`-seml.` 未实现）；未实现原版 7-Zip 选项页的菜单开关（默认与原版一致：全部项启用、级联子菜单）；清单不声明 `Drive` 项类型（驱动器根不在 `AllEligible` 内，原版也隐藏驱动器根的压缩项）。

### 7.1 7zG 对菜单命令的支撑

- `-ad`：添加（`a -ad`）显示 `AddDialogOverlay`（归档路径、格式、级别、可选密码）；解压（`x -ad`）显示 `ExtractDialogOverlay`（输出目录、覆盖模式）。取消即关闭窗口。
- `-saa`/`-sae`：`-saa` 在归档名没有扩展名时追加所选格式的扩展名（`hash` → `.sha256`）；`-sae` 不追加。`-spe` 写入 `ExtractRequest::eliminateDuplicateFolder`（Core 设置 `CExtractOptions::ElimDup`）；`-o<dir>\*` 由 Core 的 `OutDirMode = k_ReplaceAsterisk` 替换为归档默认名。
- `-thash`：Core 在 `GetCodecs()` 中注册 7-Zip 的 `Codecs_AddHashArcHandler`，因此 `a -thash`（format `hash`）写出 `.sha256` 校验文件，`t -thash` 校验该文件（`ExtractRequest::archiveType = "hash"`，经 `ParseOpenTypes` 强制类型）。
- `-i@<listfile>` / `-i!<listfile>`：`Core::ParseCommandLine` 读取 UTF-16LE（带 BOM）或 UTF-8 列表文件，逐行追加到 `items`。
- `-t<type>`：`ListArchive` 与 `ExtractArchive` 接受强制类型（`7z`/`zip`/`*`/`#`/`#:e` 等，经原版 `ParseOpenTypes`）；7zFM `--open <archive> -t<type>` 据此打开归档。

### 7.2 7zFM 应用内右键菜单

- `FileMenuFlyout` 在 `OnContextMenuOpening` 中由 `BuildContextMenu` 动态重建（参考原版 `PanelMenu.cpp::CreateFileMenu` 的组合方式）：
  - 本地视图选中项：顶部 `7zip-WinUI` 子菜单（`PopulateSevenZipSubMenu`：归档候选打开/解压/测试、`Add to archive...`、`Add to "<base>.7z|.zip"`、`CRC SHA` 子菜单，含全部哈希、生成 `.sha256`、校验和测试）；随后 `Open`、`Open Inside`、`Open Inside *`、`Open Inside #`、`Open Outside`、`View`、`Edit`；`Rename`、`Copy To...`、`Move To...`、`Delete`；`Split file...`、`Combine files...`；`Create Folder`、`Create File`、`Link...`；复制/剪切/粘贴/复制路径/属性；末尾 `System` 子菜单（对选中项调用系统 `IShellItemArray::BindToHandler(BHID_SFUIObject)` 得到 `IContextMenu`，`QueryContextMenu` 后把菜单项镜像为 `MenuFlyoutItem`，点击时以命令偏移调用 `InvokeCommand`）。
  - 归档内视图：`Open`、`Open Inside`（目录）、`Rename`、`Delete`、`Copy`、`Paste`（本地剪贴板→归档）与解压到文件夹/当前文件夹/同名子文件夹/测试、复制路径、属性。
  - 空白处：新建文件夹/文件、粘贴、刷新、属性。
  - 状态全部按 `m_inArchive`、选中项数量/类型、`busy`（解压/更新运行中）动态设置；归档内条目不提供 `CRC SHA`/`System`/`Open Outside`/`View`/`Edit`（需要先把条目解到临时目录，未实现）。
- 快捷键：F2 重命名、F3 查看、F4 编辑、F7 新建文件夹、Ctrl+N 新建文件、Ctrl+PgDn 内部打开、Shift+Enter 外部打开、Delete、Ctrl+C/X/V、Ctrl+A。
- 限制：`Comment...`（归档注释）、`Diff`、`Alternate streams` 未实现（Core 没有对应 API / 需要额外目录列表支持）。

## 8. 安全、隔离与 MSIX 声明

- `Package.appxmanifest` 声明：`runFullTrust` 能力、两个 `Application`（`FM\7zFM.exe`、`Gui\7zG.exe`）及其执行别名、文件类型关联（`.7z/.zip/.rar/.tar/.gz/.bz2/.xz/.zst/.cab/.iso/.wim`）、`com:SurrogateServer`（`FM\7zipShellExt.dll`，STA）以及 `desktop4:windows.fileExplorerContextMenus`（只声明 `desktop5:ItemType` `*` 和 `Directory`，Verb Clsid 与 DLL 的 CLSID 一致；不要再并列声明归档扩展名，否则同一文件匹配多个 ItemType 会出现两个 “7zip-WinUI” 子菜单）。
- 不调用任何原版 7-Zip 注册逻辑，不写入 `HKCU\Software\7-Zip` 或 `HKCU\Software\Classes`；文件关联/右键菜单由系统按包身份管理。
- 7zG/FM 以 full-trust 桌面应用运行；文件、网络路径访问使用 Win32/7-Zip 文件层而非 UWP 沙箱 API。
- 自包含 Windows App SDK：每个 exe 约 100MB 包内的运行时文件随包分发；`RuntimeIdentifiers` 必须同时包含 `win10-x64;win10-arm64` 以支持双架构打包。

## 9. 设计权衡与扩展点

- **为何 Core 不在 UI 层直接用 7-Zip 类**：保持 UI 与 7-Zip/COM/异常模型隔离，便于测试（无 UI 也可全量回归）与替换/升级子模块。
- **为何回调式而非 `IAsyncOperation`**：7-Zip 核心是同步/COM 回调模型；桥接层保持同步阻塞、由 UI 服务包裹线程，密码/覆盖等需要用户交互的场景通过阻塞回调 + `future` 回到 UI 线程，避免在核心中引入 WinRT 依赖。
- **为何设置用包内 JSON 而非 WinRT `ApplicationData.LocalSettings`**：纯 C++ 共享库（7zip.UI）与测试可直接序列化/反序列化且可验证；位置仍在包私有 LocalState，满足与原版隔离。
- **限制**：单文档主窗口、无多标签；列宽固定；Toast/跳转列表在无包身份时静默失败；arm64 构建已验证但实机运行测试需 arm64 主机。
