# 7zG 命令行兼容说明

`7zG.exe` 保持与原版 7zG 接近的命令行形式：`7zG.exe <命令> [开关...] <归档> [文件...]`。

## 支持的命令

| 命令 | 说明 |
|---|---|
| `x` | 解压（保留路径） |
| `e` | 解压（平铺到输出目录） |
| `t` | 测试压缩包 |
| `a` | 添加到压缩包 / 新建压缩包 |
| `u` | 更新压缩包中的变更文件 |
| `d` | 从压缩包删除条目（支持通配符） |
| `rn` | 重命名归档内条目，参数为成对的 `旧名 新名` |
| `h` | 计算文件/目录哈希 |
| `b` | 基准测试（可选位置参数为迭代次数） |

## 常用开关

| 开关 | 说明 |
|---|---|
| `-o<目录>` | 解压输出目录 |
| `-p<密码>` | 提供密码；裸 `-p` 在需要时提示输入 |
| `-y` | 对所有询问回答“是”（如覆盖） |
| `-aoa` / `-aos` / `-aou` / `-aot` | 覆盖模式：全部覆盖 / 跳过 / 自动重命名 / 自动重命名 |
| `-t<格式>` | 归档类型（如 `-t7z`、`-tzip`） |
| `-m<属性>[=<值>]` | 压缩/基准方法属性，可重复；例如 `-mx=9`、`-m0=LZMA2`、`-mmt=4`、`-mhe=on`、`-mem=AES256` |
| `-v<大小>` | 分卷大小（`b/k/m/g/t` 后缀），可重复 |
| `-scrc[方法,方法...]` | 哈希算法（`h` 命令），如 `-scrcSHA256,CRC32`；`-scrc*` 表示所有支持的算法；省略时使用设置中的默认哈希算法 |
| `-sdel` | 压缩成功后删除源文件（移动入归档） |
| `-ad` | `a`：先显示“添加到压缩包”对话框（路径/格式/级别/密码）；`x`/`e`：先显示解压对话框（输出目录/覆盖模式） |
| `-saa` / `-sae` | `-saa`：归档名没有扩展名时追加格式扩展名（`hash` → `.sha256`）；`-sae`：不追加 |
| `-spe` | 解压时消除与输出目录同名的重复根文件夹（Extract to 菜单使用） |
| `-i@<列表文件>` / `-i!<列表文件>` | 从列表文件按行读取待处理项目（UTF-16LE 带 BOM 或 UTF-8） |
| `-thash` | 哈希归档类型：`a -thash <x.sha256> <文件...>` 生成 SHA-256 校验文件；`t -thash <x.sha256>` 按其中哈希校验文件 |
| `--` | 之后的参数不再按开关解析 |
| `-bso*` / `-bsp*` / `-bse*` / `-ai*` / `-an` / 其它 `-s*` | 为兼容脚本调用而忽略 |

## 示例

```powershell
7zG.exe x -o"D:\out" -y "D:\archive.7z"
7zG.exe t "D:\archive.zip"
7zG.exe a -tzip -mx=9 "D:\out.zip" "D:\file1.txt" "D:\folder"
7zG.exe rn "D:\archive.7z" old.txt new.txt
7zG.exe d "D:\archive.7z" "*.tmp"
7zG.exe h -scrcSHA256,CRC32 "D:\file.bin"
7zG.exe b -mm=Deflate:x1 -mmt=1 -mtimems=500 1
7zG.exe a -ad -saa -- "D:\data\backup" "D:\file1.txt" "D:\folder"
7zG.exe x -ad -spe "D:\archive.7z" -o"D:\archive"
7zG.exe a -thash -sae -- "D:\data\file.bin.sha256" "D:\data\file.bin"
7zG.exe t -thash "D:\data\file.bin.sha256"
7zG.exe a -t7z -sae -i@"C:\Temp\list.lst" -- "D:\data\big.7z"
```

说明：暂未实现 `l`（列表，可由 7zFM 替代）、`i`（信息）以及 MAPI 邮件发送命令（原版右键菜单中的 `Compress and email...` 等邮件项因此不提供）。`7zFM.exe` 支持 `--open <归档路径> [-t<类型>]`（`-t` 可为 `7z`/`zip`/`cab`/`rar`/`*`/`#`/`#:e`，用于“Open archive as …”菜单项）。
