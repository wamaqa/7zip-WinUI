#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace SevenZip::Core
{
    // Version string of the statically linked 7-Zip core (from Contrib/7zip/C/7zVersion.h).
    std::wstring Get7ZipVersion();

    // Smoke-test helper: CRC-32 of a byte buffer using 7-Zip's CrcCalc.
    std::uint32_t Crc32(const void* data, std::size_t size);

    // ------------------------------------------------------------------
    // Local file system
    // ------------------------------------------------------------------

    struct FileEntry
    {
        std::wstring name;
        std::wstring fullPath;
        bool isDir = false;
        bool isReparsePoint = false;
        std::uint64_t size = 0;
        std::uint64_t mtime = 0; // FILETIME (100ns units since 1601-01-01 UTC)
        std::uint64_t ctime = 0;
        std::uint64_t atime = 0;
        std::uint32_t attributes = 0;
    };

    struct DirectoryListing
    {
        bool ok = false;
        std::wstring error;
        std::vector<FileEntry> entries;
    };

    // Enumerates a local directory (dot entries excluded). Entries are not sorted.
    DirectoryListing ListDirectory(const std::wstring& directoryPath);

    struct DriveInfo
    {
        std::wstring rootPath;     // e.g. "C:\"
        std::wstring displayName;  // e.g. "Local Disk (C:)"
        std::wstring volumeLabel;
        std::wstring fileSystem;
        std::uint64_t totalBytes = 0;
        std::uint64_t freeBytes = 0;
        std::uint32_t driveType = 0; // Win32 DRIVE_* value
    };

    std::vector<DriveInfo> GetDrives();

    // Returns true if the path exists and is a directory.
    bool IsDirectory(const std::wstring& path);

    // Returns true if the path exists (file or directory).
    bool PathExists(const std::wstring& path);

    // ------------------------------------------------------------------
    // Archives
    // ------------------------------------------------------------------

    // Called when an archive needs a password (from the worker thread).
    // previousFailed is true when the password was already tried and rejected.
    // Return false (or an empty password) to cancel.
    using PasswordCallback = std::function<bool(std::wstring& password, bool previousFailed)>;

    struct ArchiveEntry
    {
        std::wstring path;   // path inside the archive; folders end with no separator
        std::wstring name;   // leaf name
        bool isDir = false;
        bool encrypted = false;
        bool crcDefined = false;
        std::uint32_t crc = 0;
        bool sizeDefined = false;
        std::uint64_t size = 0;
        bool packedSizeDefined = false;
        std::uint64_t packedSize = 0;
        bool mtimeDefined = false;
        std::uint64_t mtime = 0; // FILETIME
        bool attribDefined = false;
        std::uint32_t attributes = 0;
        std::wstring method;
    };

    struct ArchiveListing
    {
        bool ok = false;
        bool canceled = false;
        std::wstring error;
        std::wstring formatName; // e.g. "7z", "zip"
        std::vector<ArchiveEntry> entries;
    };

    // Opens an archive and returns its full item list. For multi-volume or
    // nested archives the innermost archive's items are returned.
    // archiveType forces the archive format like 7-Zip's -t switch ("7z", "zip",
    // "*", "#", "#:e", ...). Empty = detect from the file contents/extension.
    ArchiveListing ListArchive(const std::wstring& archivePath, PasswordCallback passwordCallback = nullptr, const std::wstring& archiveType = {});

    // Returns true if the file can be opened as an archive by any handler.
    bool IsArchiveFile(const std::wstring& archivePath, PasswordCallback passwordCallback = nullptr);

    // ------------------------------------------------------------------
    // Extraction / testing
    // ------------------------------------------------------------------

    enum class OverwriteMode
    {
        Ask = 0,
        Overwrite,
        Skip,
        AutoRename,
    };

    enum class OverwriteAnswer
    {
        Yes = 0,
        YesToAll,
        No,
        NoToAll,
        AutoRename,
        Cancel,
    };

    struct OverwriteQuery
    {
        std::wstring existingPath;
        bool existingTimeDefined = false;
        std::uint64_t existingTime = 0;
        bool existingSizeDefined = false;
        std::uint64_t existingSize = 0;

        std::wstring newPath; // path inside the archive
        bool newTimeDefined = false;
        std::uint64_t newTime = 0;
        bool newSizeDefined = false;
        std::uint64_t newSize = 0;
    };

    struct ExtractRequest
    {
        std::wstring archivePath;
        std::wstring outputDir; // ignored in test mode
        OverwriteMode overwriteMode = OverwriteMode::Ask;
        bool testMode = false;
        // True for the "e" command: extract all items directly into outputDir without paths.
        bool extractFlat = false;
        bool passwordDefined = false;
        std::wstring password;
        // Archive item paths (or wildcards) to process; empty = all items.
        std::vector<std::wstring> items;
        // Forces the archive type like 7-Zip's -t switch (used by "t -thash").
        std::wstring archiveType;
        // 7-Zip's -spe: eliminate the duplicate root folder that matches the output folder name.
        bool eliminateDuplicateFolder = false;
    };

    struct ExtractProgress
    {
        std::uint64_t totalBytes = 0; // 0 = unknown
        std::uint64_t completedBytes = 0;
        std::uint32_t totalFiles = 0; // 0 = unknown
        std::uint32_t completedFiles = 0;
        std::wstring currentItem;     // current operation item (path inside archive)
    };

    struct ExtractCallbacks
    {
        // Return true to abort the operation.
        std::function<bool()> isCanceled;
        // Password prompt (synchronous). Return false to abort.
        PasswordCallback getPassword;
        // Overwrite prompt (synchronous), called when OverwriteMode == Ask.
        std::function<OverwriteAnswer(const OverwriteQuery&)> askOverwrite;
        // Progress notification (throttled by the core, ~20 updates/sec).
        std::function<void(const ExtractProgress&)> onProgress;
        // Non-fatal message (warning/error text) emitted during extraction.
        std::function<void(const std::wstring&)> onMessage;
    };

    struct ExtractResult
    {
        bool ok = false;
        bool canceled = false;
        bool testMode = false;
        int exitCode = 0; // 0 ok, 1 warnings, 2 fatal, 7 command line/user error, 255 user break
        std::wstring errorMessage;
        std::uint64_t files = 0;
        std::uint64_t folders = 0;
        std::uint64_t unpackSize = 0;
        std::uint64_t packSize = 0;
        std::uint32_t warnings = 0;
        std::uint32_t errors = 0;
    };

    ExtractResult ExtractArchive(const ExtractRequest& request, const ExtractCallbacks& callbacks);

    // ------------------------------------------------------------------
    // Archive update (create / add / update / delete / rename)
    // ------------------------------------------------------------------

    enum class UpdateAction
    {
        Add = 0,   // add files to an archive (creates the archive if it does not exist)
        Update,    // update changed/new files in an archive
        Delete,    // delete selected archive items
        Rename,    // rename archive items using `renames`
    };

    struct CompressProperty
    {
        std::wstring name;
        std::wstring value;
    };

    // 7-Zip's "Update mode" (Add dialog). Maps to NUpdateArchive action sets.
    enum class UpdateMode
    {
        AddAndReplace = 0, // add and replace files (k_ActionSet_Add)
        UpdateAndAdd,      // update and add files (k_ActionSet_Update)
        FreshenExisting,   // freshen existing files only (k_ActionSet_Fresh)
        Synchronize,       // synchronize archive contents (k_ActionSet_Sync)
    };

    // How disk paths are stored inside the archive ("Path mode" in the Add dialog).
    enum class UpdatePathMode
    {
        Relative = 0, // relative to the selected items' parent folder (default)
        Full,         // keep the drive prefix and the whole path (k_FullPath)
        Absolute,     // absolute path tree in the archive (k_AbsPath, "full path mode")
    };

    // Compression settings for creating/updating archives.
    // The convenience fields are translated into 7-Zip method properties; raw
    // `properties` are appended afterwards (so command-line -m switches win).
    struct CompressOptions
    {
        std::wstring format;           // "7z", "zip", "tar", ...; empty = existing format or default (7z)
        int level = -1;                // -mx: 0 (store) .. 9 (ultra); -1 = default
        std::wstring method;           // stream-0 codec name, e.g. "LZMA2", "Deflate", "Copy"
        std::wstring dictionarySize;   // e.g. "16m", "64m" (property "d")
        std::wstring wordSize;         // e.g. "64" (property "fb")
        int solid = -1;                // -1 default, 0 = off, 1 = on (property "s", 7z)
        std::wstring solidSize;        // solid block size, e.g. "64m" or "off" (property "s"); overrides `solid`
        int threads = -1;              // -1 default, 0 = off (single-thread), >0 = thread count (property "mt")
        std::wstring memUse;           // memory usage limit, e.g. "80%" or "2g" (property "memuse")
        bool compressSharedFiles = false; // -ssw: open source files for shared write (OpenShareForWrite)
        bool encryptHeaders = false;   // 7z header encryption (property "he" = on)
        bool zipAes = false;           // zip AES-256 encryption (property "em" = AES256)
        std::wstring password;
        bool passwordDefined = false;
        bool askPassword = false;      // prompt for a password when the handler needs one
        std::vector<std::uint64_t> volumeSizes; // -v sizes in bytes
        std::vector<CompressProperty> properties; // raw method properties
        // SFX mode: path to the SFX module (e.g. 7z.sfx). Non-empty enables SFX creation.
        // When SFX mode is used the archive path should end with ".exe".
        std::wstring sfxModule;
        // Extra archive options from the Add dialog's "Options" dialog.
        bool storeSymLinks = false;    // store symbolic links (7z)
        bool storeHardLinks = false;   // store hard links (7z)
        bool storeAltStreams = false;  // store alternate data streams (7z)
        bool storeSecurity = false;    // store NTFS security (7z)
        bool setArcMTime = false;      // set archive time to latest file time
        bool preserveATime = false;    // do not change source files' last access time
    };

    struct RenamePair
    {
        std::wstring oldName; // archive-internal path
        std::wstring newName; // archive-internal path
    };

    struct UpdateRequest
    {
        std::wstring archivePath;
        UpdateAction action = UpdateAction::Add;
        // Add/Update: disk paths (files, directories, wildcards) to add/update.
        // Delete: archive-internal paths to delete.
        // Rename: ignored (see `renames`).
        std::vector<std::wstring> items;
        std::vector<RenamePair> renames;
        // For Delete: treat item paths as wildcard patterns (true for CLI, false for exact UI selection).
        bool wildcardItems = true;
        // Delete successfully archived disk source files afterwards (move into archive).
        bool deleteAfterCompressing = false;
        // Update mode (Add/Update actions) and archive path mode.
        UpdateMode updateMode = UpdateMode::AddAndReplace;
        UpdatePathMode pathMode = UpdatePathMode::Relative;
        CompressOptions compress;
    };

    struct UpdateProgress
    {
        std::wstring phase;           // "Scanning files", "Adding files", "Updating archive", ...
        std::uint64_t totalBytes = 0;
        std::uint64_t completedBytes = 0;
        std::uint64_t totalItems = 0;     // 0 = unknown; from SetNumItems / scan stats
        std::uint64_t completedItems = 0; // items processed so far
        std::uint64_t processedBytes = 0; // uncompressed bytes processed (ratio info; 0 = unknown)
        std::uint64_t packedBytes = 0;    // compressed output bytes (ratio info; 0 = unknown)
        std::wstring currentItem;
    };

    struct UpdateCallbacks
    {
        std::function<bool()> isCanceled;
        PasswordCallback getPassword;
        std::function<void(const UpdateProgress&)> onProgress;
        std::function<void(const std::wstring&)> onMessage;
    };

    struct UpdateResult
    {
        bool ok = false;
        bool canceled = false;
        int exitCode = 0; // 0 ok, 1 warnings, 2 fatal, 7 command line/user error, 255 user break
        std::wstring errorMessage;
        std::uint64_t archiveSize = 0;
        std::uint32_t numVolumes = 0;
        std::uint32_t added = 0;
        std::uint32_t updated = 0;
        std::uint32_t deleted = 0;
        std::uint32_t skipped = 0;
        std::uint32_t errors = 0;
    };

    UpdateResult UpdateArchive(const UpdateRequest& request, const UpdateCallbacks& callbacks);

    // ------------------------------------------------------------------
    // Hashing
    // ------------------------------------------------------------------

    struct HashValue
    {
        std::wstring name; // e.g. "CRC32", "SHA256"
        std::wstring hex;  // formatted digest (same rules as 7-Zip: uppercase reversed for <= 8 bytes)
    };

    struct HashRequest
    {
        // Hash method names, e.g. {"CRC32", "SHA256"}; empty = default CRC32; "*" = all registered hashers.
        std::vector<std::wstring> methods;
        // Disk paths (files, directories, wildcards) to hash.
        std::vector<std::wstring> items;
        bool preserveATime = false;
        bool openShareForWrite = false;
    };

    struct HashEntry
    {
        std::wstring path; // path as reported by 7-Zip (relative to the scan prefix)
        bool isDir = false;
        std::uint64_t size = 0;
        std::vector<HashValue> hashes;
    };

    struct HashProgress
    {
        std::wstring phase; // "Scanning files" / "Hashing files"
        std::uint64_t totalBytes = 0;
        std::uint64_t completedBytes = 0;
        std::uint64_t totalFiles = 0;
        std::uint64_t completedFiles = 0;
        std::wstring currentItem;
    };

    struct HashCallbacks
    {
        std::function<bool()> isCanceled;
        std::function<void(const HashProgress&)> onProgress;
        std::function<void(const std::wstring&)> onMessage;
        // Called for each hashed file (or directory when directories are included).
        std::function<void(const HashEntry&)> onEntry;
    };

    struct HashResult
    {
        bool ok = false;
        bool canceled = false;
        int exitCode = 0; // 0 ok, 1 warnings, 2 fatal, 7 user error, 255 user break
        std::wstring errorMessage;
        std::vector<HashEntry> entries;
        std::vector<HashValue> totalHashes; // digests over all data
        std::uint64_t files = 0;
        std::uint64_t dirs = 0;
        std::uint64_t totalBytes = 0;
        std::uint64_t errors = 0;
    };

    HashResult ComputeHashes(const HashRequest& request, const HashCallbacks& callbacks);

    // ------------------------------------------------------------------
    // Benchmark
    // ------------------------------------------------------------------

    struct BenchmarkRequest
    {
        // Raw -m properties using 7-Zip property names (without the "-m" prefix):
        // method mask "m=<name>" (CLI: -mm=<name>), "mt=N", "ds=N"/"df=N",
        // "timems=N", "file=<path>", etc.
        std::vector<CompressProperty> properties;
        std::uint32_t iterations = 1;
    };

    struct BenchmarkProgress
    {
        std::wstring phase; // "Compressing" / "Decompressing"
        std::uint64_t elapsedMs = 0;
        std::uint64_t processedBytes = 0;
        std::wstring currentLine; // latest log text produced by 7-Zip's benchmark printer
    };

    struct BenchmarkEntry
    {
        bool decode = false;
        std::uint64_t unpackSize = 0; // bytes processed (total across iterations)
        std::uint64_t packSize = 0;
        std::uint64_t speedBytesPerSec = 0;
        std::uint32_t cpuUsagePercent = 0;
        std::uint64_t iterations = 0;
    };

    struct BenchmarkCallbacks
    {
        std::function<bool()> isCanceled;
        std::function<void(const BenchmarkProgress&)> onProgress;
        std::function<void(const std::wstring&)> onLogLine;
    };

    struct BenchmarkResult
    {
        bool ok = false;
        bool canceled = false;
        int exitCode = 0;
        std::wstring errorMessage;
        std::vector<BenchmarkEntry> entries;
        std::wstring logText;
    };

    BenchmarkResult RunBenchmark(const BenchmarkRequest& request, const BenchmarkCallbacks& callbacks);

    // ------------------------------------------------------------------
    // Command line (7zG compatible subset)
    // ------------------------------------------------------------------

    enum class CommandType
    {
        None = 0,
        Extract,       // x
        ExtractFlat,   // e
        Test,          // t
        Add,           // a
        Delete,        // d
        Update,        // u
        Rename,        // rn
        List,          // l
        Benchmark,     // b
        Hash,          // h
        Info,          // i
    };

    struct ParsedCommandLine
    {
        bool ok = false;
        std::wstring error;
        CommandType command = CommandType::None;
        std::wstring archivePath;
        std::vector<std::wstring> items; // files/wildcards selecting archive items
        std::vector<RenamePair> renames; // for the "rn" command (old/new pairs)
        std::wstring outputDir;
        bool outputDirSpecified = false;
        std::wstring password;
        bool passwordSpecified = false; // -p<pass> was supplied
        bool askPassword = false;       // bare -p: prompt when needed
        bool yesToAll = false;          // -y
        OverwriteMode overwriteMode = OverwriteMode::Ask;
        bool overwriteModeForced = false;
        std::wstring archiveType;       // -t<type>
        std::vector<CompressProperty> methodProperties; // -m<name>[=<value>] switches
        std::vector<std::uint64_t> volumeSizes;         // -v<size> switches
        std::vector<std::wstring> hashMethods;          // -scrc<methods> switches (h command)
        bool deleteAfterCompressing = false;            // -sdel
        bool showDialog = false;                        // -ad: show the add/extract dialog before running
        bool eliminateDuplicateFolder = false;          // -spe: eliminate duplicate root folder on extract
        bool addExtension = false;                      // -saa: append the format extension to the archive name
        bool noExtension = false;                       // -sae: never append the format extension
    };

    // Parses the argument list (excluding argv[0]) like 7zG.exe does.
    ParsedCommandLine ParseCommandLine(const std::vector<std::wstring>& args);

    // Splits a raw Windows command line (as returned by GetCommandLineW) into
    // arguments using the standard CommandLineToArgvW rules. Element 0 is the
    // program path.
    std::vector<std::wstring> SplitCommandLine(const std::wstring& commandLine);
}
