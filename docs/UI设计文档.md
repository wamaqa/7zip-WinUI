# 7zip-WinUI 界面(UI)设计文档

本文档汇总 **7zip-WinUI** 全部界面窗口/对话框的实机截图、设计规范,以及每张截图与对应 XAML / C++ 源文件、节点与事件处理函数的映射关系。
截图位于 [`docs/ui-design/`](ui-design/),均从已安装构建(Release x64 MSIX,Windows 11 中文界面、125% 缩放)的实际运行窗口采集。

> 应用包含两个可执行入口:
> - **7zFM**(`src/7zip.WinUI.Fm`)——文件管理器主窗口,单窗口 + 页内覆盖层(Overlay)承载所有对话框与进度;
> - **7zG**(`src/7zip.WinUI.Gui`)——对话框/进度宿主,单窗口 + 页内覆盖层承载进度、`-ad` 压缩/解压对话框与提示框。

---

## 1. 设计语言与规范

| 维度 | 约定 | 实现位置 |
|------|------|----------|
| 视觉体系 | WinUI 3 / Fluent Design,Windows 默认主题字体与主题资源画笔 | 两个 `MainWindow.xaml` |
| 背景材质 | `MicaBackdrop`(失败时静默回退) | `ApplyBackdrop()`(`Fm/MainWindow.xaml.cpp:3711`、`Gui/MainWindow.xaml.cpp:1519`) |
| 主题 | 跟随系统 / 浅色 / 深色,写入 `RootGrid().RequestedTheme(...)` | `ApplyTheme()`(`Fm:3722`、`Gui:1530`);设置项 `SettingsThemeCombo` |
| 语言 | 中 / 英,由 `UI::ResolveUiLanguage` + `UI::GetUiString(...)` 驱动 | `ApplyLanguage()`、`src/7zip.UI/Localization.*` |
| 窗口标题 | 统一 `7zip-WinUI`;7zG 进行中为 `<百分比>% 正在压缩 - 7zip-WinUI` 等 | `Fm/MainWindow.xaml` `Title`、`UpdateWindowTitle` |
| 对话框形态 | 页内覆盖层:根 `Grid` 直接子元素、`Grid.RowSpan` 覆盖整窗,`Background="#A0000000"` 半透明遮罩 + 居中卡片 | 各 `*Overlay` 节点 |
| 卡片 | `Border`:`CornerRadius="8"`、`Padding="24"`、`ApplicationPageBackgroundThemeBrush` 背景 + `CardStrokeColorDefaultBrush` 1px 描边 | 同上 |
| 主操作按钮 | `Style="{StaticResource AccentButtonStyle}"`,位于卡片右下 | OK / 确定 / 关闭并打开文件夹 等 |
| 图标 | `FontIcon`(Segoe Fluent Icons 字形,如 `&#xE72B;` 后退、`&#xE710;` 添加、`&#xE713;` 设置、`&#xE946;` 关于) | 7zFM 工具栏 |
| 错误文案 | 红色 `Foreground="#C04040"`,默认折叠,出错时显示 | `ProgressMessage`、`CompressErrorText`、`AddDialogErrorText`、`MessageText` |
| 列表行 | `ListView` 固定 5 列(Name / Size / Modified / Attributes / CRC),列头按钮点击排序 | `FileList` + `ItemTemplate`(绑定 `FileItem`) |
| 无障碍 | `AutomationProperties.Name`(按钮 / 输入框),`x:Name` 同时成为 UI Automation 的 `AutomationId` | 两个 `MainWindow.xaml` |
| 窗口尺寸 | 7zFM:恢复 `settings.json` 上次尺寸(默认约 1160×600 DIP);7zG:进度态固定 620×480 DIP;`-ad` 添加对话框显示时临时放大到 900×760 DIP(按 DPI 缩放,不超过屏幕工作区),开始执行后恢复 620×480 | `ApplyWindowSizeFromSettings()`(`Fm:3738`)、`ResizeWindowForContent()` / `ResizeProgressWindow()` / `ResizeAddDialogWindow()`(`Gui:806` 起) |

---

## 2. 窗口 / 对话框总览

| 截图 | 界面 | 宿主窗口 | XAML 根节点 | 主要源文件 |
|------|------|----------|-------------|------------|
| ![7zFM 主窗口](ui-design/01-fm-main.png) | 7zFM 文件管理器主窗口 | 7zFM | `RootGrid` | `src/7zip.WinUI.Fm/MainWindow.xaml`、`MainWindow.xaml.cpp`、`FileItem.h/.cpp` |
| ![添加到压缩包](ui-design/02-fm-add-archive.png) | 7zFM「添加到压缩包」对话框 | 7zFM | `CompressOverlay` | 同上 |
| ![压缩选项](ui-design/03-fm-add-options.png) | 压缩「选项」子对话框(NTFS / 时间) | 7zFM | `CompressOptionsOverlay` | 同上 |
| ![压缩帮助](ui-design/04-fm-add-help.png) | 「添加到压缩包 - 帮助」 | 7zFM | `CompressHelpOverlay` | 同上 |
| ![设置](ui-design/05-fm-settings.png) | 设置对话框 | 7zFM | `SettingsOverlay` | 同上 + `src/7zip.UI/Settings.*` |
| ![关于](ui-design/06-fm-about.png) | 关于 7zip-WinUI | 7zFM | `InfoOverlay` | 同上 + `src/7zip.UI/AppInfo.*` |
| ![7zG 空闲/错误态](ui-design/07-gz-host-idle.png) | 7zG 无参数启动(命令错误态) | 7zG | `RootGrid` | `src/7zip.WinUI.Gui/MainWindow.xaml`、`MainWindow.xaml.cpp` |
| ![7zG 添加对话框](ui-design/08-gz-add-dialog.png) | 7zG `a -ad` 添加到压缩包对话框(窗口放大到 900×760) | 7zG | `AddDialogOverlay` | 同上 |
| ![7zG 压缩选项](ui-design/09-gz-add-options.png) | 7zG 压缩「选项」子对话框 | 7zG | `AddOptionsOverlay` | 同上 |
| ![7zG 压缩帮助](ui-design/10-gz-add-help.png) | 7zG「添加到压缩包 - 帮助」 | 7zG | `AddHelpOverlay` | 同上 |
| ![7zG 解压对话框](ui-design/11-gz-extract-dialog.png) | 7zG `x -ad` 解压对话框 | 7zG | `ExtractDialogOverlay` | 同上 |
| ![7zG 压缩进度](ui-design/13-gz-compress-progress.png) | 7zG 压缩进行中 | 7zG | `RootGrid`(进度态) | 同上 |
| ![7zG 压缩完成](ui-design/12-gz-done.png) | 7zG 压缩完成 | 7zG | `RootGrid`(完成态) | 同上 |
| ![7zG 解压完成](ui-design/14-gz-extract-done.png) | 7zG 解压完成 | 7zG | `RootGrid`(完成态) | 同上 |

> 7zFM 的 `ProgressOverlay`、`PasswordOverlay`、`OverwriteOverlay`、`InputOverlay` 以及 7zG 的 `PasswordOverlay`、`OverwriteOverlay` 为运行期模态提示(无独立静态页面),其节点与事件见 §4.5 / §4.8。

---

## 3. 共享代码与源文件对应

| 文件 | 作用 | 被哪些界面使用 |
|------|------|----------------|
| `src/7zip.WinUI.Fm/MainWindow.xaml`(565 行) | 7zFM 全部界面:工具栏、面包屑、列头、文件列表、状态栏及 10 个覆盖层 | 截图 01–06 |
| `src/7zip.WinUI.Fm/MainWindow.xaml.cpp`(5192 行) | 7zFM 逻辑:导航/排序/筛选、压缩/解压/测试/更新、覆盖层显示与本地化、设置/关于 | 截图 01–06 |
| `src/7zip.WinUI.Fm/MainWindow.xaml.h` | 7zFM 成员、事件处理函数声明 | 同上 |
| `src/7zip.WinUI.Fm/FileItem.h/.cpp`、`App.xaml(.h/.cpp)` | 列表项模型(`IconGlyph/Name/SizeText/ModifiedText/AttributesText/CrcText`)、应用入口 | 截图 01 |
| `src/7zip.WinUI.Gui/MainWindow.xaml`(437 行) | 7zG 全部界面:标题/进度统计卡片/进度条/输出区/按钮组及 6 个覆盖层 | 截图 07–14 |
| `src/7zip.WinUI.Gui/MainWindow.xaml.cpp`(2622 行) | 7zG 逻辑:命令行解析(`RunFromCommandLine`)、进度/完成/错误状态、`-ad` 压缩与解压对话框、哈希/基准输出 | 截图 07–14 |
| `src/7zip.WinUI.Gui/MainWindow.xaml.h`、`App.xaml(.h/.cpp)` | 7zG 成员声明与应用入口 | 同上 |
| `src/7zip.UI/Formatting.*`、`PathUtil.*` | 大小/时间/速度格式化、路径规范化与叶名 | 列表列、统计卡片、对话框默认文件名 |
| `src/7zip.UI/Settings.*` | `settings.json` 持久化(主题、语言、窗口尺寸、排序、显示隐藏文件、默认压缩参数、哈希方法、最近文件) | 05 设置、01 主窗口 |
| `src/7zip.UI/Localization.*` | `UiString` 枚举与中英文文案、`ResolveUiLanguage` | 全部界面 |
| `src/7zip.UI/CompressSettings.*`、`AppInfo.*` | 压缩格式/级别能力表(`GetCompressFormats`、`supportsEncryption` 等)、版本信息 | 02/03/06/08/09 |
| `src/7zip.UI/ExtractService.*`、`UpdateService.*`、`TaskbarProgress.*` | 后台解压/压缩服务、任务栏进度 | 进度覆盖层、7zG 进度窗口 |
| `docs/logo-candidates/big7/export_msix_icons.py`、`src/7zip.WinUI.Package/Assets/` | 开始菜单 / 任务栏 / 窗口图标(`Square150x150Logo.png`、`Square44x44Logo.png`、`StoreLogo.png`、`Wide310x150Logo.png`、`7zip.ico`) | 窗口外观 |

---

## 4. 各界面详述

### 4.1 7zFM 主窗口

![7zFM 主窗口](ui-design/01-fm-main.png)

**布局结构**(`RootGrid` 6 行:`Auto ×4 + * + Auto`):

| 行 | 区域 | 关键节点 | 说明 / 事件 |
|----|------|----------|-------------|
| 0 | 工具栏 | `BackButton` `ForwardButton` `UpButton` `RefreshButton` `AddressBox` `DrivesCombo` `ExtractButton` `TestButton` `AddButton` `AboutButton` `SettingsButton` `FilterBox` | `OnBackClick` `OnForwardClick` `OnUpClick` `OnRefreshClick` `OnAddressQuerySubmitted` `OnDriveChanged` `OnExtractClick` `OnTestClick` `OnAddClick` `OnAboutClick` `OnSettingsClick` `OnFilterChanged`;解压/测试仅在归档内启用(`IsEnabled(m_inArchive)`),添加仅在本地目录启用(`!m_inArchive`) |
| 1 | 面包屑 | `BreadcrumbPanel`(位于横向 `ScrollViewer`) | 由当前位置动态生成路径按钮 |
| 2 | 列头 | `NameHeaderText` `SizeHeaderText` `ModifiedHeaderText` `AttributesHeaderText` `CRCHeaderText` | 均为 `OnSortHeaderClick`(`Tag` = 列名) |
| 4 | 文件列表 | `FileList`(`ListView`,`SelectionMode=Extended`、`CanDragItems`、`ContextFlyout=FileMenuFlyout`) | `OnSelectionChanged` `OnItemDoubleTapped` `OnListKeyDown` `OnDragItemsStarting` `OnContextMenuOpening`;行模板绑定 `FileItem`(`IconGlyph/Name/SizeText/ModifiedText/AttributesText/CrcText`) |
| 5 | 状态栏 | `StatusText`(默认 “Ready”,浏览后为 “N 项”) | `UpdateStatus()` |

- `FileList` 必须放在 `*` 行(行 4):若放在 `Auto` 行,`ListView` 会按全部条目撑高根布局,把状态栏与居中覆盖层挤出窗口(见 `MainWindow.xaml:121` 注释)。
- 拖放:`RootGrid` 的 `DragOver="OnRootDragOver"`、`Drop="OnRootDrop"`。
- 隐藏覆盖层:根 `Grid` 中依次叠放 `ProgressOverlay`、`PasswordOverlay`、`OverwriteOverlay`、`InfoOverlay`、`InputOverlay`、`CompressOverlay`、`CompressOptionsOverlay`、`CompressHelpOverlay`、`SettingsOverlay`,默认全部 `Visibility="Collapsed"`,由代码切换。

### 4.2 「添加到压缩包」及其子对话框(7zFM)

![添加到压缩包](ui-design/02-fm-add-archive.png)

- 节点:`CompressOverlay` → 卡片 `Border`(Width 820、MaxHeight 720)→ 标题 `CompressTitle`/`CompressSubtitle` + 可滚动表单 `ScrollViewer` + 底部按钮栏(`CompressOptionsButton`、`CompressHelpButton`、`CompressOkButton`、`CompressCancelButton`)。
- 表单字段:`ArchiveNameBox`、`ArchiveBrowseButton`、`ArchiveHistoryCombo`、`UpdateModeCombo`、`PathModeCombo`、`FormatCombo`、`LevelCombo`、`MethodCombo`、`DictionaryBox`、`WordSizeBox`、`ThreadsCombo`、`VolumeBox`、`SolidSizeCombo`、`MemUseCombo`、`CompressMemoryText`、`SolidCheck`、`EncryptCheck`、`PasswordBox`、`PasswordConfirmBox`、`HeaderEncCheck`、`LabelEncryptAlgo`/`EncryptAlgoCombo`、`ShowPasswordCheck`、`SfxCheck`、`SharedFilesCheck`、`DeleteSourceCheck`、`AdvancedBox`、`CompressErrorText`。
- 事件:`OnCompressOkClick`(提交压缩)、`OnCompressCancelClick`、`OnCompressOptionsClick` / `OnCompressOptionsOkClick` / `OnCompressOptionsCancelClick`(`CompressOptionsOverlay`)、`OnCompressHelpClick` / `OnCompressHelpCloseClick`(`CompressHelpOverlay`)、`OnCompressFormatChanged`、`OnCompressOptionChanged`、`OnCompressOptionTextChanged`、`OnCompressCheckChanged`、`OnShowPasswordChanged`、`OnSfxCheckChanged`、`OnArchiveBrowseClick`、`OnArchiveHistoryChanged`。
- 联动规则(`RefreshCompressFormatUi`):
  - 加密相关(`LabelEncryptAlgo` / `EncryptAlgoCombo` / `ShowPasswordCheck`)在格式 `supportsEncryption == false` 时折叠;`HeaderEncCheck` 仅在 `supportsHeaderEncryption`(7z)时显示;
  - `MethodCombo`、`SolidCheck`、`SolidSizeCombo`、`SfxCheck` 在格式不支持时禁用(`IsEnabled(...)`),不隐藏;
  - `CompressMemoryText` 显示「压缩所需内存 / 解压所需内存 / 系统总内存 / 内存使用限制」估算。

![压缩选项](ui-design/03-fm-add-options.png)

- `CompressOptionsOverlay`(Width 520):`NTFS` 分组 `CompressOptSymLinksCheck`、`CompressOptHardLinksCheck`、`CompressOptAltStreamsCheck`、`CompressOptSecurityCheck`;`Time` 分组 `CompressOptSetArcMTimeCheck`、`CompressOptPreserveATimeCheck`;按钮 `CompressOptionsOkButton` / `CompressOptionsCancelButton`。

![压缩帮助](ui-design/04-fm-add-help.png)

- `CompressHelpOverlay`(Width 640、MaxHeight 580;内容 `ScrollViewer` + `CompressHelpText` + `CompressHelpCloseButton`),说明每个字段与对应的 7-Zip 参数。

### 4.3 设置(SettingsOverlay)

![设置](ui-design/05-fm-settings.png)

| 控件节点 | 设置项 | 持久化字段(`UI::Settings`) | 说明 |
|----------|--------|------------------------------|------|
| `SettingsThemeCombo` | 主题 | `theme`(System/Light/Dark) | 确认后 `ApplyTheme()` 立即生效(`RootGrid().RequestedTheme`) |
| `SettingsLanguageCombo` | 语言 | `language`(System/zh/en) | 确认后 `ApplyLanguage()` 重建中英文文案 |
| `SettingsShowHiddenCheck` | 显示隐藏文件 | `showHidden` | 刷新文件列表过滤 |
| `SettingsFormatCombo` | 默认压缩格式 | 默认压缩设置 | 同步到下次打开「添加到压缩包」 |
| `SettingsLevelCombo` | 默认压缩级别 | 默认压缩设置 | 同上 |
| `SettingsHashMethodsBox` | 默认哈希算法 | 默认哈希方法 | 用于 CRC SHA / 校验和测试 |

- 按钮:`SettingsOkButton` → `OnSettingsOkClick`(写 `settings.json` 并应用);`SettingsCancelButton` → `OnSettingsCancelClick`。
- 打开:`OnSettingsClick` 读取当前设置回填;`Esc` 快捷键关闭(`OnSettingsCancelClick` 路径)。

### 4.4 关于(InfoOverlay)

![关于](ui-design/06-fm-about.png)

- `InfoOverlay`:`InfoTitle`、`InfoText`、`InfoCloseButton`(`OnInfoCloseClick`);由 `OnAboutClick` 填充内容并显示、`OnInfoCloseClick` 隐藏。
- 内容:应用版本(`UI::AppInfo`)、7-Zip 核心版本(26.06)、架构(x64)、`WinUI 3 / Windows App SDK 2.7.2 / C++/WinRT`、许可证说明(LGPL + unRAR 限制)。
- `InfoOverlay` 同时被右键菜单「属性」复用(显示选中项信息,标题改为「属性」)。

### 4.5 7zFM 运行期模态覆盖层(未附截图)

| 覆盖层 | 默认 | 节点 | 事件 | 显示时机 |
|--------|------|------|------|----------|
| `ProgressOverlay` | Collapsed | `ProgressTitle` `ProgressItem` `ProgressBar` `ProgressStatus` `ProgressMessage`(红字,默认折叠) `CancelProgressButton` `CloseProgressButton`(默认折叠) `OpenFolderButton`(默认折叠) | `OnCancelProgressClick` `OnCloseProgressClick` `OnOpenFolderClick` | 解压 / 测试 / 压缩进行中;`StartExtractProgress`(约 `Fm:1869`)、`StartUpdateProgress`(约 `Fm:3436`)切换按钮可见性;完成后显示关闭与「打开文件夹」(仅解压出目录时) |
| `PasswordOverlay` | Collapsed | `PasswordTitle` `PasswordMessage` `PasswordInput` `PasswordOkButton` `PasswordCancelButton` | `OnPasswordOkClick` `OnPasswordCancelClick` `OnPasswordKeyDown` | 加密归档需要密码(`PromptPasswordBlocking`,`Fm:2088`) |
| `OverwriteOverlay` | Collapsed | `OverwriteTitle` `OverwriteText` `OverwriteYesButton` `OverwriteYesToAllButton` `OverwriteAutoRenameButton` `OverwriteNoToAllButton` `OverwriteNoButton` `OverwriteCancelButton` | `OnOverwriteButtonClick`(按 `Tag` 区分) | 目标文件已存在(`Fm:2122`) |
| `InputOverlay` | Collapsed | `InputTitle` `InputHint` `InputBox` `InputOkButton` `InputCancelButton` | `OnInputOkClick` `OnInputCancelClick` `OnInputKeyDown` | 重命名 / 新建文件夹 / 新建文件 / 复制到等文本输入(`Fm:3027`) |

### 4.6 7zG 主窗口(进度 / 完成 / 错误)

![7zG 压缩进行中](ui-design/13-gz-compress-progress.png)
![7zG 压缩完成](ui-design/12-gz-done.png)
![7zG 解压完成](ui-design/14-gz-extract-done.png)
![7zG 空闲/错误态](ui-design/07-gz-host-idle.png)

**布局结构**(`Gui/MainWindow.xaml`):

| 区域 | 节点 | 说明 |
|------|------|------|
| 标题区 | `TitleText`(“7zip-WinUI”)、`SubtitleText`(“正在压缩 / 已提取 / 测试 / 哈希 / 基准测试”等) | `TitleText` 同时用于窗口标题前缀(进行中显示百分比) |
| 当前归档 | `ArchiveText` | 无归档时为空 |
| 统计卡片(`Border`) | 左列:`ElapsedRow`(已用时间)、`RemainingRow`(剩余时间)、`FilesRow`(文件);右列:`TotalSizeRow`(总大小)、`SpeedRow`(速度)、`ProcessedRow`(已处理)、`PackedRow`(压缩后大小)、`RatioRow`(压缩率) | `ConfigureStatRows()`(`Gui:611`):基准测试隐藏 `RemainingRow`/`FilesRow`/`TotalSizeRow`;仅压缩(Add/Update)显示 `PackedRow`/`RatioRow` |
| 状态文本 | `StatusText`、`CurrentItemText` | 阶段描述 + 当前文件 |
| 进度条 | `ProgressBar`(进行中 Visible,错误态 Collapsed) | 取消后置为不确定进度 |
| 输出区 | `MessageText`(红字,默认 Collapsed,错误/哈希/基准输出)、`OutputScroll` > `OutputText`(等宽字体,默认 Collapsed) | 哈希结果、基准日志等显示在此;`AppendMessage` / `OnHashDone` 等控制 |
| 按钮区 | `OpenFolderButton`(Accent,默认 Collapsed)、`CancelButton`(进行中 Visible)、`CloseButton`(完成后 Visible) | `OnOpenFolderClick` `OnCancelClick` `OnCloseClick` |

- 窗口固定 620×480 DIP(`ResizeProgressWindow`,`Gui:797`),`RootGrid.Loaded` 后居中(`CenterWindowOnScreen`, `Gui:820`)。
- 状态切换:`ShowProgressUi`(`Gui:558`)、`OnDone` / `StartOperation`、`ShowCommandError`(无参数或命令行错误时输出 “Command line error: …” 并显示「关闭」,见截图 07)。

### 4.7 7zG `-ad` 压缩 / 解压对话框

![7zG 添加对话框](ui-design/08-gz-add-dialog.png)
![7zG 压缩选项](ui-design/09-gz-add-options.png)
![7zG 压缩帮助](ui-design/10-gz-add-help.png)
![7zG 解压对话框](ui-design/11-gz-extract-dialog.png)

- `AddDialogOverlay`(Width 820、MaxHeight 720):由 `ShowAddDialog(...)` 在 `7zG.exe a -ad …` 时显示。显示时会调用 `ResizeAddDialogWindow()` 把窗口放大到 900×760 DIP(按 DPI 缩放并夹到屏幕工作区)后居中,避免对话框被 620×480 的进度窗口裁切;点击「确定」进入压缩进度(`ShowProgressUi`)或取消关闭时恢复 620×480。表单结构与 7zFM `CompressOverlay` 对应(Archive / 更新方式 / 路径模式 / 格式 / 等级 / 方法 / 字典 / 字长 / 线程 / 分卷 / 固实 / 内存限制 / `AddDialogMemoryText` / 加密 / 头加密 / 加密算法 / 显示密码 / SFX / 共享文件 / 完成后删除源文件 / 参数 / `AddDialogErrorText`),底部 `AddDialogOptionsButton`、`AddDialogHelpButton`、`AddDialogOkButton`、`AddDialogCancelButton`。
- 事件:`OnAddDialogOkClick`、`OnAddDialogCancelClick`、`OnAddDialogFormatChanged`、`OnAddDialogOptionChanged`、`OnAddDialogOptionTextChanged`、`OnAddDialogCheckChanged`、`OnAddDialogShowPasswordChanged`、`OnAddDialogSfxCheckChanged`、`OnAddDialogBrowseClick`、`OnAddDialogHistoryChanged`、`OnAddDialogOptionsClick` / `OnAddDialogOptionsOkClick` / `OnAddDialogOptionsCancelClick`、`OnAddDialogHelpClick` / `OnAddDialogHelpCloseClick`。
- 格式联动 `RefreshAddDialogFormatUi`(`Gui:1843`):`AddDialogEncryptAlgoLabel` / `AddDialogEncryptAlgoCombo` / `AddDialogShowPasswordCheck` 随 `supportsEncryption` 折叠;`AddDialogHeaderEncCheck` 随 `supportsHeaderEncryption` 折叠。
- `AddOptionsOverlay`(Width 520):`AddOptSymLinksCheck`、`AddOptHardLinksCheck`、`AddOptAltStreamsCheck`、`AddOptSecurityCheck`、`AddOptSetArcMTimeCheck`、`AddOptPreserveATimeCheck`。
- `AddHelpOverlay`(Width 640、MaxHeight 580):`AddHelpText` + `AddHelpCloseButton`,与 7zFM 帮助同文。
- `ExtractDialogOverlay`(Width 520):`ExtractDialogTitle`、`ExtractDialogArchiveText`、`ExtractDialogPathBox`(目标文件夹)、`ExtractDialogOverwriteCombo`(覆盖模式)、`ExtractDialogOkButton` / `ExtractDialogCancelButton`;由 `7zG.exe x -ad …` 触发(`ShowExtractDialog`),确定后进入进度态。

### 4.8 7zG 运行期模态覆盖层(未附截图)

| 覆盖层 | 默认 | 节点 | 事件 |
|--------|------|------|------|
| `PasswordOverlay` | Collapsed | `PasswordTitle` `PasswordMessage` `PasswordInput` `PasswordOkButton` `PasswordCancelButton` | `OnPasswordOkClick` `OnPasswordCancelClick` `OnPasswordKeyDown` |
| `OverwriteOverlay` | Collapsed | 与 7zFM 相同的一组按钮 | `OnOverwriteButtonClick` |

---

## 5. 「默认展示被折叠」排查结论

排查方法:① 对两个 `MainWindow.xaml` / `.xaml.cpp` 中全部 `Visibility="Collapsed"`、`Collapsed|Visible` 切换点与 `IsEnabled` 逻辑做静态审计;② 在已安装构建上用 UI Automation 逐个打开 7zFM / 7zG 的对话框,并用 `PrintWindow(..., PW_RENDERFULLCONTENT)` 抓取各自窗口截图(即 §2 截图)。

| 界面 | 默认显示是否完整 | 说明 |
|------|------------------|------|
| 7zFM 主窗口 | ✅ 完整 | 工具栏、面包屑、列头、文件列表、状态栏均可见 |
| 7zFM `CompressOverlay` / `CompressOptionsOverlay` / `CompressHelpOverlay` | ✅ 完整 | 820 宽卡片在主窗口(默认约 1160×600 DIP)内完整显示,表单超出高度时内部 `ScrollViewer` 滚动 |
| 7zFM `SettingsOverlay` / `InfoOverlay` | ✅ 完整 | 560 宽卡片居中显示全部字段 |
| 7zFM `ProgressOverlay` / `PasswordOverlay` / `OverwriteOverlay` / `InputOverlay` | ✅ 正常 | 默认 Collapsed 属预期;显示时内容完整 |
| 7zG 进度 / 完成 / 错误态窗口 | ✅ 完整 | 620×480 窗口与内容匹配;`RemainingRow/FilesRow/TotalSizeRow`(基准测试)、`PackedRow/RatioRow`(非压缩)按模式折叠为设计行为 |
| 7zG `AddOptionsOverlay`(520) / `ExtractDialogOverlay`(520) | ✅ 完整 | 宽度小于窗口 |
| 7zG `AddDialogOverlay`(820×720) | ✅ 已修复 | 排查时发现:7zG 窗口固定 620×480,`ShowAddDialog` 未调整窗口,对话框左右及上下被裁掉。修复后显示时窗口放大到 900×760 并居中,完整显示(截图 08) |
| 7zG `AddHelpOverlay`(640×580) | ✅ 已修复 | 随 `AddDialogOverlay` 的窗口放大一并完整显示(截图 10) |

**结论与修复记录**
1. 7zFM 侧未发现默认展示被折叠的问题;所有「默认 Collapsed」均只用于运行期提示(进度/密码/覆盖确认/输入/错误红字/完成后按钮),由状态机按预期显示。
2. **已修复 7zG `-ad` 对话框被裁切(默认折叠)的问题**(`src/7zip.WinUI.Gui/MainWindow.xaml.cpp`、`MainWindow.xaml.h`):
   - 新增 `ResizeWindowForContent(widthDip, heightDip)`:按 `RootGrid().XamlRoot().RasterizationScale()` 计算像素尺寸,并夹到主显示器工作区,避免小屏被放大到屏幕外;`ResizeProgressWindow()` 改为调用它(620×480)。
   - 新增 `ResizeAddDialogWindow()`(900×760):`ShowAddDialog` 末尾置 `m_addDialogOpen = true` 并调用它 + `CenterWindowOnScreen()`;`RootGrid.Loaded` 根据 `m_addDialogOpen` 选择进度窗口或添加对话框尺寸(兼容命令行启动、Loaded 晚于 `ShowAddDialog` 的顺序)。
   - `ShowProgressUi`(进入压缩/解压/测试进度)置 `m_addDialogOpen = false` 并调用 `ResizeProgressWindow()` + `CenterWindowOnScreen()`,使点击「确定」开始执行后窗口恢复 620×480 的紧凑进度布局。
   - 实机验证(Release x64 重新打包并重新注册布局):`7zG.exe a -ad …` 窗口 900×760,「添加到压缩包」、帮助、选项均完整显示;点击「确定」后窗口恢复 620×480,完成态正常;截图 08/09/10 已用修复后的画面替换。
3. 说明:`AddDialogOverlay` 表单内容高度略大于卡片可视区时仍由内部 `ScrollViewer` 滚动(与 7zFM 同一套布局),底部按钮栏固定在卡片底部始终可见。

---

## 6. 截图采集说明

- 采集环境:Windows 11(2560×1440,125% 显示缩放),已安装的 Release x64 MSIX(`artifacts/msix/7zip.WinUI.Package_1.0.0.0_x64_Test`,开发模式布局注册),界面语言中文。
- 采集方式:对目标进程主窗口句柄调用 `PrintWindow(hwnd, hdc, PW_RENDERFULLCONTENT=2)`,仅截取应用窗口客户区(含页内覆盖层),不包含桌面与其他窗口;7zG `-ad` 场景用 `7zG.exe a -ad …`、`7zG.exe x -ad …` 触发,进度/完成场景用 60 MB 随机数据压缩/解压复现。
- 图片未做任何修图,仅按窗口实际像素保存(7zFM 1453×753;7zG 进度/完成态 620×480,`-ad` 添加对话框相关 900×760,均为 100% 缩放下的像素尺寸)。
