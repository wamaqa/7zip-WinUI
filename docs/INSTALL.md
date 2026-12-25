# 安装、签名与发布说明

## 1. 生成 MSIX / MSIXBUNDLE

打包由独立的 **Windows Application Packaging Project**（`src\7zip.WinUI.Package\7zip.WinUI.Package.wapproj`，项目名 `7zip.WinUI.Package`）完成，**不需要也不使用任何打包脚本**。该工程通过项目设置（`GenerateAppxPackageOnBuild=true`、`EntryPointExe=FM\7zFM.exe`、`AppxManifest=Package.appxmanifest`）驱动 MSIX 打包，构建时会先构建 `7zip.WinUI.Fm`、`7zip.WinUI.Gui`、`7zip.ShellExt`，再把以下内容收入包内：

- `FM\7zFM.exe`（主应用 `App7zFM`）
- `Gui\7zG.exe`（第二个 WinUI 3 应用 `App7zG`，独立子目录避免 XBF/PRI 资源重名）
- `FM\7zipShellExt.dll`（`ComServer` 指向它）
- `Assets\`（Logo、`7zip.ico`）
- `Notices\`（`THIRD-PARTY-NOTICES.md` 与 `docs\licenses\*`）

先按 [README](../README.md) 还原，然后构建即可（构建产物即包含 MSIX）：

```powershell
# 还原（按需选择配置/架构）
msbuild 7zip.WinUI.sln -t:Restore -p:Configuration=Release -p:Platform=x64

# Release x64（Debug 同理；arm64 改 Platform=arm64）
msbuild 7zip.WinUI.sln -p:Configuration=Release -p:Platform=x64 -m
msbuild 7zip.WinUI.sln -p:Configuration=Release -p:Platform=arm64 -m

# x64 + arm64 MSIXBUNDLE（由项目属性 AppxBundle / AppxBundlePlatforms 控制）
msbuild src\7zip.WinUI.Package\7zip.WinUI.Package.wapproj -p:Configuration=Release -p:Platform=x64 -p:AppxBundle=Always -m
```

说明：

- 产物位于 `artifacts\msix\`：
  - 单架构：`7zip.WinUI.Package_<版本>_x64_Test\7zip.WinUI.Package_<版本>_x64.msix`（Debug 会带 `_Debug` 后缀；arm64 为 `..._arm64_Test\..._arm64.msix`）
  - Bundle：`7zip.WinUI.Package_<版本>_Test\7zip.WinUI.Package_<版本>_x64_arm64.msixbundle`（可能附带语言资源包 `*_language-*.msix`）
  - 同目录下的 `Add-AppDevPackage.ps1`/`Install.ps1` 为 MSIX 工具自动生成的开发安装脚本。WAP 生成的清单只声明 `Windows.Desktop` 目标设备族，本包为 self-contained（不依赖 Windows App SDK 框架包）。
- 包版本唯一来源是 `src\7zip.WinUI.Package\Package.appxmanifest` 的 `<Identity Version>`（当前 `1.0.0.0`），修改版本直接改清单。
- `ProcessorArchitecture` 无需手改：WAP 按构建平台（`x64`/`arm64`）生成最终 `AppxManifest.xml`；两个应用各自保留自己的 `7zFM.pri`/`7zG.pri` 与 XBF 资源（打包时会丢弃 WAP 生成的包根 `resources.pri`，避免与各应用 PRI 冲突导致 XAML 启动失败）。
- `AppxBundle=Never`（默认）时只生成当前平台单包；传 `-p:AppxBundle=Always` 时按 `AppxBundlePlatforms`（默认 `x64|arm64`）同时构建并打包两个架构。命令行覆盖带 `|`/`;` 的属性值时需注意 PowerShell 引号，一般直接使用项目默认值即可。
- 需要跳过打包的快速迭代可传 `-p:GenerateAppxPackageOnBuild=false`。

## 2. 本地开发证书（自签名）

清单的 `Publisher` 为 `CN=SevenZipWinUI`，签名证书 Subject 必须与之匹配。仓库不再提供证书脚本，直接用 PowerShell 生成并信任开发证书即可：

```powershell
# 1) 生成自签名代码签名证书（当前用户证书存储）
$cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject "CN=SevenZipWinUI" `
    -KeyUsage DigitalSignature -FriendlyName "7-Zip WinUI Development Signing" `
    -CertStoreLocation "Cert:\CurrentUser\My" -NotAfter (Get-Date).AddYears(2) `
    -TextExtension @("2.5.29.37={text}1.3.6.1.5.5.7.3.3")

# 2) 导出 PFX（签名用）与 CER（信任用）
New-Item -ItemType Directory -Force -Path artifacts\certs | Out-Null
$pwd = ConvertTo-SecureString -String "7zip-dev-cert" -Force -AsPlainText
Export-PfxCertificate -Cert $cert -FilePath artifacts\certs\devsign.pfx -Password $pwd | Out-Null
Export-Certificate -Cert $cert -FilePath artifacts\certs\devsign.cer | Out-Null

# 3) 信任证书（否则 Add-AppxPackage 会报证书链不受信任）
Import-Certificate -FilePath artifacts\certs\devsign.cer -CertStoreLocation Cert:\CurrentUser\TrustedPeople
Import-Certificate -FilePath artifacts\certs\devsign.cer -CertStoreLocation Cert:\CurrentUser\Root
```

导出文件：

- `artifacts\certs\devsign.pfx`（示例密码 `7zip-dev-cert`，仅用于本地开发，请勿用于正式发布）
- `artifacts\certs\devsign.cer`

## 3. 签名（WinUI 3 MSIX 项目属性）

签名同样由项目/MSBuild 属性驱动（MSIX 工具自动调用 `signtool`/SignAppxPackage 任务），无需单独脚本：

### 方式 A：PFX 文件

命令行传入的 `PackageCertificateKeyFile` 需使用绝对路径（项目会在计算 `Exists()` 时按项目目录解析相对路径），可用 `Resolve-Path` 取得：

```powershell
$pfx = (Resolve-Path artifacts\certs\devsign.pfx).Path
msbuild src\7zip.WinUI.Package\7zip.WinUI.Package.wapproj -p:Configuration=Release -p:Platform=x64 `
    -p:PackageCertificateKeyFile=$pfx `
    -p:PackageCertificatePassword=7zip-dev-cert -m

# Bundle 同理，追加 -p:AppxBundle=Always
msbuild src\7zip.WinUI.Package\7zip.WinUI.Package.wapproj -p:Configuration=Release -p:Platform=x64 `
    -p:AppxBundle=Always `
    -p:PackageCertificateKeyFile=$pfx `
    -p:PackageCertificatePassword=7zip-dev-cert -m
```

也可以通过环境变量 `PackageCertificateKeyFile` 设置（支持仓库相对路径，如 `artifacts\certs\devsign.pfx`）。

设置 `PackageCertificateKeyFile` 且文件存在时，MSIX 工具会自动启用签名（`AppxPackageSigningEnabled` 默认为 true）。也可在 Visual Studio 项目属性页“Package and Publish → Packaging”中配置同样的证书属性。

### 方式 B：使用已安装证书（证书存储中的指纹）

```powershell
msbuild src\7zip.WinUI.Package\7zip.WinUI.Package.wapproj -p:Configuration=Release -p:Platform=x64 `
    -p:AppxPackageSigningEnabled=true `
    -p:PackageCertificateThumbprint=<SHA1-THUMBPRINT> `
    -p:AppxPackageSigningTimestampServerUrl=http://timestamp.digicert.com -m
```

可选时间戳摘要算法：`-p:AppxPackageSigningTimestampDigestAlgorithm=SHA256`。

也可以直接把这些设置写进项目文件（或 `Directory.Build.props`）的 `<PropertyGroup>` 中，例如：

```xml
<PropertyGroup Label="Packaging">
  <PackageCertificateKeyFile>$(RepoRoot)artifacts\certs\devsign.pfx</PackageCertificateKeyFile>
  <PackageCertificatePassword>7zip-dev-cert</PackageCertificatePassword>
</PropertyGroup>
```

## 4. 安装与卸载

```powershell
# 安装单架构包（先确保证书已被信任；允许旁加载开发包）
Add-AppxPackage -Path artifacts\msix\7zip.WinUI.Package_1.0.0.0_x64_Test\7zip.WinUI.Package_1.0.0.0_x64.msix

# 安装 Bundle
Add-AppxPackage -Path artifacts\msix\7zip.WinUI.Package_1.0.0.0_Test\7zip.WinUI.Package_1.0.0.0_x64_arm64.msixbundle

# 若系统缺少 VCLibs 依赖框架，可附加依赖包（位于产物同级 Dependencies\<arch>\）
# Add-AppxPackage -Path <msix> -DependencyPath <Microsoft.VCLibs.*.appx>

# 查看/卸载
Get-AppxPackage -Name SevenZipWinUI
Remove-AppxPackage -Package <PackageFullName>
```

说明：

- 本包为 **full-trust 打包桌面应用**，声明 `runFullTrust` 能力；Windows App SDK 运行时为 self-contained，已随包内 `7zFM`/`Gui\7zG` 分发。
- 清单由 MSIX 工具生成时会声明 `Microsoft.VCLibs.140.00.UWPDesktop` 与 `Microsoft.VCLibs.140.00` 框架依赖（对应产物 `Dependencies\` 目录）；Windows 11 通常已自带，缺失时用 `-DependencyPath` 安装。
- 安装后可通过“开始”菜单或执行别名 `7zFM.exe` / `7zG.exe` 启动；文件资源管理器中常见归档类型将出现 “7zip-WinUI” 菜单与打开方式。
- Windows 11 新版右键菜单仅在 Windows 11 22H2+ 生效；本应用不注册经典右键菜单，也不读写原版 7-Zip 的 `HKCU\Software\7-Zip` 或 `HKCU\Software\Classes` 设置，可与原版 7-Zip 共存。
- 包内设置保存在包私有 `LocalState\settings.json`，卸载时随包清理；开发运行（未安装 MSIX）时回退到 `%LOCALAPPDATA%\SevenZipWinUI\settings.json`。

## 5. CI 签名 Secrets

`.github/workflows/winui-build.yml` 在配置了以下仓库 Secrets 时，会在构建前把 PFX 解码到 `artifacts\certs\sign.pfx` 并设置环境变量 `PackageCertificateKeyFile`/`PackageCertificatePassword`，MSIX 工具在构建时自动签名：

| Secret | 说明 |
|---|---|
| `MSIX_SIGN_PFX_BASE64` | PFX 文件内容的 Base64 编码 |
| `MSIX_SIGN_PASSWORD` | PFX 密码 |
| `MSIX_TIMESTAMP_URL`（可选） | RFC3161 时间戳服务地址 |

生成 Base64：

```powershell
[Convert]::ToBase64String([IO.File]::ReadAllBytes("artifacts\certs\devsign.pfx"))
```

正式发布请使用受信任的代码签名证书（企业内部 CA 或公共代码签名证书）；Microsoft Store 提交由 Partner Center 重新签名，无需在 CI 中签名。

## 6. 正式发布检查清单

1. 更新 `src\7zip.WinUI.Package\Package.appxmanifest` 中的 `<Identity Version>`（当前 `1.0.0.0`）。
2. 运行全部构建与测试（Debug/Release x64、Release arm64）。
3. 通过 `msbuild` 项目属性生成并签名 x64、arm64 MSIX 与 `.msixbundle`。
4. 在干净的 Windows 11 22H2+ 机器上安装验证：启动、文件关联、右键菜单、解压/压缩/哈希/基准、设置持久化。
5. 随发布附上 `THIRD-PARTY-NOTICES.md` 与 `docs/licenses/` 中的许可证文本并遵守 LGPL / unRAR 条款。
