# Core C++ API 参考（`CoreApi.h`）

头文件：`src/7zip.Core/CoreApi.h`（命名空间 `SevenZip::Core`）。只依赖标准 C++ 头（`<string>`、`<vector>`、`<functional>`、`<cstdint>`），不暴露 7-Zip 或 WinRT 类型。

通用约定：

- **同步阻塞**：所有函数在调用线程执行并阻塞到完成；耗时函数（`ListArchive`/`ExtractArchive`/`UpdateArchive`/`ComputeHashes`/`RunBenchmark`）不要在 UI 线程直接调用。
- **回调线程**：回调在调用线程（通常是工作线程）中触发。UI 层需自行切换回 UI 线程。
- **路径/字符串**：全部使用 UTF-16 `std::wstring`；`FILETIME` 以 64 位整数（`dwHighDateTime<<32 | dwLowDateTime`）表示。
- **取消**：回调 `isCanceled()` 被轮询；返回 `true` 后函数返回 `canceled=true`、`ok=false`、`exitCode=255`。
- **退出码**：`0` 成功；`1` 完成但有警告/非致命错误；`2` 致命错误/未预期异常；`7` 参数或输入用户错误；`255` 用户取消。
- **异常安全**：公开函数不抛 C++ 异常，错误通过结果结构返回。

---

## 1. 版本与校验

```cpp
std::wstring Get7ZipVersion();          // 例如 L"26.06"
std::uint32_t Crc32(const void* data, std::size_t size); // 标准 CRC-32
```

`Crc32` 会惰性初始化 CRC 表；其他函数内部通过 `Internal::GetCodecs()` 初始化 CRC32/CRC64 表与编解码器注册表。

---

## 2. 文件系统

```cpp
struct FileEntry {
    std::wstring name;
    std::wstring fullPath;
    bool isDir = false;
    bool isReparsePoint = false;
    std::uint64_t size = 0;
    std::uint64_t mtime = 0, ctime = 0, atime = 0; // FILETIME
    std::uint32_t attributes = 0;                  // Win32 FILE_ATTRIBUTE_*
};

struct DirectoryListing {
    bool ok = false;
    std::wstring error;
    std::vector<FileEntry> entries; // 不含 "." / ".."，未排序
};

DirectoryListing ListDirectory(const std::wstring& directoryPath);
```

- 目录路径不存在、非目录或不可访问时 `ok=false` 且 `error` 为系统错误文本。
- 枚举使用 7-Zip 的 `NFind::CEnumerator`（支持长路径/重解析点属性）。

```cpp
struct DriveInfo {
    std::wstring rootPath;     // "C:\\"
    std::wstring displayName;  // "Local Disk (C:)" / "Label (D:)"
    std::wstring volumeLabel;
    std::wstring fileSystem;
    std::uint64_t totalBytes = 0;
    std::uint64_t freeBytes = 0;
    std::uint32_t driveType = 0; // DRIVE_FIXED / DRIVE_REMOVABLE / ...
};
std::vector<DriveInfo> GetDrives();

bool IsDirectory(const std::wstring& path);
bool PathExists(const std::wstring& path);
```

---

## 3. 归档列表

```cpp
// password 非空时写入密码；previousFailed=true 表示上一次密码失败。
// 返回 false 表示取消。没有回调且需要密码时视为取消/失败。
using PasswordCallback = std::function<bool(std::wstring& password, bool previousFailed)>;

struct ArchiveEntry {
    std::wstring path;   // 归档内路径，文件夹无末尾分隔符，分隔符统一为 '\\'
    std::wstring name;   // 叶名
    bool isDir = false;
    bool encrypted = false;
    bool crcDefined = false;  std::uint32_t crc = 0;
    bool sizeDefined = false; std::uint64_t size = 0;
    bool packedSizeDefined = false; std::uint64_t packedSize = 0;
    bool mtimeDefined = false; std::uint64_t mtime = 0; // FILETIME
    bool attribDefined = false; std::uint32_t attributes = 0;
    std::wstring method; // kpidMethod（目录为空）
};

struct ArchiveListing {
    bool ok = false;
    bool canceled = false;
    std::wstring error;
    std::wstring formatName; // 例如 "7z"、"zip"
    std::vector<ArchiveEntry> entries;
};

ArchiveListing ListArchive(const std::wstring& archivePath, PasswordCallback passwordCallback = nullptr, const std::wstring& archiveType = {});
bool IsArchiveFile(const std::wstring& archivePath, PasswordCallback passwordCallback = nullptr);
```

- 使用 `CArchiveLink::Open_Strict` 尝试所有已注册格式；支持多卷（`.001`）与嵌套归档（返回最内层归档条目）。
- 加密头部的 7z/zip 会触发 `passwordCallback`；用户取消时 `canceled=true`。
- 打开失败时 `error` 为可读文本（如 `"Cannot open the file as archive"`、`"Cannot open encrypted archive. Wrong password?"`）。
- `archiveType` 可强制归档类型，语义同 7-Zip `-t`：`"7z"`、`"zip"`、`"*"`、`"#"`、`"#:e"` 等（经原版 `ParseOpenTypes`）；空 = 自动探测。
- Core 还会注册 7-Zip 的内存 `hash` 归档处理器（`Codecs_AddHashArcHandler`）：`ListArchive(path, nullptr, L"hash")` 及 `UpdateArchive` 的 `format = L"hash"` 可读写 `.sha256` 校验文件。
- `IsArchiveFile` 等价于 `ListArchive(...).ok`；目录返回 `false`。

示例：

```cpp
using namespace SevenZip::Core;
auto listing = ListArchive(path, [](std::wstring& pwd, bool retry) {
    return PromptUserForPassword(retry, pwd);
});
if (!listing.ok) { /* listing.canceled ? 用户取消 : listing.error */ }
```

---

## 4. 解压与测试

```cpp
enum class OverwriteMode { Ask = 0, Overwrite, Skip, AutoRename };
enum class OverwriteAnswer { Yes = 0, YesToAll, No, NoToAll, AutoRename, Cancel };

struct OverwriteQuery {
    std::wstring existingPath;
    bool existingTimeDefined = false; std::uint64_t existingTime = 0;
    bool existingSizeDefined = false; std::uint64_t existingSize = 0;
    std::wstring newPath; // 归档内条目路径
    bool newTimeDefined = false; std::uint64_t newTime = 0;
    bool newSizeDefined = false; std::uint64_t newSize = 0;
};

struct ExtractRequest {
    std::wstring archivePath;
    std::wstring outputDir; // 非 testMode 时必填（空则返回 exitCode 7）；不存在会被创建
    OverwriteMode overwriteMode = OverwriteMode::Ask;
    bool testMode = false;  // 测试压缩包完整性；忽略 outputDir
    bool extractFlat = false; // true = "e" 模式：不保留归档内路径，全部写入 outputDir
    bool passwordDefined = false;
    std::wstring password;
    std::vector<std::wstring> items; // 归档内路径或通配符；空 = 全部
    std::wstring archiveType;        // 强制归档类型（-t 语法；空 = 自动）；如 "hash" 用于校验 .sha256
    bool eliminateDuplicateFolder = false; // -spe：消除与输出目录同名的重复根文件夹
};

struct ExtractProgress {
    std::uint64_t totalBytes = 0;      // 0 表示未知
    std::uint64_t completedBytes = 0;
    std::uint32_t totalFiles = 0;      // 0 表示未知
    std::uint32_t completedFiles = 0;
    std::wstring currentItem;
};

struct ExtractCallbacks {
    std::function<bool()> isCanceled;
    PasswordCallback getPassword;
    std::function<OverwriteAnswer(const OverwriteQuery&)> askOverwrite; // Ask 模式下同步询问
    std::function<void(const ExtractProgress&)> onProgress;            // 约 50ms 节流
    std::function<void(const std::wstring&)> onMessage;                // 非致命错误/提示
};

struct ExtractResult {
    bool ok = false;
    bool canceled = false;
    bool testMode = false;
    int exitCode = 0;
    std::wstring errorMessage;
    std::uint64_t files = 0, folders = 0, unpackSize = 0, packSize = 0;
    std::uint32_t warnings = 0, errors = 0;
};

ExtractResult ExtractArchive(const ExtractRequest& request, const ExtractCallbacks& callbacks);
```

行为说明：

- **覆盖模式**：`Overwrite`/`Skip`/`AutoRename` 由 7-Zip 内部处理；`Ask` 时对每个已存在文件调用 `askOverwrite`。`YesToAll/NoToAll` 由 7-Zip 记录并在后续生效；`Cancel` 使整个操作取消（`canceled=true`）。若 `Ask` 模式未提供 `askOverwrite`，默认返回 `AutoRename`（避免静默覆盖）。
- **密码**：若 `passwordDefined=true`，第一次请求密码直接使用该密码（不弹提示）；之后/未提供时通过 `getPassword` 询问。无 `getPassword` 回调且已提供密码时重用该密码。
- **条目过滤**：`items` 通过 7-Zip wildcard `CCensor` 匹配；传入目录路径（如 `sub`）会包含整个子树。
- **输出目录中的 `*`**：`outputDir` 里的 `*` 会按原版 7zG 默认行为替换为归档默认名（`OutDirMode = k_ReplaceAsterisk`），例如 `C:\out\*` → `C:\out\<archive>`；`eliminateDuplicateFolder`（`-spe`）对应 `CExtractOptions::ElimDup`。
- **错误处理**：非 `S_OK` 的条目结果/消息累加 `errors` 并触发 `onMessage`；最终 `ok=false, exitCode=2`（若 `hr==S_OK` 但有错误也记为 `2`）。`onMessage` 的首条错误同时用于 `errorMessage`。成功结束时最后一条进度会把 `completedBytes` 对齐到 `totalBytes`（若已知）。
- 返回的 `files/folders/unpackSize/packSize` 来自 7-Zip `CDecompressStat`。

示例（带取消、覆盖确认与密码提示的工作线程执行）：

```cpp
ExtractRequest req;
req.archivePath = L"C:\\a\\file.7z";
req.outputDir = L"C:\\out";
req.overwriteMode = OverwriteMode::Ask;

ExtractCallbacks cb;
cb.isCanceled = [&]{ return cancelFlag.load(); };
cb.getPassword = [&](std::wstring& pwd, bool retry) { return AskUiBlocking(retry, pwd); };
cb.askOverwrite = [&](const OverwriteQuery& q) {
    return AskOverwriteUiBlocking(q); // 返回 OverwriteAnswer
};
cb.onProgress = [&](const ExtractProgress& p) { /* 投递到 UI 线程 */ };

ExtractResult r = ExtractArchive(req, cb);
```

---

## 5. 更新（新建/添加/更新/删除/重命名）

```cpp
enum class UpdateAction { Add = 0, Update, Delete, Rename };

struct CompressProperty { std::wstring name; std::wstring value; };

struct CompressOptions {
    std::wstring format;        // "7z"、"zip"、"tar"、"gzip"、"bzip2"、"xz"…；空 = 按扩展名/既有格式/默认 7z
    int level = -1;             // 0..9；-1 默认
    std::wstring method;        // 例如 "LZMA2"、"Deflate"、"Copy"；空 = 默认
    std::wstring dictionarySize;// 例如 "16m"
    std::wstring wordSize;      // 例如 "64"
    int solid = -1;             // -1 默认，0 关，1 开（仅支持固实的格式）
    int threads = -1;           // -1 默认，0 单线程，>0 线程数
    bool encryptHeaders = false;// 7z 头/文件名加密
    bool zipAes = false;        // zip 使用 AES-256（否则 ZipCrypto）
    std::wstring password;
    bool passwordDefined = false;
    bool askPassword = false;   // 需要密码时通过 getPassword 提示（如 -p 裸开关）
    std::vector<std::uint64_t> volumeSizes; // 分卷字节数（生成 .001,.002…）
    std::vector<CompressProperty> properties; // 原始 -m 属性（最后追加，覆盖便捷字段）
};

struct RenamePair { std::wstring oldName, newName; }; // 归档内路径

struct UpdateRequest {
    std::wstring archivePath;
    UpdateAction action = UpdateAction::Add;
    std::vector<std::wstring> items;
    // Add/Update: 磁盘路径（文件、目录、通配符）；Delete: 归档内部路径；Rename: 忽略
    std::vector<RenamePair> renames;
    bool wildcardItems = true;     // 仅 Delete：是否将 items 作为通配符解析（UI 精确选择时设 false）
    bool deleteAfterCompressing = false; // 仅 Add：归档成功后删除源磁盘文件（移动）
    CompressOptions compress;
};

struct UpdateProgress {
    std::wstring phase; // "Scanning files" / "Adding files" / "Updating archive" / "Deleting items" / "Deleting source files" …
    std::uint64_t totalBytes = 0, completedBytes = 0;
    std::wstring currentItem;
};

struct UpdateCallbacks {
    std::function<bool()> isCanceled;
    PasswordCallback getPassword;
    std::function<void(const UpdateProgress&)> onProgress;
    std::function<void(const std::wstring&)> onMessage;
};

struct UpdateResult {
    bool ok = false;
    bool canceled = false;
    int exitCode = 0;
    std::wstring errorMessage;
    std::uint64_t archiveSize = 0;  // FinishArchive 报告的输出归档大小
    std::uint32_t numVolumes = 0;
    std::uint32_t added = 0, updated = 0, deleted = 0, skipped = 0, errors = 0;
};

UpdateResult UpdateArchive(const UpdateRequest& request, const UpdateCallbacks& callbacks);
```

### 5.1 动作语义

| `action` | `items` / `renames` | 7-Zip 动作集合 | 说明 |
|---|---|---|---|
| `Add` | 磁盘路径 | `k_ActionSet_Add` | 目标不存在则新建；存在则添加/替换同名条目并保留其它条目。支持 `deleteAfterCompressing` |
| `Update` | 磁盘路径 | `k_ActionSet_Update` | 仅更新新增/变更文件 |
| `Delete` | 归档内部路径（可选通配符） | `k_ActionSet_Delete` | 不扫描磁盘；`wildcardItems=false` 按精确路径删除 |
| `Rename` | `renames`（成对旧/新路径） | `k_ActionSet_Update` + `RenamePairs` | 支持文件与文件夹（递归前缀重命名） |

### 5.2 `CompressOptions` → 7-Zip 方法属性

| 字段 | 属性名 | 值示例 |
|---|---|---|
| `level` | `x` | `9`、`0` |
| `method` | `0` | `LZMA2`、`Deflate`、`Copy` |
| `dictionarySize` | `d` | `16m` |
| `wordSize` | `fb` | `64` |
| `solid` | `s`（仅格式支持固实时） | `on` / `off` |
| `threads` | `mt` | 关闭时 `off`，否则线程数 |
| `encryptHeaders` | `he`（格式为 7z 或未指定时） | `on` |
| `zipAes` | `em`（仅 `format=="zip"`） | `AES256` |
| `properties` | 原样追加 | `{name, value}` |

- **数据加密**由“提供密码”触发（`passwordDefined=true` 或 `askPassword` 且用户提供密码时 `CryptoGetTextPassword2` 返回已定义）；未加密归档不会无故弹密码提示。
- 更新既有加密归档时，打开/读取阶段通过 `Open_CryptoGetTextPassword` / `CryptoGetTextPassword` 走 `getPassword` 回调（或使用 `compress.password`）。
- 输出归档路径：`Add`/`Update` 对既有归档支持原格式写回；格式由 `compress.format` 或既有归档决定。`Delete`/`Rename` 必须作用于已存在归档。
- **分卷**：`volumeSizes` 非空时输出为 `archivePath` 派生名 + `.001/.002…`（若 `archivePath` 带扩展名则为 `name.7z.001`）。对已存在的多卷归档进行更新会被拒绝。
- **重命名**：`oldName` 必须在归档内存在；对文件夹 `dir`→`folder` 会同时迁移其子项路径（`folder\child`）。
- 错误信息聚合 `CUpdateErrorInfo`（消息、系统错误、文件名）与回调 `onMessage`；`ok=true` 且 `errors>0` 时 `exitCode=1` 并给出 `"Completed with warnings"`。

示例：

```cpp
// 新建/添加 7z 并设置密码与分卷
UpdateRequest req;
req.archivePath = L"D:\\backup.7z";
req.action = UpdateAction::Add;
req.items = { L"D:\\data\\a.txt", L"D:\\data\\folder" };
req.compress.format = L"7z";
req.compress.level = 9;
req.compress.passwordDefined = true;
req.compress.password = L"secret";
req.compress.volumeSizes = { 64ull << 20 };
auto r = UpdateArchive(req, callbacks);

// 删除与重命名
req = {}; req.archivePath = L"D:\\backup.7z"; req.action = UpdateAction::Delete;
req.items = { L"folder", L"b.txt" }; req.wildcardItems = false;
UpdateArchive(req, callbacks);

req = {}; req.archivePath = L"D:\\backup.7z"; req.action = UpdateAction::Rename;
req.renames = { { L"a.txt", L"renamed.txt" } };
UpdateArchive(req, callbacks);
```

---

## 6. 哈希计算

```cpp
struct HashValue { std::wstring name, hex; };

struct HashRequest {
    std::vector<std::wstring> methods; // {"CRC32","SHA256"}；空 = 默认 CRC32；"*" = 所有已注册哈希器
    std::vector<std::wstring> items;   // 磁盘路径（文件/目录/通配符），至少一个
    bool preserveATime = false;
    bool openShareForWrite = false;
};

struct HashEntry {
    std::wstring path; // 7-Zip 报告的逻辑路径（含相对前缀）
    bool isDir = false;
    std::uint64_t size = 0;
    std::vector<HashValue> hashes;
};

struct HashProgress {
    std::wstring phase; // "Scanning files" / "Hashing files"
    std::uint64_t totalBytes = 0, completedBytes = 0;
    std::uint64_t totalFiles = 0, completedFiles = 0;
    std::wstring currentItem;
};

struct HashCallbacks {
    std::function<bool()> isCanceled;
    std::function<void(const HashProgress&)> onProgress;
    std::function<void(const std::wstring&)> onMessage;
    std::function<void(const HashEntry&)> onEntry; // 每个文件完成后触发（目录不产生 entry）
};

struct HashResult {
    bool ok = false;
    bool canceled = false;
    int exitCode = 0;
    std::wstring errorMessage;
    std::vector<HashEntry> entries;
    std::vector<HashValue> totalHashes; // 汇总摘要（k_HashCalc_Index_DataSum）
    std::uint64_t files = 0, dirs = 0, totalBytes = 0, errors = 0;
};

HashResult ComputeHashes(const HashRequest& request, const HashCallbacks& callbacks);
```

- 可用方法名取决于注册的哈希器：`CRC32`、`CRC64`、`XXH64`、`MD5`、`SHA1`、`SHA256`、`SHA384`、`SHA512`、`SHA3-256`、`BLAKE2sp` 等（不区分大小写）；不支持的方法返回 `E_NOTIMPL` → `exitCode=2`、`errorMessage` 非空。
- 摘要字符串规则与 7-Zip 一致：`<= 8` 字节为大写逆序十六进制（如 CRC32 `352441C2`），`> 8` 字节为小写十六进制。
- **汇总语义**：7-Zip 的 `DataSum` 由 `CHasherState::AddDigest` 累加逐文件摘要；对 CRC32/CRC64 而言是逐文件 CRC 之和（模 2^32/2^64），**不是**把所有文件拼接后的哈希。
- 单文件打开失败（`OpenFileError`）不中止其它文件：回调返回 `S_FALSE` 让 `HashCalc` 继续，错误计入 `errors`/`onMessage`；最终 `ok=true, exitCode=1` 若仅有非致命错误。
- 输入 `items` 为空返回 `exitCode=7`。

示例：

```cpp
HashRequest req;
req.items = { L"D:\\file.bin" };
req.methods = { L"CRC32", L"SHA256" };
auto r = ComputeHashes(req, {});
for (const auto& e : r.entries)
    for (const auto& h : e.hashes)
        printf("%ls: %ls\n", h.name.c_str(), h.hex.c_str());
```

---

## 7. 基准测试

```cpp
struct BenchmarkRequest {
    // 原始 -m 属性（7-Zip 属性名，不带 "-m" 前缀）：
    //   {"m", "Deflate:x1"}  方法掩码（CLI 写作 -mm=Deflate:x1）
    //   {"mt", "1"}          线程数/多线程测试（"*" 运行多线程组合）
    //   {"ds", "26"} / {"df", "26"}  起始字典 log2 大小
    //   {"timems", "100"} / {"time", "1"} 每项测试时间
    //   {"file", "C:\\data.bin"}      用指定文件作为数据源
    std::vector<CompressProperty> properties;
    std::uint32_t iterations = 1;
};

struct BenchmarkProgress {
    std::wstring phase; // "Compressing" / "Decompressing"
    std::uint64_t elapsedMs = 0;
    std::uint64_t processedBytes = 0;
    std::wstring currentLine; // 最近日志文本
};

struct BenchmarkEntry {
    bool decode = false;
    std::uint64_t unpackSize = 0, packSize = 0; // 总处理量（已乘迭代数）
    std::uint64_t speedBytesPerSec = 0;
    std::uint32_t cpuUsagePercent = 0;
    std::uint64_t iterations = 0;
};

struct BenchmarkCallbacks {
    std::function<bool()> isCanceled;
    std::function<void(const BenchmarkProgress&)> onProgress; // 约 100ms 节流
    std::function<void(const std::wstring&)> onLogLine;       // 每行日志文本
};

struct BenchmarkResult {
    bool ok = false;
    bool canceled = false;
    int exitCode = 0;
    std::wstring errorMessage;
    std::vector<BenchmarkEntry> entries; // 每个 final 的压缩/解压结果
    std::wstring logText;                // 完整日志（\r\n 分隔）
};

BenchmarkResult RunBenchmark(const BenchmarkRequest& request, const BenchmarkCallbacks& callbacks);
```

- 复用 7-Zip `Bench()` 的 `CBenchProgressInfo`；`speedBytesPerSec` 由 `CBenchInfo::GetSpeed(UnpackSize * NumIterations)` 计算；CPU 占用为 `Benchmark_GetUsage_Percents(GetUsage())`（0–100+ 百分比整数）。
- 取消：`onProgress`/`onLogLine` 的处理以及 `CheckBreak` 均会观察 `isCanceled()`，命中后 `canceled=true`、`exitCode=255`。
- 基准测试仅支持 7-Zip 内置测试方法集合（`LZMA`、`LZMA2`、`Deflate`、`Deflate64`、`BZip2`、`PPMD` 等），方法掩码支持通配符（如 `*`、`Deflate:*`）。
- `Decoding error` 等内部失败由 `Bench()` 返回 `S_FALSE`，此时 `ok=false`、`exitCode=2`、`errorMessage="Decoding error during benchmark"`。

示例：

```cpp
BenchmarkRequest req;
req.properties = { { L"m", L"Deflate:x1" }, { L"mt", L"1" }, { L"timems", L"100" } };
req.iterations = 1;
BenchmarkCallbacks cb;
cb.onLogLine = [&](const std::wstring& line) { /* 追加到日志 UI */ };
auto r = RunBenchmark(req, cb);
for (const auto& e : r.entries) {
    // e.decode ? 解压 : 压缩；e.speedBytesPerSec；e.cpuUsagePercent
}
```

---

## 8. 命令行解析

```cpp
enum class CommandType {
    None, Extract /*x*/, ExtractFlat /*e*/, Test /*t*/, Add /*a*/, Delete /*d*/,
    Update /*u*/, Rename /*rn*/, List /*l*/, Benchmark /*b*/, Hash /*h*/, Info /*i*/
};

struct ParsedCommandLine {
    bool ok = false;
    std::wstring error;
    CommandType command = CommandType::None;
    std::wstring archivePath;
    std::vector<std::wstring> items;      // 条目/源文件/位置参数（b 时为迭代次数）
    std::vector<RenamePair> renames;      // rn 的成对旧/新名
    std::wstring outputDir; bool outputDirSpecified = false;
    std::wstring password; bool passwordSpecified = false;
    bool askPassword = false;             // 裸 -p
    bool yesToAll = false;                // -y
    OverwriteMode overwriteMode = OverwriteMode::Ask;
    bool overwriteModeForced = false;     // -aoa/-aos/-aou/-aot
    std::wstring archiveType;             // -t<type>
    std::vector<CompressProperty> methodProperties; // -m<name>[=<value>]
    std::vector<std::uint64_t> volumeSizes;         // -v<size>
    std::vector<std::wstring> hashMethods;          // -scrc...
    bool deleteAfterCompressing = false;            // -sdel
};

ParsedCommandLine ParseCommandLine(const std::vector<std::wstring>& args); // 不含 argv[0]
std::vector<std::wstring> SplitCommandLine(const std::wstring& commandLine); // 含 [0]=程序路径
```

解析规则要点：

- 开关以 `-` 开头且出现在 `--` 之前；`--` 之后全部视为位置参数。
- 第一个位置参数是命令（`rn` 为两个字符）；需要归档的命令第二个位置参数是归档路径；其余位置参数为条目/源文件；`rn` 将其作为成对旧/新名称（奇数个报错）。
- `-m` 后内容按第一个 `=` 拆成属性名/值（无 `=` 则值为空）；例如 `-mx=9` → `{x,9}`、`-mx9` → `{x9,""}`（由 7-Zip 处理器解析）、`-m0=LZMA2` → `{0,LZMA2}`、`-mmt=4` → `{mt,4}`、`-mem=AES256` → `{em,AES256}`。
- `-v` 解析大小：数字 + 可选后缀 `b/k/m/g/t`（1024 进制）；0 或非法后缀报错。
- `-scrc` 后可跟逗号分隔方法列表或 `*`；裸 `-scrc` 等价于 `CRC32`。
- 为兼容脚本调用，`-b*`、`-s*`（除 `-sdel`/`-scrc`）被忽略；其他未知开关返回 `ok=false` 与 `error`。

示例：

```cpp
auto args = SplitCommandLine(GetCommandLineW());
args.erase(args.begin()); // 去掉程序路径
auto cli = ParseCommandLine(args);
if (!cli.ok) { /* cli.error */ }
if (cli.command == CommandType::Extract) { /* 用 cli.archivePath/outputDir/password/... 构造 ExtractRequest */ }
```

---

## 9. 与 UI 线程协作的推荐模式

Core 的阻塞回调（密码/覆盖）在 UI 应用中不能直接在 UI 线程等待，推荐模式（与 `7zFM`/`7zG` 实现一致）：

```cpp
// 工作线程调用：把请求投递到 UI 线程并阻塞等待结果
bool PromptPasswordBlocking(bool previousFailed, std::wstring& out)
{
    auto request = std::make_shared<PasswordPromptRequest>(); // 内含 std::promise
    auto future = request->promise.get_future();
    if (!dispatcher.TryEnqueue([this, request, previousFailed] {
            if (!alive->load()) { request->Resolve(false, L""); return; }
            ShowPasswordOverlay(request, previousFailed); // 用户点击后 Resolve
        }))
        return false;
    auto [ok, value] = future.get();
    if (!ok) return false;
    out = std::move(value);
    return true;
}
```

- 确保工作线程不持有 UI 对象；通过 `std::atomic<bool>` 存活标志在窗口关闭后让入队 lambda 立即返回。
- 关闭窗口时先解析所有未决提示（返回取消），再取消并 `join` 工作线程。
- 或直接使用 `UI::ExtractService` / `UI::UpdateService`，它们负责线程创建、取消标志合并与 `Wait()`。
