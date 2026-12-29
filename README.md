# 7-Zip WinUI 实现

基于 **C++/WinRT + WinUI 3** 的 7-Zip 图形界面实现：`7zFM.exe` 文件管理器与 `7zG.exe` 对话框/进度宿主，静态链接 `Contrib/7zip` 中的 7-Zip 核心，并以 MSIX（self-contained，支持 x64 与 arm64）交付。

> 详细实现方案与各阶段进展见 [IMPLEMENTATION_PLAN.md](IMPLEMENTATION_PLAN.md)。

## 功能概览

- **7zFM（7-Zip 文件管理器）**
  - 本地目录与归档浏览：面包屑、地址栏、驱动器、前进/后退/上级/刷新、排序、筛选、状态栏统计。
  - 解压/测试压缩包：选择目录、解压到当前文件夹、解压到同名子文件夹；进度覆盖层与取消；密码与覆盖确认；完成后打开文件夹 / Toast 通知。
  - 归档编辑：新建/添加/更新/删除/重命名；完整压缩对话框（格式、级别、方法、字典、字长、固件、线程、分卷、密码、7z 头加密、zip AES-256、高级 `-m` 参数、更新方式、路径模式、固实数据大小、内存估算与内存使用限制、创建自解压程序（需 `7z.sfx`）、压缩共享文件、操作完成后删除源文件、加密算法、显示密码、压缩包浏览与历史、选项/帮助按钮）。
  - 本地文件管理：复制/剪切/粘贴（含归档条目粘贴到本地解压、本地项目粘贴入归档）、删除、重命名、属性、复制路径、拖放；新建文件夹/文件、创建链接、拆分/合并文件、复制到/移动到文件夹、查看/编辑/在外部打开。
  - 动态右键菜单（参考原版 7zFM）：`7zip-WinUI` 子菜单（打开压缩包、解压文件/解压到当前文件夹/解压到同名文件夹/测试、添加到压缩包/`Add to "<name>.7z|.zip"`、`CRC SHA` 全部哈希、生成 `.sha256`、校验和测试）、归档内视图菜单、内部打开/外部打开、`System` 系统右键子菜单等。
  - 设置：主题（跟随系统/浅色/深色 + Mica 背景）、中英文切换、隐藏文件显示、默认压缩参数、默认哈希算法；窗口尺寸与排序持久化到包内 `settings.json`。
  - 键盘快捷键（F2 重命名、F3 查看、F4 编辑、F7 新建文件夹、Ctrl+N 新建文件、Ctrl+PgDn 内部打开、Shift+Enter 外部打开等）、无障碍名称、任务栏进度、最近文件与跳转列表、关于对话框。
- **7zG（GUI 宿主）**
  - 兼容常用 7-Zip 命令行开关：`x`/`e`/`t`/`a`/`u`/`d`/`rn`/`h`/`b`，`-o`、`-p`、`-y`、`-ao*`、`-ad`（添加/解压对话框）、`-spe`、`-saa`/`-sae`、`-i@<列表文件>`、`-t`（含 `-thash` 哈希归档）、`-m…`、`-v`、`-sdel`、`-scrc…` 等（详见 [docs/CLI.md](docs/CLI.md)）。
  - 进度/取消、密码与覆盖确认、哈希结果输出、Benchmark 日志与速度结果、任务栏进度、Toast 通知。
- **7zipShellExt.dll（Windows 11 新版右键菜单）**
  - `IExplorerCommand` + `IEnumExplorerCommand` 级联菜单（对齐原版 7-Zip 的显示规则）：`Open archive`、`Open archive`（按类型打开 `*`/`#`/`#:e`/`7z`/`zip`/`cab`/`rar`）、`Extract files...`（解压对话框）、`Extract Here`、`Extract to "<名称>\"`（多选为 `Extract to "*\"`）、`Test archive`、`Add to archive...`、`Add to "<名称>.7z"` / `"<名称>.zip"`、`CRC SHA` 子菜单（CRC-32、CRC-64、XXH64、MD5、SHA-1、SHA-256、SHA-384、SHA-512、SHA3-256、BLAKE2sp、`*`、`SHA-256 -> <名称>.sha256`、`Test archive : Checksum`）。
  - 多选支持；按原版排除表启发式判定归档候选、`name_2` 冲突命名、`-spe` 消除重复文件夹；按选择动态启用/隐藏与生成标题；中英文文案；大选择通过临时列表文件（`-i@`）传参；仅通过 MSIX 清单声明，不写入任何经典 Shell 注册表项。不提供原版的邮件发送项（`Compress and email...` 等）。

## 文档索引

- [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md)：开发指南（环境、构建/测试、分层职责、扩展流程、调试与排查、代码约定）
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)：架构与内部机制（静态注册、数据流、线程/生命周期、设置与 Shell 扩展）
- [docs/UI设计文档.md](docs/UI设计文档.md)：界面设计文档（全部窗口/对话框实机截图与 XAML 节点/事件/源文件对应、默认折叠排查结论）
- [docs/CORE_API.md](docs/CORE_API.md)：`SevenZip::Core` C++ API 参考与示例
- [docs/CLI.md](docs/CLI.md)：7zG 命令行兼容开关说明
- [docs/INSTALL.md](docs/INSTALL.md)：打包、签名、MSIX 安装与发布说明
- [IMPLEMENTATION_PLAN.md](IMPLEMENTATION_PLAN.md)：方案与 Phase 0–6 实施记录
- [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)：第三方声明与许可证

## 仓库结构

```
7zip.WinUI.sln
Directory.Build.props          公共属性、工具集（AppPackageVersion 已移除，包版本见 Package.appxmanifest）与 Windows App SDK 版本
src/7zip.Core/        静态 7-Zip 核心 + Bridge（列表/解压/更新/哈希/基准/命令行解析）
src/7zip.UI/          共享纯 C++ 服务（格式化、路径、设置、本地化、任务栏进度、解压/更新后台服务）
src/7zip.WinUI.Fm/    7zFM.exe（WinUI 3，随包放入 FM\）
src/7zip.WinUI.Gui/   7zG.exe（WinUI 3，随包放入 Gui\）
src/7zip.ShellExt/    7zipShellExt.dll（IExplorerCommand，CommandTable 可单测）
src/7zip.WinUI.Package/  Windows Application Packaging Project（7zip.WinUI.Package.wapproj）、Package.appxmanifest、Assets（Logo、7zip.ico）
tests/7zip.Core.Tests/      Core + UI 服务单元/集成测试
tests/7zip.ShellExt.Tests/  命令表与 Shell 扩展 COM 测试
build/                源码清单生成（gen_sevenzip_sources.py）
docs/                 安装/签名/CLI 文档与第三方许可证副本
Contrib/7zip/         7-Zip 子模块（只读，不修改）
```

## 环境要求

- Windows 11（22H2+ 推荐；右键菜单需要 Win11）
- Visual Studio 2022/2026（MSVC v143/v145，C++ 桌面与 WinUI 工具）
- Windows SDK 10.0.26100；NuGet 自动还原 Windows App SDK 2.7.2 与 C++/WinRT
- .NET SDK 10（MSBuild/NuGet 还原需要）
- Python 3.10+（仅重新生成 7-Zip 源码清单时需要，构建与打包不需要）
- 克隆时拉取子模块：`git clone --recursive <repo>` 或 `git submodule update --init --recursive`

## 构建

在 “Developer PowerShell for VS” 或已配置 MSBuild 的终端中执行：

```powershell
msbuild 7zip.WinUI.sln -t:Restore -p:Configuration=Release -p:Platform=x64
msbuild 7zip.WinUI.sln -p:Configuration=Release -p:Platform=x64 -m
```

其他配置：

```powershell
# Debug x64
msbuild 7zip.WinUI.sln -t:Restore -p:Configuration=Debug -p:Platform=x64
msbuild 7zip.WinUI.sln -p:Configuration=Debug -p:Platform=x64 -m

# Release arm64（交叉编译）
msbuild 7zip.WinUI.sln -t:Restore -p:Configuration=Release -p:Platform=arm64
msbuild 7zip.WinUI.sln -p:Configuration=Release -p:Platform=arm64 -m
```

## 测试

```powershell
.\tests\7zip.Core.Tests\bin\x64\Release\7zip.Core.Tests.exe
.\tests\7zip.ShellExt.Tests\bin\x64\Release\7zip.ShellExt.Tests.exe
```

`7zip.Core.Tests` 覆盖归档列表/解压/更新/哈希/基准/命令行解析/设置与本地化等；`7zip.ShellExt.Tests` 覆盖命令表以及真实加载 `7zipShellExt.dll` 的 `IExplorerCommand` COM 行为。测试仅支持在对应架构主机上运行（CI 在 x64 上运行）。

## 打包与签名

打包由独立的 **Windows Application Packaging Project**（`src\7zip.WinUI.Package\7zip.WinUI.Package.wapproj`）完成，**不使用任何打包脚本**。该工程通过项目设置（`GenerateAppxPackageOnBuild=true`、`EntryPointExe=FM\7zFM.exe`、`AppxBundle`/`AppxBundlePlatforms`、`PackageCertificateKeyFile` 等）驱动 MSIX 打包，并在生成包负载时将 `7zFM.exe`（含 `7zipShellExt.dll`）放入 `FM\`、`7zG.exe` 放入 `Gui\`，同时收入 `Assets\` 与 `Notices\`。`7zip.WinUI.Fm` 与 `7zip.WinUI.Gui` 保持普通 WinUI 3 桌面应用（未打包）配置，可在 VS 中直接启动调试。

```powershell
# 先还原（任选配置/架构）
msbuild 7zip.WinUI.sln -t:Restore -p:Configuration=Release -p:Platform=x64

# 构建解决方案即完成打包（Debug/Release、x64/arm64）
msbuild 7zip.WinUI.sln -p:Configuration=Release -p:Platform=x64 -m
msbuild 7zip.WinUI.sln -p:Configuration=Release -p:Platform=arm64 -m

# 生成 .msixbundle（x64 + arm64，由 AppxBundle=Always + AppxBundlePlatforms=x64|arm64 驱动）
msbuild src\7zip.WinUI.Package\7zip.WinUI.Package.wapproj -p:Configuration=Release -p:Platform=x64 -p:AppxBundle=Always -m
```

产物位于 `artifacts\msix\`：

- 单架构：`7zip.WinUI.Package_1.0.0.0_x64_Test\7zip.WinUI.Package_1.0.0.0_x64.msix`（arm64 对应 `..._arm64_Test\..._arm64.msix`）
- Bundle：`7zip.WinUI.Package_1.0.0.0_Test\7zip.WinUI.Package_1.0.0.0_x64_arm64.msixbundle`

包版本唯一来源为 `src\7zip.WinUI.Package\Package.appxmanifest` 的 `<Identity Version>`；`ProcessorArchitecture` 由 WAP 按构建平台自动生成。签名通过项目/MSBuild 属性指定（`PackageCertificateKeyFile` / `PackageCertificatePassword`，或证书存储中的 `PackageCertificateThumbprint`）：

```powershell
$pfx = (Resolve-Path artifacts\certs\devsign.pfx).Path
msbuild src\7zip.WinUI.Package\7zip.WinUI.Package.wapproj -p:Configuration=Release -p:Platform=x64 `
    -p:PackageCertificateKeyFile=$pfx -p:PackageCertificatePassword=7zip-dev-cert -m
```

（命令行传入的 `PackageCertificateKeyFile` 请使用绝对路径；环境变量方式支持仓库相对路径，CI 会自动转为绝对路径。）

签名与本地安装详见 [docs/INSTALL.md](docs/INSTALL.md)。

## CI

`.github/workflows/winui-build.yml` 包含：

- `build-x64`：Debug/Release x64 构建、运行 Core 与 ShellExt 测试、随构建生成并上传 Debug/Release x64 MSIX；
- `build-arm64`：Release arm64 构建与随构建生成的 MSIX 上传；
- `bundle`：以 `AppxBundle=Always` 构建生成 `.msixbundle` 并上传；
- 配置了签名 secrets 时在构建前写入 `PackageCertificateKeyFile`/`PackageCertificatePassword` 环境变量，MSIX 工具自动签名（`MSIX_SIGN_PFX_BASE64`、`MSIX_SIGN_PASSWORD`，可选 `MSIX_TIMESTAMP_URL`），未配置时生成未签名包；
- 检查 `Contrib/7zip` 子模块未被修改。

## 许可证与署名

本项目实现代码与 7-Zip 核心静态链接，7-Zip 采用 **GNU LGPL**（RAR 解压部分附带 **unRAR** 限制条款）。完整第三方声明与许可证文本见 [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) 与 `docs/licenses/`。分发包的 `Notices\` 目录随包附带这些文件。
