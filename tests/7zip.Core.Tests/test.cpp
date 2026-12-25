#include <cstdio>
#include <cstring>
#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

#include <windows.h>

#include "CoreApi.h"
#include "CompressSettings.h"
#include "Formatting.h"
#include "Localization.h"
#include "PathUtil.h"
#include "Settings.h"

namespace
{
    int g_failures = 0;

    void Check(bool condition, const wchar_t* message)
    {
        if (condition)
        {
            std::wprintf(L"OK: %s\n", message);
        }
        else
        {
            std::fwprintf(stderr, L"FAIL: %s\n", message);
            ++g_failures;
        }
    }

    void CheckEq(const std::wstring& actual, const std::wstring& expected, const wchar_t* what)
    {
        if (actual == expected)
        {
            std::wprintf(L"OK: %s\n", what);
        }
        else
        {
            std::fwprintf(stderr, L"FAIL: %s (got '%s', expected '%s')\n", what, actual.c_str(), expected.c_str());
            ++g_failures;
        }
    }

    std::wstring TempRoot()
    {
        wchar_t buffer[MAX_PATH + 1]{};
        const DWORD len = ::GetTempPathW(MAX_PATH, buffer);
        std::wstring root(buffer, len);
        root += L"7zipWinUI_test_" + std::to_wstring(::GetCurrentProcessId());
        ::CreateDirectoryW(root.c_str(), nullptr);
        return root;
    }

    void DeleteTree(const std::wstring& path)
    {
        WIN32_FIND_DATAW data{};
        const std::wstring pattern = path + L"\\*";
        HANDLE find = ::FindFirstFileW(pattern.c_str(), &data);
        if (find != INVALID_HANDLE_VALUE)
        {
            do
            {
                if (std::wcscmp(data.cFileName, L".") == 0 || std::wcscmp(data.cFileName, L"..") == 0)
                {
                    continue;
                }
                const std::wstring child = path + L"\\" + data.cFileName;
                if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                {
                    DeleteTree(child);
                }
                else
                {
                    ::DeleteFileW(child.c_str());
                }
            } while (::FindNextFileW(find, &data));
            ::FindClose(find);
        }
        ::RemoveDirectoryW(path.c_str());
    }

    bool WriteBinary(const std::wstring& path, const std::vector<std::uint8_t>& data)
    {
        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        if (!stream)
        {
            return false;
        }
        stream.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        return stream.good();
    }

    bool ReadBinary(const std::wstring& path, std::vector<std::uint8_t>& data)
    {
        std::ifstream stream(path, std::ios::binary);
        if (!stream)
        {
            return false;
        }
        data.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
        return true;
    }

    void Put16(std::vector<std::uint8_t>& out, std::uint16_t value)
    {
        out.push_back(static_cast<std::uint8_t>(value & 0xFF));
        out.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    }

    void Put32(std::vector<std::uint8_t>& out, std::uint32_t value)
    {
        out.push_back(static_cast<std::uint8_t>(value & 0xFF));
        out.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
        out.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFF));
        out.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFF));
    }

    struct ZipItem
    {
        std::string name;
        std::vector<std::uint8_t> data;
        bool isDir = false;
        std::uint16_t method = 0;
        std::vector<std::uint8_t> compressed;
    };

    // Builds a simple ZIP archive with stored (uncompressed) entries.
    std::vector<std::uint8_t> BuildZip(const std::vector<ZipItem>& items)
    {
        std::vector<std::uint8_t> zip;
        struct Central
        {
            std::string name;
            std::uint32_t crc;
            std::uint32_t size;
            std::uint32_t offset;
            bool isDir;
            std::uint16_t method;
            std::uint32_t compressedSize;
        };
        std::vector<Central> central;

        for (const ZipItem& item : items)
        {
            const std::uint32_t offset = static_cast<std::uint32_t>(zip.size());
            const std::uint32_t crc = item.data.empty()
                ? 0u
                : SevenZip::Core::Crc32(item.data.data(), item.data.size());
            const std::uint16_t nameLen = static_cast<std::uint16_t>(item.name.size());

            const std::vector<std::uint8_t>& payload = item.compressed.empty() ? item.data : item.compressed;
            Put32(zip, 0x04034b50);
            Put16(zip, 20);
            Put16(zip, 0);
            Put16(zip, item.method);
            Put16(zip, 0); // time
            Put16(zip, 0x21); // date 1980-01-01
            Put32(zip, crc);
            Put32(zip, static_cast<std::uint32_t>(payload.size()));
            Put32(zip, static_cast<std::uint32_t>(item.data.size()));
            Put16(zip, nameLen);
            Put16(zip, 0);
            zip.insert(zip.end(), item.name.begin(), item.name.end());
            zip.insert(zip.end(), payload.begin(), payload.end());

            central.push_back({ item.name, crc, static_cast<std::uint32_t>(item.data.size()), offset, item.isDir, item.method, static_cast<std::uint32_t>(payload.size()) });
        }

        const std::uint32_t centralOffset = static_cast<std::uint32_t>(zip.size());
        for (const Central& entry : central)
        {
            Put32(zip, 0x02014b50);
            Put16(zip, 20);
            Put16(zip, 20);
            Put16(zip, 0);
            Put16(zip, entry.method);
            Put16(zip, 0);
            Put16(zip, 0x21);
            Put32(zip, entry.crc);
            Put32(zip, entry.compressedSize);
            Put32(zip, entry.size);
            Put16(zip, static_cast<std::uint16_t>(entry.name.size()));
            Put16(zip, 0);
            Put16(zip, 0);
            Put16(zip, 0);
            Put16(zip, 0);
            Put32(zip, entry.isDir ? 0x10u : 0u);
            Put32(zip, entry.offset);
            zip.insert(zip.end(), entry.name.begin(), entry.name.end());
        }
        const std::uint32_t centralSize = static_cast<std::uint32_t>(zip.size()) - centralOffset;

        Put32(zip, 0x06054b50);
        Put16(zip, 0);
        Put16(zip, 0);
        Put16(zip, static_cast<std::uint16_t>(central.size()));
        Put16(zip, static_cast<std::uint16_t>(central.size()));
        Put32(zip, centralSize);
        Put32(zip, centralOffset);
        Put16(zip, 0);
        return zip;
    }

    const SevenZip::Core::ArchiveEntry* FindEntry(const std::vector<SevenZip::Core::ArchiveEntry>& entries, const std::wstring& path)
    {
        for (const auto& entry : entries)
        {
            if (entry.path == path)
            {
                return &entry;
            }
        }
        return nullptr;
    }
}

int main()
{
    using namespace SevenZip::Core;

    // ---- version / CRC ----
    const std::wstring version = Get7ZipVersion();
    Check(version.find(L"26.06") != std::wstring::npos, L"7-Zip version contains 26.06");

    const char* crcData = "123456789";
    const std::uint32_t crc = Crc32(crcData, std::strlen(crcData));
    if (crc == 0xCBF43926u)
    {
        std::wprintf(L"OK: CRC32('123456789') = 0x%08X\n", crc);
    }
    else
    {
        std::fwprintf(stderr, L"FAIL: CRC32('123456789') = 0x%08X, expected 0xCBF43926\n", crc);
        ++g_failures;
    }

    // ---- command line parsing ----
    {
        auto parsed = ParseCommandLine({ L"x", L"-oC:\\out", L"-psecret", L"-y", L"archive.7z", L"docs\\a.txt", L"*.log" });
        Check(parsed.ok, L"CLI: -x command parses");
        Check(parsed.command == CommandType::Extract, L"CLI: command is Extract");
        CheckEq(parsed.archivePath, L"archive.7z", L"CLI: archive path");
        CheckEq(parsed.outputDir, L"C:\\out", L"CLI: -o output dir");
        Check(parsed.outputDirSpecified, L"CLI: output dir flagged");
        CheckEq(parsed.password, L"secret", L"CLI: -p password");
        Check(parsed.passwordSpecified, L"CLI: password flagged");
        Check(parsed.yesToAll, L"CLI: -y parsed");
        Check(parsed.items.size() == 2 && parsed.items[0] == L"docs\\a.txt" && parsed.items[1] == L"*.log", L"CLI: item list");

        parsed = ParseCommandLine({ L"t", L"a.zip" });
        Check(parsed.ok && parsed.command == CommandType::Test && parsed.archivePath == L"a.zip", L"CLI: t command");

        parsed = ParseCommandLine({ L"e", L"a.zip", L"-o", L"ignored" });
        Check(!parsed.ok && !parsed.error.empty(), L"CLI: -o without value is an error");

        parsed = ParseCommandLine({ L"x", L"-p", L"-aos", L"-bso0", L"-bsp0", L"-y", L"a.7z" });
        Check(parsed.ok && parsed.askPassword && parsed.overwriteMode == OverwriteMode::Skip && parsed.overwriteModeForced && parsed.yesToAll && parsed.items.empty(), L"CLI: bare -p, -aos, -bso0 accepted");

        parsed = ParseCommandLine({ L"a", L"out.7z", L"file1.txt", L"dir" });
        Check(parsed.ok && parsed.command == CommandType::Add && parsed.archivePath == L"out.7z" && parsed.items.size() == 2, L"CLI: a command");

        parsed = ParseCommandLine({ L"a", L"archive.7z", L"-i*.txt", L"-t7z" });
        Check(parsed.ok && parsed.items.size() == 1 && parsed.items[0] == L"*.txt" && parsed.archiveType == L"7z", L"CLI: -i include and -t type");

        parsed = ParseCommandLine({ L"x", L"a.7z", L"--", L"-notswitch.txt" });
        Check(parsed.ok && parsed.items.size() == 1 && parsed.items[0] == L"-notswitch.txt", L"CLI: -- ends switches");

        parsed = ParseCommandLine({ L"-z", L"x.7z" });
        Check(!parsed.ok && !parsed.error.empty(), L"CLI: unknown switch rejected");

        parsed = ParseCommandLine({});
        Check(!parsed.ok, L"CLI: empty command line rejected");

        parsed = ParseCommandLine({ L"x" });
        Check(!parsed.ok, L"CLI: x without archive rejected");

        parsed = ParseCommandLine({ L"a", L"out.7z", L"-mx=9", L"-m0=LZMA2", L"-mmt=4", L"-mhe=on", L"-v10m", L"-sdel", L"file1.txt" });
        Check(parsed.ok && parsed.command == CommandType::Add && parsed.archivePath == L"out.7z", L"CLI: add with compression switches");
        Check(parsed.methodProperties.size() == 4, L"CLI: four -m properties parsed");
        if (parsed.methodProperties.size() == 4)
        {
            Check(parsed.methodProperties[0].name == L"x" && parsed.methodProperties[0].value == L"9", L"CLI: -mx=9");
            Check(parsed.methodProperties[1].name == L"0" && parsed.methodProperties[1].value == L"LZMA2", L"CLI: -m0=LZMA2");
            Check(parsed.methodProperties[2].name == L"mt" && parsed.methodProperties[2].value == L"4", L"CLI: -mmt=4");
            Check(parsed.methodProperties[3].name == L"he" && parsed.methodProperties[3].value == L"on", L"CLI: -mhe=on");
        }
        Check(parsed.volumeSizes.size() == 1 && parsed.volumeSizes[0] == (10ULL << 20), L"CLI: -v10m volume size");
        Check(parsed.deleteAfterCompressing, L"CLI: -sdel delete after compressing");

        parsed = ParseCommandLine({ L"a", L"out.7z", L"-mx9" });
        Check(parsed.ok && parsed.methodProperties.size() == 1 && parsed.methodProperties[0].name == L"x9" && parsed.methodProperties[0].value.empty(), L"CLI: -mx9 parsed as property x9");

        parsed = ParseCommandLine({ L"a", L"out.7z", L"-v0" });
        Check(!parsed.ok && !parsed.error.empty(), L"CLI: -v0 rejected");
        parsed = ParseCommandLine({ L"a", L"out.7z", L"-v12q" });
        Check(!parsed.ok, L"CLI: invalid volume suffix rejected");

        parsed = ParseCommandLine({ L"rn", L"a.7z", L"old.txt", L"new.txt", L"dir", L"folder" });
        Check(parsed.ok && parsed.command == CommandType::Rename && parsed.archivePath == L"a.7z" && parsed.renames.size() == 2, L"CLI: rn command pairs");
        if (parsed.renames.size() == 2)
        {
            Check(parsed.renames[0].oldName == L"old.txt" && parsed.renames[0].newName == L"new.txt", L"CLI: first rename pair");
            Check(parsed.renames[1].oldName == L"dir" && parsed.renames[1].newName == L"folder", L"CLI: second rename pair");
        }
        parsed = ParseCommandLine({ L"rn", L"a.7z", L"old.txt" });
        Check(!parsed.ok, L"CLI: rn with odd argument count rejected");

        parsed = ParseCommandLine({ L"h", L"-scrcSHA256,MD5", L"file1.txt", L"dir\\*" });
        Check(parsed.ok && parsed.command == CommandType::Hash && parsed.hashMethods.size() == 2 && parsed.hashMethods[0] == L"SHA256" && parsed.hashMethods[1] == L"MD5", L"CLI: h command with -scrc list");
        Check(parsed.items.size() == 2 && parsed.items[0] == L"file1.txt" && parsed.items[1] == L"dir\\*", L"CLI: h command items");
        parsed = ParseCommandLine({ L"h", L"-scrc", L"f.txt" });
        Check(parsed.ok && parsed.hashMethods.size() == 1 && parsed.hashMethods[0] == L"CRC32", L"CLI: -scrc defaults to CRC32");
        parsed = ParseCommandLine({ L"h", L"-scrc*", L"f.txt" });
        Check(parsed.ok && parsed.hashMethods.size() == 1 && parsed.hashMethods[0] == L"*", L"CLI: -scrc* selects all hashers");
        parsed = ParseCommandLine({ L"b", L"-mmt=2", L"-mm=Deflate:x1", L"1" });
        Check(parsed.ok && parsed.command == CommandType::Benchmark && parsed.methodProperties.size() == 2 && parsed.items.size() == 1 && parsed.items[0] == L"1", L"CLI: b command with properties and iterations");

        auto args = SplitCommandLine(L"\"C:\\Program Files\\7-Zip\\7zG.exe\" -x -o\"C:\\My Dir\\out\" \"a b.7z\"");
        Check(args.size() == 4 && args[0] == L"C:\\Program Files\\7-Zip\\7zG.exe" && args[2] == L"-oC:\\My Dir\\out" && args[3] == L"a b.7z", L"CLI: SplitCommandLine quoting");
    }

    // ---- drives ----
    {
        auto drives = GetDrives();
        Check(!drives.empty(), L"GetDrives returns at least one drive");
        if (!drives.empty())
        {
            const auto& d = drives[0];
            Check(d.rootPath.size() >= 3 && d.rootPath[1] == L':' && (d.rootPath[2] == L'\\' || d.rootPath[2] == L'/'), L"GetDrives root path format");
            Check(!d.displayName.empty(), L"GetDrives display name not empty");
        }
    }

    // ---- zip archive fixtures ----
    const std::wstring root = TempRoot();
    const std::wstring zipPath = root + L"\\sample.zip";
    const std::wstring outDir = root + L"\\out";
    const std::wstring outDir2 = root + L"\\out2";
    const std::wstring notArchive = root + L"\\plain.txt";
    ::CreateDirectoryW(outDir.c_str(), nullptr);
    ::CreateDirectoryW(outDir2.c_str(), nullptr);

    const std::string helloText = "Hello, 7-Zip WinUI!\n";
    std::vector<std::uint8_t> binary(1024);
    for (size_t i = 0; i < binary.size(); ++i)
    {
        binary[i] = static_cast<std::uint8_t>(i * 7 + 3);
    }
    std::vector<ZipItem> items{
        { "hello.txt", std::vector<std::uint8_t>(helloText.begin(), helloText.end()), false },
        { "sub/data.bin", binary, false },
        { "empty/", {}, true },
    };
    Check(WriteBinary(zipPath, BuildZip(items)), L"fixture: zip archive written");
    Check(WriteBinary(notArchive, std::vector<std::uint8_t>{ 'n', 'o', 't', ' ', 'a', 'n', ' ', 'a', 'r', 'c', 'h', 'i', 'v', 'e' }), L"fixture: plain file written");

    // ---- list archive ----
    {
        auto listing = ListArchive(zipPath);
        if (!listing.ok) std::fwprintf(stderr, L"  listing error: %s\n", listing.error.c_str());
        Check(listing.ok, L"ListArchive: sample.zip opens");
        CheckEq(listing.formatName, L"zip", L"ListArchive: format name is zip");
        Check(listing.entries.size() == 3, L"ListArchive: three entries");

        const auto* hello = FindEntry(listing.entries, L"hello.txt");
        Check(hello != nullptr, L"ListArchive: hello.txt present");
        if (hello)
        {
            Check(!hello->isDir, L"ListArchive: hello.txt is a file");
            Check(hello->sizeDefined && hello->size == helloText.size(), L"ListArchive: hello.txt size");
            Check(hello->crcDefined && hello->crc == Crc32(helloText.data(), helloText.size()), L"ListArchive: hello.txt CRC");
            Check(hello->mtimeDefined, L"ListArchive: hello.txt has mtime");
            CheckEq(hello->name, L"hello.txt", L"ListArchive: hello.txt leaf name");
        }

        const auto* sub = FindEntry(listing.entries, L"sub\\data.bin");
        Check(sub != nullptr && sub->size == binary.size() && !sub->isDir, L"ListArchive: sub\\data.bin present with size");
        if (sub)
        {
            CheckEq(sub->name, L"data.bin", L"ListArchive: sub\\data.bin leaf name");
        }

        const auto* empty = FindEntry(listing.entries, L"empty");
        Check(empty != nullptr && empty->isDir, L"ListArchive: empty folder entry");

        auto bad = ListArchive(notArchive);
        Check(!bad.ok && !bad.error.empty(), L"ListArchive: non-archive fails with message");

        auto missing = ListArchive(root + L"\\does-not-exist.zip");
        Check(!missing.ok && !missing.error.empty(), L"ListArchive: missing file fails with message");

        Check(IsArchiveFile(zipPath) && !IsArchiveFile(notArchive) && !IsArchiveFile(outDir), L"IsArchiveFile detection");
    }

    // ---- extract ----
    {
        int progressCalls = 0;
        int messageCalls = 0;
        ExtractProgress lastProgress;
        ExtractRequest request;
        request.archivePath = zipPath;
        request.outputDir = outDir;
        ExtractCallbacks callbacks;
        callbacks.onProgress = [&](const ExtractProgress& p) { ++progressCalls; lastProgress = p; };
        callbacks.onMessage = [&](const std::wstring&) { ++messageCalls; };

        auto result = ExtractArchive(request, callbacks);
        if (!result.ok) std::fwprintf(stderr, L"  extract error: %s exit=%d errors=%u\n", result.errorMessage.c_str(), result.exitCode, result.errors);
        Check(result.ok, L"Extract: ok");
        Check(result.exitCode == 0, L"Extract: exit code 0");
        Check(result.files == 2, L"Extract: 2 files");
        Check(result.folders == 1, L"Extract: 1 folder");
        Check(result.errors == 0 && messageCalls == 0, L"Extract: no errors/messages");
        Check(progressCalls > 0, L"Extract: progress callback invoked");
        Check(lastProgress.totalBytes > 0 && lastProgress.completedBytes == lastProgress.totalBytes, L"Extract: final progress reaches total");

        std::vector<std::uint8_t> extracted;
        Check(ReadBinary(outDir + L"\\hello.txt", extracted) && std::string(extracted.begin(), extracted.end()) == helloText, L"Extract: hello.txt content matches");
        Check(ReadBinary(outDir + L"\\sub\\data.bin", extracted) && extracted == binary, L"Extract: sub\\data.bin content matches");
        Check(IsDirectory(outDir + L"\\empty"), L"Extract: empty directory created");

        // list local directory
        auto dir = ListDirectory(outDir);
        Check(dir.ok, L"ListDirectory: extracted dir enumerates");
        bool sawHello = false, sawSub = false;
        for (const auto& entry : dir.entries)
        {
            if (entry.name == L"hello.txt" && !entry.isDir && entry.size == helloText.size() && entry.mtime > 0)
            {
                sawHello = true;
            }
            if (entry.name == L"sub" && entry.isDir)
            {
                sawSub = true;
            }
        }
        Check(sawHello && sawSub, L"ListDirectory: entries with metadata");
        Check(!ListDirectory(outDir + L"\\hello.txt").ok, L"ListDirectory: file path rejected");
        Check(!ListDirectory(root + L"\\nope").ok, L"ListDirectory: missing path rejected");
    }

    // ---- extract deflated (method 8) entry ----
    {
        const std::string line = "Deflate payload test line. ";
        std::string expected;
        for (int i = 0; i < 40; ++i) expected += line;
        std::vector<std::uint8_t> compressed{
            0x73,0x49,0x4d,0xcb,0x49,0x2c,0x49,0x55,0x28,0x48,0xac,0xcc,0xc9,0x4f,0x4c,0x51,
            0x28,0x49,0x2d,0x2e,0x51,0xc8,0xc9,0xcc,0x4b,0xd5,0x53,0x70,0x19,0x95,0x1a,0x95,
            0x1a,0x95,0x1a,0x95,0xc2,0x26,0x05,0x00 };
        ZipItem item;
        item.name = "deflate.txt";
        item.data.assign(expected.begin(), expected.end());
        item.method = 8;
        item.compressed = compressed;
        const std::wstring deflateZip = root + L"\\deflated.zip";
        Check(WriteBinary(deflateZip, BuildZip({ item })), L"fixture: deflated zip written");
        auto listing = ListArchive(deflateZip);
        Check(listing.ok && listing.entries.size() == 1 && listing.entries[0].size == expected.size() && listing.entries[0].sizeDefined, L"ListArchive: deflated entry size");
        const std::wstring deflateOut = root + L"\\deflate_out";
        ::CreateDirectoryW(deflateOut.c_str(), nullptr);
        ExtractRequest request;
        request.archivePath = deflateZip;
        request.outputDir = deflateOut;
        auto result = ExtractArchive(request, {});
        std::vector<std::uint8_t> extracted;
        Check(result.ok && ReadBinary(deflateOut + L"\\deflate.txt", extracted) && std::string(extracted.begin(), extracted.end()) == expected, L"Extract: deflate-compressed entry decodes correctly");
    }

    // ---- test mode ----
    {
        ExtractRequest request;
        request.archivePath = zipPath;
        request.testMode = true;
        auto result = ExtractArchive(request, {});
        Check(result.ok && result.exitCode == 0 && result.testMode, L"TestArchive: zip passes test mode without output dir");
    }

    // ---- test mode failing on corrupt archive ----
    {
        std::vector<std::uint8_t> zip = BuildZip({ { "a.txt", std::vector<std::uint8_t>{ 'a','b','c','d' }, false } });
        // Corrupt the stored payload (offset 30 + name length 5).
        zip[30 + 5 + 1] ^= 0xFF;
        const std::wstring corrupt = root + L"\\corrupt.zip";
        WriteBinary(corrupt, zip);
        ExtractRequest request;
        request.archivePath = corrupt;
        request.testMode = true;
        auto result = ExtractArchive(request, {});
        Check(!result.ok && result.exitCode >= 2, L"TestArchive: corrupt payload reported as error");
    }

    // ---- cancel ----
    {
        ExtractRequest request;
        request.archivePath = zipPath;
        request.outputDir = outDir2;
        ExtractCallbacks callbacks;
        callbacks.isCanceled = [] { return true; };
        auto result = ExtractArchive(request, callbacks);
        Check(result.canceled && result.exitCode == 255 && !result.ok, L"Extract: pre-canceled returns user break");
        Check(!PathExists(outDir2 + L"\\hello.txt"), L"Extract: pre-canceled writes no files");
    }

    // ---- overwrite modes ----
    {
        const std::wstring marker = L"original-content"; (void)marker;
        const std::wstring helloPath = outDir + L"\\hello.txt";
        WriteBinary(helloPath, std::vector<std::uint8_t>(marker.begin(), marker.end()));

        ExtractRequest request;
        request.archivePath = zipPath;
        request.outputDir = outDir;
        request.overwriteMode = OverwriteMode::Skip;
        auto result = ExtractArchive(request, {});
        std::vector<std::uint8_t> content;
        ReadBinary(helloPath, content);
        Check(result.ok && std::string(content.begin(), content.end()) == "original-content", L"Extract: overwrite mode Skip keeps existing file");

        request.overwriteMode = OverwriteMode::Ask;
        int askCount = 0;
        bool sawHelloQuery = false;
        bool sawSubQuery = false;
        ExtractCallbacks callbacks;
        callbacks.askOverwrite = [&](const OverwriteQuery& q) -> OverwriteAnswer
        {
            ++askCount;
            if (q.newPath == L"hello.txt")
            {
                sawHelloQuery = true;
                Check(q.existingPath.find(L"hello.txt") != std::wstring::npos, L"Extract: overwrite query reports existing path");
                Check(q.existingSizeDefined && !q.newSizeDefined ? true : (q.newSizeDefined && q.newSize == helloText.size()), L"Extract: overwrite query reports new size");
            }
            if (q.newPath == L"sub\\data.bin")
            {
                sawSubQuery = true;
            }
            return OverwriteAnswer::No;
        };
        result = ExtractArchive(request, callbacks);
        ReadBinary(helloPath, content);
        Check(askCount == 2 && sawHelloQuery && sawSubQuery, L"Extract: Ask prompts for each existing file");
        Check(result.ok && std::string(content.begin(), content.end()) == "original-content", L"Extract: Ask+No keeps existing file");

        callbacks.askOverwrite = [&](const OverwriteQuery&) -> OverwriteAnswer
        {
            ++askCount;
            return OverwriteAnswer::Yes;
        };
        result = ExtractArchive(request, callbacks);
        ReadBinary(helloPath, content);
        Check(askCount == 4 && result.ok && std::string(content.begin(), content.end()) == helloText, L"Extract: Ask+Yes overwrites file");

        // YesToAll must only prompt once and overwrite everything.
        WriteBinary(helloPath, std::vector<std::uint8_t>(marker.begin(), marker.end()));
        int yesToAllCount = 0;
        callbacks.askOverwrite = [&](const OverwriteQuery&) -> OverwriteAnswer
        {
            ++yesToAllCount;
            return OverwriteAnswer::YesToAll;
        };
        result = ExtractArchive(request, callbacks);
        ReadBinary(helloPath, content);
        Check(yesToAllCount == 1 && result.ok && std::string(content.begin(), content.end()) == helloText, L"Extract: Ask+YesToAll prompts once and overwrites file");

        // Cancel from the overwrite prompt aborts the whole operation.
        WriteBinary(helloPath, std::vector<std::uint8_t>(marker.begin(), marker.end()));
        callbacks.askOverwrite = [&](const OverwriteQuery&) -> OverwriteAnswer
        {
            return OverwriteAnswer::Cancel;
        };
        result = ExtractArchive(request, callbacks);
        ReadBinary(helloPath, content);
        Check(result.canceled && result.exitCode == 255 && !result.ok && std::string(content.begin(), content.end()) == "original-content", L"Extract: Ask+Cancel aborts and keeps existing file");

        request.overwriteMode = OverwriteMode::Overwrite;
        WriteBinary(helloPath, std::vector<std::uint8_t>(marker.begin(), marker.end()));
        result = ExtractArchive(request, {});
        ReadBinary(helloPath, content);
        Check(result.ok && std::string(content.begin(), content.end()) == helloText, L"Extract: overwrite mode Overwrite replaces file");
    }

    // ---- item selection ----
    {
        const std::wstring subsetDir = root + L"\\subset";
        ::CreateDirectoryW(subsetDir.c_str(), nullptr);
        ExtractRequest request;
        request.archivePath = zipPath;
        request.outputDir = subsetDir;
        request.items = { L"hello.txt" };
        auto result = ExtractArchive(request, {});
        Check(result.ok && PathExists(subsetDir + L"\\hello.txt") && !PathExists(subsetDir + L"\\sub\\data.bin"), L"Extract: item filter extracts only selected items");
    }

    // ---- folder selection and flat extraction ----
    {
        const std::wstring folderSelDir = root + L"\\folder_sel";
        ::CreateDirectoryW(folderSelDir.c_str(), nullptr);
        ExtractRequest request;
        request.archivePath = zipPath;
        request.outputDir = folderSelDir;
        request.items = { L"sub" };
        auto result = ExtractArchive(request, {});
        Check(result.ok && PathExists(folderSelDir + L"\\sub\\data.bin") && !PathExists(folderSelDir + L"\\hello.txt"), L"Extract: selecting a folder extracts its subtree");

        const std::wstring flatDir = root + L"\\flat_out";
        ::CreateDirectoryW(flatDir.c_str(), nullptr);
        request.outputDir = flatDir;
        request.items.clear();
        request.extractFlat = true;
        result = ExtractArchive(request, {});
        Check(result.ok && PathExists(flatDir + L"\\hello.txt") && PathExists(flatDir + L"\\data.bin") && !PathExists(flatDir + L"\\sub"), L"Extract: flat mode writes all files into output dir");
    }

    // ---- hashing ----
    {
        const std::wstring hashDir = root + L"\\hash";
        ::CreateDirectoryW(hashDir.c_str(), nullptr);
        const std::wstring hashAbcDir = root + L"\\hashabc";
        ::CreateDirectoryW(hashAbcDir.c_str(), nullptr);
        const std::string abc = "abc";
        const std::wstring abcPath = hashAbcDir + L"\\abc.txt";
        WriteBinary(abcPath, std::vector<std::uint8_t>(abc.begin(), abc.end()));

        HashRequest hreq;
        hreq.items = { abcPath };
        hreq.methods = { L"CRC32", L"CRC64", L"MD5", L"SHA1", L"SHA256", L"XXH64", L"BLAKE2sp" };
        int hashProgressCalls = 0;
        int hashMessages = 0;
        HashCallbacks hcb;
        hcb.onProgress = [&](const HashProgress&) { ++hashProgressCalls; };
        hcb.onMessage = [&](const std::wstring&) { ++hashMessages; };
        auto hres = ComputeHashes(hreq, hcb);
        if (!hres.ok) std::fwprintf(stderr, L"  hash error: %d %s\n", hres.exitCode, hres.errorMessage.c_str());
        Check(hres.ok && hres.exitCode == 0 && hres.entries.size() == 1 && hres.files == 1 && hres.totalBytes == 3, L"Hash: single file basic stats");
        Check(hashProgressCalls > 0 && hashMessages == 0, L"Hash: progress callback invoked without messages");
        auto findHash = [](const std::vector<HashValue>& values, const std::wstring& name) -> std::wstring
        {
            for (const auto& v : values)
            {
                if (v.name == name) return v.hex;
            }
            return L"<missing>";
        };
        if (hres.entries.size() == 1)
        {
            const auto& hashes = hres.entries[0].hashes;
            CheckEq(findHash(hashes, L"CRC32"), L"352441C2", L"Hash: CRC32('abc')");
            CheckEq(findHash(hashes, L"CRC64"), L"2CD8094A1A277627", L"Hash: CRC64('abc')");
            CheckEq(findHash(hashes, L"MD5"), L"900150983cd24fb0d6963f7d28e17f72", L"Hash: MD5('abc')");
            CheckEq(findHash(hashes, L"SHA1"), L"a9993e364706816aba3e25717850c26c9cd0d89d", L"Hash: SHA1('abc')");
            CheckEq(findHash(hashes, L"SHA256"), L"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", L"Hash: SHA256('abc')");
            Check(hashes.size() == 7 && findHash(hashes, L"XXH64") != L"<missing>" && findHash(hashes, L"BLAKE2sp") != L"<missing>", L"Hash: all requested hashers present");
        }
        CheckEq(findHash(hres.totalHashes, L"SHA256"), L"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", L"Hash: totals match single file");
        CheckEq(findHash(hres.totalHashes, L"CRC32"), L"352441C2", L"Hash: total CRC32");

        // Default method is CRC32.
        hreq = {};
        hreq.items = { abcPath };
        hres = ComputeHashes(hreq, {});
        Check(hres.ok && hres.entries.size() == 1 && hres.entries[0].hashes.size() == 1 && hres.entries[0].hashes[0].name == L"CRC32" && hres.entries[0].hashes[0].hex == L"352441C2", L"Hash: default method is CRC32");

        // Star selects all hash methods.
        hreq.methods = { L"*" };
        hres = ComputeHashes(hreq, {});
        Check(hres.ok && hres.entries.size() == 1 && hres.entries[0].hashes.size() >= 5, L"Hash: '*' selects all hashers");

        // Directory with multiple files: totals equal hash of concatenated contents.
        WriteBinary(hashDir + L"\\a.txt", std::vector<std::uint8_t>{ '1','2','3' });
        WriteBinary(hashDir + L"\\b.txt", std::vector<std::uint8_t>{ '4','5' });
        ::CreateDirectoryW((hashDir + L"\\sub").c_str(), nullptr);
        WriteBinary(hashDir + L"\\sub\\c.txt", std::vector<std::uint8_t>{ '6' });
        hreq = {};
        hreq.items = { hashDir };
        hreq.methods = { L"CRC32", L"SHA256" };
        hres = ComputeHashes(hreq, {});
        if (!hres.ok) std::fwprintf(stderr, L"  dir hash error: %d %s\n", hres.exitCode, hres.errorMessage.c_str());
        if (!(hres.ok && hres.files == 3 && hres.entries.size() == 3 && hres.totalBytes == 6))
            std::fwprintf(stderr, L"  dir hash: ok=%d files=%llu entries=%zu bytes=%llu err=%s\n", hres.ok, (unsigned long long)hres.files, hres.entries.size(), (unsigned long long)hres.totalBytes, hres.errorMessage.c_str());
        for (const auto& e : hres.entries) std::fwprintf(stderr, L"    entry: %s %llu\n", e.path.c_str(), (unsigned long long)e.size);
        Check(hres.ok && hres.files == 3 && hres.entries.size() == 3 && hres.totalBytes == 6, L"Hash: directory recursion");
        {
            // 7-Zip aggregates CRC32 totals as the sum of per-file CRCs.
            const std::uint32_t expectedCrc = static_cast<std::uint32_t>(Crc32("123", 3)) + static_cast<std::uint32_t>(Crc32("45", 2)) + static_cast<std::uint32_t>(Crc32("6", 1));
            wchar_t buf[16]{};
            std::swprintf(buf, 16, L"%08X", expectedCrc);
            CheckEq(findHash(hres.totalHashes, L"CRC32"), buf, L"Hash: directory total CRC32 equals sum of file CRCs");
        }

        // Unsupported method.
        hreq = {};
        hreq.items = { abcPath };
        hreq.methods = { L"NO_SUCH_HASH" };
        hres = ComputeHashes(hreq, {});
        Check(!hres.ok && hres.exitCode == 2 && !hres.errorMessage.empty(), L"Hash: unsupported method reported");

        // Cancel.
        hreq = {};
        hreq.items = { abcPath };
        HashCallbacks cancelCb;
        cancelCb.isCanceled = [] { return true; };
        hres = ComputeHashes(hreq, cancelCb);
        Check(hres.canceled && hres.exitCode == 255 && !hres.ok, L"Hash: canceled reports user break");

        // No items.
        hres = ComputeHashes({}, {});
        Check(!hres.ok && hres.exitCode == 7, L"Hash: no items is a user error");

        // Missing file is reported but processing continues / completes as error.
        hreq = {};
        hreq.items = { root + L"\\no_such_hash_file.txt" };
        hres = ComputeHashes(hreq, {});
        Check(!hres.ok || hres.errors > 0, L"Hash: missing file reported");
    }

    // ---- benchmark ----
    {
        BenchmarkRequest breq;
        breq.iterations = 1;
        breq.properties = { { L"m", L"Deflate:x1" }, { L"mt", L"1" }, { L"timems", L"100" } };
        int benchProgress = 0;
        int benchLines = 0;
        BenchmarkCallbacks bcb;
        bcb.onProgress = [&](const BenchmarkProgress&) { ++benchProgress; };
        bcb.onLogLine = [&](const std::wstring&) { ++benchLines; };
        auto bres = RunBenchmark(breq, bcb);
        if (!bres.ok) std::fwprintf(stderr, L"  bench error: %d %s\n", bres.exitCode, bres.errorMessage.c_str());
        Check(bres.ok && bres.exitCode == 0, L"Benchmark: Deflate:x1 completes");
        Check(!bres.entries.empty(), L"Benchmark: produces result entries");
        bool sawEncode = false, sawDecode = false;
        for (const auto& entry : bres.entries)
        {
            if (entry.decode) sawDecode = true; else sawEncode = true;
            if (entry.speedBytesPerSec == 0 || entry.unpackSize == 0) sawEncode = false;
        }
        Check(!bres.entries.empty() && sawEncode && sawDecode, L"Benchmark: encode and decode results with speed values");
        Check(!bres.logText.empty() && benchLines > 0 && benchProgress > 0, L"Benchmark: log lines and progress reported");

        BenchmarkCallbacks cancelBench;
        cancelBench.isCanceled = [] { return true; };
        bres = RunBenchmark(breq, cancelBench);
        Check(bres.canceled && bres.exitCode == 255 && !bres.ok, L"Benchmark: cancellation reports user break");
    }

    // ---- missing archive / missing output dir ----
    {
        ExtractRequest request;
        request.archivePath = root + L"\\missing.zip";
        request.outputDir = outDir;
        auto result = ExtractArchive(request, {});
        Check(!result.ok && result.exitCode != 0 && !result.errorMessage.empty(), L"Extract: missing archive reported");

        request.archivePath = zipPath;
        request.outputDir.clear();
        result = ExtractArchive(request, {});
        Check(!result.ok && result.exitCode == 7 && !result.errorMessage.empty(), L"Extract: missing output dir reported");
    }

    // ---- shared UI helpers (CompressSettings / Formatting / PathUtil) ----
    {
        using namespace SevenZip::UI;
        std::uint64_t size = 0;
        Check(ParseSizeText(L"10m", size) && size == (10ULL << 20), L"UI: ParseSizeText 10m");
        Check(ParseSizeText(L"700M", size) && size == (700ULL << 20), L"UI: ParseSizeText 700M");
        Check(ParseSizeText(L"2048", size) && size == 2048, L"UI: ParseSizeText bytes");
        Check(!ParseSizeText(L"12q", size), L"UI: ParseSizeText rejects bad suffix");
        Check(ParseSizeText(L"", size) && size == 0, L"UI: ParseSizeText empty is zero");
        CheckEq(FormatSizeText(10ULL << 20), L"10m", L"UI: FormatSizeText 10m");
        Check(FormatSizeText(0).empty(), L"UI: FormatSizeText zero is empty");
        CheckEq(FormatByteSize(1536), L"1.5 KB", L"UI: FormatByteSize 1536");
        CheckEq(FormatCount(1234567), L"1,234,567", L"UI: FormatCount grouping");
        CheckEq(FormatCrc32(true, 0xA1B2C3D4u), L"A1B2C3D4", L"UI: FormatCrc32");
        CheckEq(FormatPercent(1, 4), L"25%", L"UI: FormatPercent");
        CheckEq(FormatDuration(0), L"00:00:00", L"UI: FormatDuration zero");
        CheckEq(FormatDuration(3661), L"01:01:01", L"UI: FormatDuration 1h1m1s");
        CheckEq(FormatDuration(360000), L"100:00:00", L"UI: FormatDuration hours not clamped");
        CheckEq(StripExtension(L"archive.tar.gz"), L"archive.tar", L"UI: StripExtension");
        CheckEq(GetParentPath(L"C:\\folder\\file.txt"), L"C:\\folder", L"UI: GetParentPath");
        CheckEq(GetParentPath(L"C:\\folder"), L"C:\\", L"UI: GetParentPath to drive root");
        CheckEq(JoinPath(L"C:\\folder", L"file.txt"), L"C:\\folder\\file.txt", L"UI: JoinPath");

        CompressSettings settings;
        settings.format = L"zip";
        settings.level = 9;
        settings.method = L"Deflate";
        settings.dictionarySize = L"32m";
        settings.wordSize = L"64";
        settings.solid = true;
        settings.threads = 4;
        settings.encrypt = true;
        settings.passwordDefined = true;
        settings.password = L"pw";
        settings.zipAes = true;
        settings.volumeSize = 10ULL << 20;
        settings.advancedProperties.push_back({ L"fb", L"128" });
        SevenZip::Core::CompressOptions opts = BuildCompressOptions(settings);
        Check(opts.format == L"zip" && opts.level == 9 && opts.method == L"Deflate" && opts.dictionarySize == L"32m" && opts.wordSize == L"64", L"UI: BuildCompressOptions basic fields");
        Check(opts.solid == -1, L"UI: BuildCompressOptions ignores solid for zip");
        Check(opts.threads == 4 && opts.zipAes && opts.passwordDefined && opts.password == L"pw", L"UI: BuildCompressOptions threads/encryption");
        Check(opts.volumeSizes.size() == 1 && opts.volumeSizes[0] == (10ULL << 20), L"UI: BuildCompressOptions volume size");
        Check(opts.properties.size() == 1 && opts.properties[0].name == L"fb" && opts.properties[0].value == L"128", L"UI: BuildCompressOptions advanced props");

        settings.format = L"7z";
        settings.zipAes = false;
        settings.encryptHeaders = true;
        settings.solid = true;
        opts = BuildCompressOptions(settings);
        Check(opts.solid == 1 && opts.encryptHeaders && !opts.zipAes, L"UI: BuildCompressOptions 7z solid/header encryption");

        settings.format = L"7z";
        settings.encrypt = false;
        settings.encryptHeaders = true;
        settings.solid = false;
        opts = BuildCompressOptions(settings);
        Check(!opts.passwordDefined && !opts.encryptHeaders && opts.solid == 0, L"UI: BuildCompressOptions disabled encryption is cleared");

        auto props = ParseAdvancedProperties(L"-mfb=64 mc=24; d=32m");
        Check(props.size() == 3 && props[0].name == L"fb" && props[0].value == L"64" && props[1].name == L"mc" && props[1].value == L"24" && props[2].name == L"d" && props[2].value == L"32m", L"UI: ParseAdvancedProperties");
        Check(GetFormatExtension(L"zip") == L".zip" && FindCompressFormat(L"7z") != nullptr && FindCompressFormat(L"nope") == nullptr, L"UI: format table lookups");

        // ---- settings persistence ----
        AppSettings st;
        st.windowWidth = 1450;
        st.windowHeight = 900;
        st.sortColumn = 3;
        st.sortAscending = false;
        st.theme = ThemeMode::Dark;
        st.language = LanguageMode::Chinese;
        st.showHiddenFiles = false;
        st.compressFormat = L"zip";
        st.compressLevel = 9;
        st.compressEncryptHeaders = true;
        st.compressZipAes = false;
        st.compressThreads = 4;
        st.compressSolid = false;
        st.hashMethods = L"SHA256,CRC32";
        st.recentFiles = { L"C:\\My Files\\a.zip", L"C:\\b.7z\"quot\"" };
        const std::wstring json = SerializeSettings(st);
        AppSettings loaded;
        Check(DeserializeSettings(json, loaded), L"Settings: deserialize serialized JSON");
        Check(loaded.windowWidth == 1450 && loaded.windowHeight == 900 && loaded.sortColumn == 3 && !loaded.sortAscending, L"Settings: ints/bools round-trip");
        Check(loaded.theme == ThemeMode::Dark && loaded.language == LanguageMode::Chinese && !loaded.showHiddenFiles, L"Settings: enums/options round-trip");
        Check(loaded.compressFormat == L"zip" && loaded.compressLevel == 9 && loaded.compressEncryptHeaders && !loaded.compressZipAes && loaded.compressThreads == 4 && !loaded.compressSolid, L"Settings: compress defaults round-trip");
        CheckEq(loaded.hashMethods, L"SHA256,CRC32", L"Settings: default hash methods round-trip");
        Check(loaded.recentFiles == st.recentFiles, L"Settings: recent files with backslashes and quotes round-trip");

        AppSettings bad = st;
        bad.windowWidth = 0;
        Check(!DeserializeSettings(L"{ not valid", bad) && bad.windowWidth == 0, L"Settings: invalid JSON rejected without modifying output");
        AppSettings blank;
        Check(DeserializeSettings(L"{}", blank) && blank.windowWidth == 1100 && blank.theme == ThemeMode::System, L"Settings: empty object yields defaults");
        AppSettings clamp;
        clamp.windowWidth = 100;
        clamp.windowHeight = 10000;
        clamp.sortColumn = 99;
        clamp.compressLevel = 42;
        NormalizeSettings(clamp);
        Check(clamp.windowWidth == 640 && clamp.windowHeight == 4000 && clamp.sortColumn == 0 && clamp.compressLevel == 5, L"Settings: NormalizeSettings clamps values");

        AddRecentFile(loaded, L"c:\\b.7z\"quot\"");
        Check(loaded.recentFiles.size() == 2 && loaded.recentFiles[0] == L"c:\\b.7z\"quot\"", L"Settings: AddRecentFile deduplicates case-insensitively");
        for (int i = 0; i < 20; ++i) AddRecentFile(loaded, L"C:\\f" + std::to_wstring(i) + L".zip", 15);
        Check(loaded.recentFiles.size() == 15 && loaded.recentFiles[0] == L"C:\\f19.zip", L"Settings: AddRecentFile caps list");

        const std::wstring settingsPath = root + L"\\settings.json";
        Check(SaveSettingsFile(settingsPath, st) && LoadSettingsFile(settingsPath, loaded), L"Settings: file save/load round-trip");
        Check(loaded.recentFiles == st.recentFiles && loaded.compressFormat == L"zip", L"Settings: file values match");
        Check(!LoadSettingsFile(root + L"\\missing_settings.json", loaded), L"Settings: missing file returns false");

        // ---- localization ----
        Check(GetUiString(UiString::MenuExtractHere, UiLanguage::English) == L"Extract here" && GetUiString(UiString::MenuExtractHere, UiLanguage::Chinese) == L"解压到当前文件夹", L"Localization: English/Chinese strings");
        Check(ResolveUiLanguage(LanguageMode::Chinese) == UiLanguage::Chinese && ResolveUiLanguage(LanguageMode::English) == UiLanguage::English, L"Localization: explicit language resolution");
        Check(!GetUiString(UiString::TooltipSettings, UiLanguage::Chinese).empty() && GetUiString(UiString::TooltipSettings, UiLanguage::Chinese) != GetUiString(UiString::TooltipSettings, UiLanguage::English), L"Localization: Chinese differs from English");
        Check(GetFallbackSettingsDirectory().find(L"SevenZipWinUI") != std::wstring::npos, L"Settings: fallback directory path");
    }

    // ---- Add to archive dialog options (ADD-01..ADD-12) ----
    {
        using namespace SevenZip::UI;
        const std::wstring work = root + L"\\addopts";
        const std::wstring sub = work + L"\\sub";
        ::CreateDirectoryW(work.c_str(), nullptr);
        ::CreateDirectoryW(sub.c_str(), nullptr);
        auto writeText = [](const std::wstring& path, const std::string& text)
        {
            return WriteBinary(path, std::vector<std::uint8_t>(text.begin(), text.end()));
        };
        auto readText = [](const std::wstring& path, std::string& text)
        {
            std::vector<std::uint8_t> data;
            if (!ReadBinary(path, data)) return false;
            text.assign(data.begin(), data.end());
            return true;
        };
        writeText(work + L"\\a.txt", "alpha-1");
        writeText(work + L"\\b.txt", "bravo-1");
        writeText(sub + L"\\full.txt", "full-path");

        // CompressSettings -> Core options mapping (ADD-02..ADD-08, ADD-11 options).
        CompressSettings cs;
        cs.format = L"7z";
        cs.level = 5;
        cs.solid = true;
        cs.solidSize = L"16m";
        cs.updateMode = SevenZip::Core::UpdateMode::UpdateAndAdd;
        cs.pathMode = SevenZip::Core::UpdatePathMode::Absolute;
        cs.memUsePercent = 80;
        cs.compressSharedFiles = true;
        cs.deleteAfterCompressing = true;
        cs.storeSymLinks = cs.storeHardLinks = cs.storeAltStreams = cs.storeSecurity = true;
        cs.setArcMTime = cs.preserveATime = true;
        SevenZip::Core::UpdateRequest ur;
        ApplyCompressSettings(ur, cs);
        Check(ur.compress.solidSize == L"16m" && ur.compress.memUse == L"80%" && ur.compress.compressSharedFiles, L"UI: ApplyCompressSettings maps solidSize/memUse/shared");
        Check(ur.updateMode == SevenZip::Core::UpdateMode::UpdateAndAdd && ur.pathMode == SevenZip::Core::UpdatePathMode::Absolute && ur.deleteAfterCompressing, L"UI: ApplyCompressSettings maps updateMode/pathMode/deleteAfter");
        Check(ur.compress.storeSymLinks && ur.compress.storeHardLinks && ur.compress.storeAltStreams && ur.compress.storeSecurity && ur.compress.setArcMTime && ur.compress.preserveATime, L"UI: ApplyCompressSettings maps NTFS/time options");

        // Memory estimates (ADD-05).
        CompressSettings est;
        est.format = L"7z";
        est.level = 5;
        est.method = L"LZMA2";
        est.dictionarySize = L"16m";
        est.threads = 4;
        auto mem = EstimateCompressMemory(est);
        Check(mem.known && mem.compressBytes > (16ULL << 20) && mem.decompressBytes == (16ULL << 20) + (2ULL << 20), L"UI: LZMA2 memory estimate");
        est.format = L"zip";
        est.method = L"Deflate";
        est.dictionarySize.clear();
        mem = EstimateCompressMemory(est);
        Check(mem.known && mem.compressBytes == 4ULL * (4ULL << 20) && mem.decompressBytes == (2ULL << 20), L"UI: Deflate memory estimate");
        CheckEq(FormatMemorySize(2ULL << 20), L"2 MB", L"UI: FormatMemorySize MB");
        CheckEq(FormatMemorySize(26ULL << 30), L"26 GB", L"UI: FormatMemorySize GB");
        CheckEq(FormatMemorySize((26ULL << 30) + (1ULL << 20)), L"27 GB", L"UI: FormatMemorySize rounds up GB");
        Check(GetSystemRamBytes() > 0, L"UI: system RAM size reported");

        // archiveHistory persistence (ADD-01).
        AppSettings hist;
        AddArchiveHistory(hist, L"C:\\out\\a.7z");
        AddArchiveHistory(hist, L"C:\\out\\b.zip");
        AddArchiveHistory(hist, L"C:\\out\\a.7z");
        Check(hist.archiveHistory.size() == 2 && hist.archiveHistory[0] == L"C:\\out\\a.7z", L"Settings: AddArchiveHistory dedupes and moves to front");
        for (int i = 0; i < 30; ++i) AddArchiveHistory(hist, L"C:\\h" + std::to_wstring(i) + L".7z", 20);
        Check(hist.archiveHistory.size() == 20, L"Settings: AddArchiveHistory caps list");
        AppSettings hloaded;
        Check(DeserializeSettings(SerializeSettings(hist), hloaded) && hloaded.archiveHistory == hist.archiveHistory, L"Settings: archiveHistory round-trip");

        // Core: update modes (ADD-02).
        const std::wstring modeArc = root + L"\\modes.7z";
        UpdateRequest req;
        req.archivePath = modeArc;
        req.action = UpdateAction::Add;
        req.items = { work + L"\\a.txt", work + L"\\b.txt" };
        req.compress.format = L"7z";
        auto ures = UpdateArchive(req, {});
        Check(ures.ok, L"AddMode: initial archive created");
        writeText(work + L"\\a.txt", "alpha-2");
        writeText(work + L"\\c.txt", "charlie-new");
        // Freshen existing files: updates a.txt, does not add c.txt.
        req = {};
        req.archivePath = modeArc;
        req.action = UpdateAction::Add;
        req.updateMode = UpdateMode::FreshenExisting;
        req.items = { work + L"\\a.txt", work + L"\\c.txt" };
        req.compress.format = L"7z";
        ures = UpdateArchive(req, {});
        auto listing = ListArchive(modeArc);
        Check(ures.ok && listing.ok && FindEntry(listing.entries, L"a.txt") != nullptr && FindEntry(listing.entries, L"c.txt") == nullptr, L"UpdateMode: FreshenExisting updates existing and skips new files");
        {
            const std::wstring out = root + L"\\modes_out1";
            ::CreateDirectoryW(out.c_str(), nullptr);
            ExtractRequest er;
            er.archivePath = modeArc;
            er.outputDir = out;
            std::string text;
            Check(ExtractArchive(er, {}).ok && readText(out + L"\\a.txt", text) && text == "alpha-2", L"UpdateMode: FreshenExisting updated file content");
        }
        // Update and add: adds the new file c.txt.
        req = {};
        req.archivePath = modeArc;
        req.action = UpdateAction::Add;
        req.updateMode = UpdateMode::UpdateAndAdd;
        req.items = { work + L"\\a.txt", work + L"\\c.txt" };
        req.compress.format = L"7z";
        ures = UpdateArchive(req, {});
        listing = ListArchive(modeArc);
        Check(ures.ok && FindEntry(listing.entries, L"c.txt") != nullptr, L"UpdateMode: UpdateAndAdd adds new files");
        // Synchronize: items not present on disk are removed from the archive.
        // The censor covers the whole folder (wildcard) so missing archive items are masked.
        ::DeleteFileW((work + L"\\b.txt").c_str());
        ::DeleteFileW((work + L"\\c.txt").c_str());
        req = {};
        req.archivePath = modeArc;
        req.action = UpdateAction::Add;
        req.updateMode = UpdateMode::Synchronize;
        req.items = { work + L"\\*" };
        req.compress.format = L"7z";
        ures = UpdateArchive(req, {});
        listing = ListArchive(modeArc);
        Check(ures.ok && FindEntry(listing.entries, L"a.txt") != nullptr && FindEntry(listing.entries, L"b.txt") == nullptr && FindEntry(listing.entries, L"c.txt") == nullptr, L"UpdateMode: Synchronize removes archive items missing on disk");

        // Core: path modes (ADD-03).
        const std::wstring relArc = root + L"\\rel.7z";
        req = {};
        req.archivePath = relArc;
        req.action = UpdateAction::Add;
        req.items = { sub + L"\\full.txt" };
        req.compress.format = L"7z";
        req.pathMode = UpdatePathMode::Relative;
        ures = UpdateArchive(req, {});
        listing = ListArchive(relArc);
        Check(ures.ok && FindEntry(listing.entries, L"full.txt") != nullptr, L"PathMode: Relative stores base name");

        const std::wstring fullArc = root + L"\\full.7z";
        req = {};
        req.archivePath = fullArc;
        req.action = UpdateAction::Add;
        req.items = { sub + L"\\full.txt" };
        req.compress.format = L"7z";
        req.pathMode = UpdatePathMode::Full;
        ures = UpdateArchive(req, {});
        listing = ListArchive(fullArc);
        bool fullOk = false;
        for (const auto& e : listing.entries)
        {
            if (e.path != L"full.txt" && e.path.size() > 8 && e.path.compare(e.path.size() - 8, 8, L"full.txt") == 0)
            {
                fullOk = true;
            }
        }
        Check(ures.ok && listing.ok && fullOk, L"PathMode: Full keeps parent folders in the archive item path");

        const std::wstring absArc = root + L"\\abs.7z";
        req = {};
        req.archivePath = absArc;
        req.action = UpdateAction::Add;
        req.items = { sub + L"\\full.txt" };
        req.compress.format = L"7z";
        req.pathMode = UpdatePathMode::Absolute;
        ures = UpdateArchive(req, {});
        listing = ListArchive(absArc);
        bool absOk = false;
        for (const auto& e : listing.entries)
        {
            if (e.path != L"full.txt" && e.path.size() > 8 && e.path.compare(e.path.size() - 8, 8, L"full.txt") == 0)
            {
                absOk = true;
            }
        }
        Check(ures.ok && listing.ok && absOk, L"PathMode: Absolute stores the full path tree");

        // Core: solid block size, memory usage limit, shared-for-write (ADD-04/05/07).
        const std::wstring optArc = root + L"\\opt.7z";
        req = {};
        req.archivePath = optArc;
        req.action = UpdateAction::Add;
        req.items = { work + L"\\a.txt" };
        req.compress.format = L"7z";
        req.compress.solidSize = L"16m";
        req.compress.memUse = L"80%";
        req.compress.compressSharedFiles = true;
        ures = UpdateArchive(req, {});
        listing = ListArchive(optArc);
        Check(ures.ok && listing.ok && FindEntry(listing.entries, L"a.txt") != nullptr, L"Update: solidSize/memUse/compressSharedFiles accepted");

        // Core: SFX mode (ADD-06) — uses the locally installed 7z.sfx when present.
        const std::wstring sfxModule = L"C:\\Program Files\\7-Zip\\7z.sfx";
        if (PathExists(sfxModule))
        {
            const std::wstring sfxArc = root + L"\\setup.exe";
            req = {};
            req.archivePath = sfxArc;
            req.action = UpdateAction::Add;
            req.items = { work + L"\\a.txt" };
            req.compress.format = L"7z";
            req.compress.sfxModule = sfxModule;
            ures = UpdateArchive(req, {});
            std::vector<std::uint8_t> head;
            ReadBinary(sfxArc, head);
            if (!ures.ok) std::fwprintf(stderr, L"  sfx error: %d %s\n", ures.exitCode, ures.errorMessage.c_str());
            Check(ures.ok && head.size() > 2 && head[0] == 'M' && head[1] == 'Z', L"Update: SFX archive starts with the 7z.sfx module");
        }
        else
        {
            Check(true, L"Update: SFX test skipped (7z.sfx not installed)");
        }
        // Missing SFX module produces an error, not a crash.
        req = {};
        req.archivePath = root + L"\\bad_sfx.exe";
        req.action = UpdateAction::Add;
        req.items = { work + L"\\a.txt" };
        req.compress.format = L"7z";
        req.compress.sfxModule = root + L"\\missing_sfx_module.sfx";
        ures = UpdateArchive(req, {});
        Check(!ures.ok && !ures.errorMessage.empty(), L"Update: missing SFX module reported");

        // Core: delete-after-compressing via Add dialog options (ADD-08).
        writeText(work + L"\\move_me.txt", "move-content");
        const std::wstring moveArc = root + L"\\move_opts.7z";
        req = {};
        req.archivePath = moveArc;
        req.action = UpdateAction::Add;
        req.items = { work + L"\\move_me.txt" };
        req.compress.format = L"7z";
        req.deleteAfterCompressing = true;
        ures = UpdateArchive(req, {});
        Check(ures.ok && PathExists(moveArc) && !PathExists(work + L"\\move_me.txt"), L"Update: deleteAfterCompressing through UpdateRequest");
    }

    // ---- archive update: create / add / update / delete / rename / volumes / encryption ----
    {
        const std::wstring work = root + L"\\work";
        ::CreateDirectoryW(work.c_str(), nullptr);
        ::CreateDirectoryW((work + L"\\dir").c_str(), nullptr);
        auto writeText = [](const std::wstring& path, const std::string& text)
        {
            return WriteBinary(path, std::vector<std::uint8_t>(text.begin(), text.end()));
        };
        auto readText = [](const std::wstring& path, std::string& text)
        {
            std::vector<std::uint8_t> data;
            if (!ReadBinary(path, data)) return false;
            text.assign(data.begin(), data.end());
            return true;
        };
        writeText(work + L"\\a.txt", "alpha");
        writeText(work + L"\\b.txt", std::string(64 * 1024, 'x') + "beta");
        writeText(work + L"\\dir\\c.txt", "gamma");
        std::vector<std::uint8_t> randomData(300 * 1024);
        std::uint32_t state = 0x12345678u;
        for (auto& b : randomData)
        {
            state = state * 1664525u + 1013904223u;
            b = static_cast<std::uint8_t>(state >> 24);
        }
        Check(WriteBinary(work + L"\\dir\\d.bin", randomData), L"fixture: random binary written");

        const std::wstring arc7z = root + L"\\created.7z";
        UpdateRequest req;
        req.archivePath = arc7z;
        req.action = UpdateAction::Add;
        req.items = { work + L"\\a.txt", work + L"\\dir" };
        req.compress.format = L"7z";
        req.compress.level = 5;
        int updateProgressCalls = 0;
        UpdateProgress lastUpdateProgress;
        UpdateCallbacks ucb;
        ucb.onProgress = [&](const UpdateProgress& p) { ++updateProgressCalls; lastUpdateProgress = p; };
        auto ures = UpdateArchive(req, ucb);
        if (!ures.ok) std::fwprintf(stderr, L"  create 7z error: %d %s\n", ures.exitCode, ures.errorMessage.c_str());
        Check(ures.ok && ures.exitCode == 0 && PathExists(arc7z) && ures.archiveSize > 0, L"Update: create new 7z archive");
        Check(updateProgressCalls > 0, L"Update: progress callback invoked");
        Check(lastUpdateProgress.totalBytes > 0, L"Update: progress reports total bytes");
        Check(lastUpdateProgress.totalItems == 3, L"Update: progress reports total item count");
        Check(lastUpdateProgress.completedItems == 3, L"Update: progress reports completed item count");

        auto listing = ListArchive(arc7z);
        Check(listing.ok && listing.formatName == L"7z", L"Update: created archive opens as 7z");
        Check(FindEntry(listing.entries, L"a.txt") != nullptr, L"Update: created archive contains a.txt");
        Check(FindEntry(listing.entries, L"dir\\c.txt") != nullptr && FindEntry(listing.entries, L"dir\\d.bin") != nullptr, L"Update: created archive contains selected folder subtree");
        if (const auto* entry = FindEntry(listing.entries, L"dir\\d.bin"))
        {
            Check(entry->size == randomData.size(), L"Update: stored entry size matches source");
        }

        // Extract created archive to verify content.
        const std::wstring out7z = root + L"\\out7z";
        ::CreateDirectoryW(out7z.c_str(), nullptr);
        ExtractRequest ereq;
        ereq.archivePath = arc7z;
        ereq.outputDir = out7z;
        auto eres = ExtractArchive(ereq, {});
        std::string text;
        Check(eres.ok && readText(out7z + L"\\a.txt", text) && text == "alpha", L"Update: extracted a.txt content matches");
        Check(readText(out7z + L"\\dir\\c.txt", text) && text == "gamma", L"Update: extracted dir\\c.txt content matches");

        // Add b.txt to existing archive.
        req = {};
        req.archivePath = arc7z;
        req.action = UpdateAction::Add;
        req.items = { work + L"\\b.txt" };
        req.compress.format = L"7z";
        ures = UpdateArchive(req, {});
        if (!ures.ok) std::fwprintf(stderr, L"  add error: %d %s\n", ures.exitCode, ures.errorMessage.c_str());
        listing = ListArchive(arc7z);
        Check(ures.ok && FindEntry(listing.entries, L"b.txt") != nullptr && FindEntry(listing.entries, L"a.txt") != nullptr, L"Update: add keeps existing items and adds new");

        // Update changed a.txt.
        writeText(work + L"\\a.txt", "alpha-updated");
        req = {};
        req.archivePath = arc7z;
        req.action = UpdateAction::Update;
        req.items = { work + L"\\a.txt" };
        req.compress.format = L"7z";
        ures = UpdateArchive(req, {});
        if (!ures.ok) std::fwprintf(stderr, L"  update error: %d %s\n", ures.exitCode, ures.errorMessage.c_str());
        const std::wstring outUpd = root + L"\\outupd";
        ::CreateDirectoryW(outUpd.c_str(), nullptr);
        ereq = {};
        ereq.archivePath = arc7z;
        ereq.outputDir = outUpd;
        eres = ExtractArchive(ereq, {});
        Check(ures.ok && eres.ok && readText(outUpd + L"\\a.txt", text) && text == "alpha-updated", L"Update: update replaces changed file");

        // Rename a.txt and the dir folder.
        req = {};
        req.archivePath = arc7z;
        req.action = UpdateAction::Rename;
        req.renames = { { L"a.txt", L"renamed.txt" }, { L"dir", L"folder" } };
        req.compress.format = L"7z";
        ures = UpdateArchive(req, {});
        if (!ures.ok) std::fwprintf(stderr, L"  rename error: %d %s\n", ures.exitCode, ures.errorMessage.c_str());
        listing = ListArchive(arc7z);
        Check(ures.ok && FindEntry(listing.entries, L"renamed.txt") != nullptr && FindEntry(listing.entries, L"a.txt") == nullptr, L"Update: rename file item");
        Check(FindEntry(listing.entries, L"folder\\c.txt") != nullptr && FindEntry(listing.entries, L"dir\\c.txt") == nullptr, L"Update: rename folder moves subtree");

        // Delete folder and b.txt.
        req = {};
        req.archivePath = arc7z;
        req.action = UpdateAction::Delete;
        req.items = { L"folder", L"b.txt" };
        req.wildcardItems = false;
        req.compress.format = L"7z";
        ures = UpdateArchive(req, {});
        if (!ures.ok) std::fwprintf(stderr, L"  delete error: %d %s\n", ures.exitCode, ures.errorMessage.c_str());
        listing = ListArchive(arc7z);
        Check(ures.ok && FindEntry(listing.entries, L"folder\\c.txt") == nullptr && FindEntry(listing.entries, L"b.txt") == nullptr && FindEntry(listing.entries, L"renamed.txt") != nullptr, L"Update: delete items");

        // Wildcard delete.
        req = {};
        req.archivePath = arc7z;
        req.action = UpdateAction::Delete;
        req.items = { L"*.txt" };
        req.wildcardItems = true;
        req.compress.format = L"7z";
        ures = UpdateArchive(req, {});
        listing = ListArchive(arc7z);
        Check(ures.ok && listing.entries.empty(), L"Update: wildcard delete removes matching items");

        // Move (add with deleteAfterCompressing).
        writeText(work + L"\\move.txt", "moving");
        const std::wstring moveArc = root + L"\\move.7z";
        req = {};
        req.archivePath = moveArc;
        req.action = UpdateAction::Add;
        req.items = { work + L"\\move.txt" };
        req.deleteAfterCompressing = true;
        req.compress.format = L"7z";
        ures = UpdateArchive(req, {});
        if (!ures.ok) std::fwprintf(stderr, L"  move error: %d %s\n", ures.exitCode, ures.errorMessage.c_str());
        listing = ListArchive(moveArc);
        Check(ures.ok && FindEntry(listing.entries, L"move.txt") != nullptr && !PathExists(work + L"\\move.txt"), L"Update: deleteAfterCompressing removes source after archiving");

        // Zip with explicit Deflate method and Copy method.
        const std::wstring zipArc = root + L"\\created.zip";
        req = {};
        req.archivePath = zipArc;
        req.action = UpdateAction::Add;
        req.items = { work + L"\\dir" };
        req.compress.format = L"zip";
        req.compress.level = 9;
        req.compress.method = L"Deflate";
        ures = UpdateArchive(req, {});
        if (!ures.ok) std::fwprintf(stderr, L"  zip error: %d %s\n", ures.exitCode, ures.errorMessage.c_str());
        listing = ListArchive(zipArc);
        Check(ures.ok && listing.ok && listing.formatName == L"zip" && FindEntry(listing.entries, L"dir\\c.txt") != nullptr, L"Update: create zip with Deflate method");
        {
            const std::wstring zipOut = root + L"\\zip_out";
            ::CreateDirectoryW(zipOut.c_str(), nullptr);
            ExtractRequest zreq;
            zreq.archivePath = zipArc;
            zreq.outputDir = zipOut;
            auto zres = ExtractArchive(zreq, {});
            std::string ztext;
            Check(zres.ok && readText(zipOut + L"\\dir\\c.txt", ztext) && ztext == "gamma", L"Update: created zip extracts with valid CRC");
            if (!zres.ok) std::fwprintf(stderr, L"  zip extract error: %d %s\n", zres.exitCode, zres.errorMessage.c_str());
        }

        const std::wstring zipStored = root + L"\\stored.zip";
        req.archivePath = zipStored;
        req.items = { work + L"\\b.txt" };
        req.compress.format = L"zip";
        req.compress.level = 0;
        req.compress.method = L"Copy";
        ures = UpdateArchive(req, {});
        listing = ListArchive(zipStored);
        Check(ures.ok && listing.ok && FindEntry(listing.entries, L"b.txt") != nullptr, L"Update: create zip with Copy method");

        // Zip with default options (level/method unset).
        const std::wstring zipDef = root + L"\\default.zip";
        req = {};
        req.archivePath = zipDef;
        req.action = UpdateAction::Add;
        req.items = { work + L"\\b.txt" };
        req.compress.format = L"zip";
        ures = UpdateArchive(req, {});
        {
            const std::wstring zipDefOut = root + L"\\zipdef_out";
            ::CreateDirectoryW(zipDefOut.c_str(), nullptr);
            ExtractRequest zreq;
            zreq.archivePath = zipDef;
            zreq.outputDir = zipDefOut;
            auto zres = ExtractArchive(zreq, {});
            std::string ztext;
            if (!zres.ok) std::fwprintf(stderr, L"  default zip extract error: %d %s\n", zres.exitCode, zres.errorMessage.c_str());
            Check(zres.ok && readText(zipDefOut + L"\\b.txt", ztext), L"Update: default zip options produce valid archive");
        }

        // Zip AES encryption.
        const std::wstring zipEnc = root + L"\\encrypted.zip";
        req = {};
        req.archivePath = zipEnc;
        req.action = UpdateAction::Add;
        req.items = { work + L"\\b.txt" };
        req.compress.format = L"zip";
        req.compress.level = 5;
        req.compress.zipAes = true;
        req.compress.passwordDefined = true;
        req.compress.password = L"secret";
        ures = UpdateArchive(req, {});
        if (!ures.ok) std::fwprintf(stderr, L"  zip aes error: %d %s\n", ures.exitCode, ures.errorMessage.c_str());
        Check(ures.ok && PathExists(zipEnc), L"Update: create AES-encrypted zip");
        const std::wstring outEnc = root + L"\\outenc";
        ::CreateDirectoryW(outEnc.c_str(), nullptr);
        ereq = {};
        ereq.archivePath = zipEnc;
        ereq.outputDir = outEnc;
        ereq.passwordDefined = true;
        ereq.password = L"wrong";
        eres = ExtractArchive(ereq, {});
        Check(!eres.ok, L"Update: encrypted zip rejects wrong password");
        ereq.password = L"secret";
        auto passwordPrompt = [](std::wstring& out, bool) { out = L"secret"; return true; };
        eres = ExtractArchive(ereq, {});
        Check(eres.ok && PathExists(outEnc + L"\\b.txt"), L"Update: encrypted zip extracts with correct password");

        // 7z header encryption.
        const std::wstring arcEnc = root + L"\\header_encrypted.7z";
        req = {};
        req.archivePath = arcEnc;
        req.action = UpdateAction::Add;
        req.items = { work + L"\\dir\\c.txt" };
        req.compress.format = L"7z";
        req.compress.encryptHeaders = true;
        req.compress.passwordDefined = true;
        req.compress.password = L"secret7z";
        ures = UpdateArchive(req, {});
        if (!ures.ok) std::fwprintf(stderr, L"  7z enc error: %d %s\n", ures.exitCode, ures.errorMessage.c_str());
        Check(ures.ok && PathExists(arcEnc), L"Update: create 7z with encrypted headers");
        auto noPassword = ListArchive(arcEnc);
        Check(!noPassword.ok, L"Update: 7z with encrypted headers requires password to list");
        auto encListing = ListArchive(arcEnc, [](std::wstring& out, bool) { out = L"secret7z"; return true; });
        Check(encListing.ok && FindEntry(encListing.entries, L"c.txt") != nullptr, L"Update: encrypted 7z lists with password callback");
        const std::wstring out7zEnc = root + L"\\out7zenc";
        ::CreateDirectoryW(out7zEnc.c_str(), nullptr);
        ereq = {};
        ereq.archivePath = arcEnc;
        ereq.outputDir = out7zEnc;
        ereq.passwordDefined = true;
        ereq.password = L"secret7z";
        eres = ExtractArchive(ereq, {});
        Check(eres.ok && readText(out7zEnc + L"\\c.txt", text) && text == "gamma", L"Update: encrypted 7z extracts with password");

        // Split volumes.
        ::CreateDirectoryW((work + L"\\vol").c_str(), nullptr);
        Check(WriteBinary(work + L"\\vol\\big.bin", randomData), L"fixture: volume payload written");
        const std::wstring arcVol = root + L"\\volumes.7z";
        req = {};
        req.archivePath = arcVol;
        req.action = UpdateAction::Add;
        req.items = { work + L"\\vol\\big.bin" };
        req.compress.format = L"7z";
        req.compress.level = 0;
        req.compress.volumeSizes = { 64 * 1024 };
        ures = UpdateArchive(req, {});
        if (!ures.ok) std::fwprintf(stderr, L"  volume error: %d %s\n", ures.exitCode, ures.errorMessage.c_str());
        Check(ures.ok && PathExists(arcVol + L".001") && PathExists(arcVol + L".002") && !PathExists(arcVol), L"Update: split archive into volumes");
        Check(ures.numVolumes >= 2, L"Update: reports multiple volumes");
        auto volListing = ListArchive(arcVol + L".001");
        if (!volListing.ok) std::fwprintf(stderr, L"  vol listing error: %s\n", volListing.error.c_str());
        for (const auto& ve : volListing.entries) std::fwprintf(stderr, L"  vol entry: %s\n", ve.path.c_str());
        Check(volListing.ok && FindEntry(volListing.entries, L"big.bin") != nullptr, L"Update: split archive opens from .001 volume");

        // Cancel.
        const std::wstring cancelArc = root + L"\\cancel.7z";
        req = {};
        req.archivePath = cancelArc;
        req.action = UpdateAction::Add;
        req.items = { work + L"\\dir" };
        req.compress.format = L"7z";
        UpdateCallbacks ccbs;
        ccbs.isCanceled = [] { return true; };
        ures = UpdateArchive(req, ccbs);
        Check(ures.canceled && ures.exitCode == 255 && !ures.ok, L"Update: canceled operation reports user break");

        // Validation errors.
        req = {};
        req.archivePath = root + L"\\bad.7z";
        req.action = UpdateAction::Add;
        ures = UpdateArchive(req, {});
        Check(!ures.ok && ures.exitCode == 7, L"Update: add with no items is a user error");
        req.items = { work + L"\\dir\\c.txt" };
        req.compress.format = L"no_such_format";
        ures = UpdateArchive(req, {});
        Check(!ures.ok && ures.exitCode == 7 && !ures.errorMessage.empty(), L"Update: unknown format is a user error");

        // ---- CLI switches for the shell extension: -ad / -spe / -saa / -sae / -i@ ----
        auto parsed = ParseCommandLine({ L"x", L"a.7z", L"-oC:\\out", L"-ad", L"-spe" });
        if (!parsed.ok) std::fwprintf(stderr, L"  parse error: %s\n", parsed.error.c_str());
        Check(parsed.ok && parsed.showDialog && parsed.eliminateDuplicateFolder, L"CLI: -ad and -spe parsed");
        parsed = ParseCommandLine({ L"a", L"-ad", L"-saa", L"--", L"C:\\out\\data", L"C:\\in\\a.txt" });
        Check(parsed.ok && parsed.command == CommandType::Add && parsed.showDialog && parsed.addExtension && !parsed.noExtension
            && parsed.archivePath == L"C:\\out\\data" && parsed.items.size() == 1 && parsed.items[0] == L"C:\\in\\a.txt",
            L"CLI: a -ad -saa -- archive items");
        parsed = ParseCommandLine({ L"a", L"-thash", L"-sae", L"--", L"C:\\out\\x.sha256", L"C:\\in\\a.txt" });
        Check(parsed.ok && parsed.archiveType == L"hash" && parsed.noExtension && parsed.archivePath == L"C:\\out\\x.sha256",
            L"CLI: a -thash -sae");

        const std::wstring listPath = root + L"\\items.lst";
        {
            const std::wstring lines = std::wstring(L"\uFEFF") + work + L"\\a.txt\r\n" + work + L"\\b.txt\r\n";
            std::ofstream listStream(listPath, std::ios::binary | std::ios::trunc);
            listStream.write(reinterpret_cast<const char*>(lines.data()), static_cast<std::streamsize>(lines.size() * sizeof(wchar_t)));
            Check(listStream.good(), L"CLI: list file fixture written");
        }
        parsed = ParseCommandLine({ L"a", L"-t7z", L"-sae", L"-i@" + listPath, L"--", L"C:\\out\\x.7z" });
        if (!parsed.ok) std::fwprintf(stderr, L"  -i@ parse error: %s\n", parsed.error.c_str());
        Check(parsed.ok && parsed.archivePath == L"C:\\out\\x.7z" && parsed.items.size() == 2
            && parsed.items[0] == work + L"\\a.txt" && parsed.items[1] == work + L"\\b.txt",
            L"CLI: -i@ list file read (UTF-16LE)");
        parsed = ParseCommandLine({ L"h", L"-scrcSHA256", L"-i@" + root + L"\\missing.lst" });
        Check(!parsed.ok && !parsed.error.empty(), L"CLI: missing list file is an error");

        // ---- hash archive: a -thash writes a .sha256 file, t -thash verifies it ----
        const std::wstring hashFile = work + L"\\check.sha256";
        auto expectedHash = ComputeHashes(HashRequest{ { L"SHA256" }, { work + L"\\a.txt" } }, {});
        Check(expectedHash.ok && !expectedHash.entries.empty() && !expectedHash.entries[0].hashes.empty(), L"Hash: SHA-256 of fixture computed");
        UpdateRequest hreq;
        hreq.archivePath = hashFile;
        hreq.action = UpdateAction::Add;
        hreq.items = { work + L"\\a.txt" };
        hreq.compress.format = L"hash";
        auto hres = UpdateArchive(hreq, {});
        if (!hres.ok) std::fwprintf(stderr, L"  hash archive error: %d %s\n", hres.exitCode, hres.errorMessage.c_str());
        Check(hres.ok && PathExists(hashFile), L"Update: create SHA-256 hash file (-thash)");
        {
            std::vector<std::uint8_t> bytes;
            const bool readOk = ReadBinary(hashFile, bytes);
            const std::string text(bytes.begin(), bytes.end());
            std::string expectedHex;
            if (expectedHash.ok && !expectedHash.entries.empty() && !expectedHash.entries[0].hashes.empty())
            {
                expectedHex.assign(expectedHash.entries[0].hashes[0].hex.begin(), expectedHash.entries[0].hashes[0].hex.end());
            }
            if (!readOk) std::fwprintf(stderr, L"  hash file unreadable\n");
            Check(readOk && !expectedHex.empty() && text.find(expectedHex) != std::string::npos && text.find("a.txt") != std::string::npos,
                L"Update: hash file contains SHA-256 digest and file name");
        }
        {
            ExtractRequest treq;
            treq.archivePath = hashFile;
            treq.testMode = true;
            treq.archiveType = L"hash";
            auto tres = ExtractArchive(treq, {});
            if (!tres.ok) std::fwprintf(stderr, L"  hash test error: %d %s\n", tres.exitCode, tres.errorMessage.c_str());
            Check(tres.ok, L"Extract: verify hash file with t -thash");
            auto hashListing = ListArchive(hashFile, nullptr, L"hash");
            Check(hashListing.ok && !hashListing.entries.empty(), L"List: hash file opens with archiveType hash");
            writeText(work + L"\\a.txt", "ALPHA-mod");
            auto bad = ExtractArchive(treq, {});
            Check(!bad.ok, L"Extract: modified file fails hash verification");
            writeText(work + L"\\a.txt", "alpha");
        }

        // ---- '*' output directory replacement and -spe ElimDup ----
        {
            const std::wstring starArc = root + L"\\star.7z";
            UpdateRequest sreq;
            sreq.archivePath = starArc;
            sreq.action = UpdateAction::Add;
            sreq.items = { work + L"\\dir" };
            sreq.compress.format = L"7z";
            auto sres = UpdateArchive(sreq, {});
            Check(sres.ok && PathExists(starArc), L"Extract: star.7z fixture created");

            ExtractRequest ereq;
            ereq.archivePath = starArc;
            ereq.outputDir = root + L"\\star\\*";
            ereq.overwriteMode = OverwriteMode::Overwrite;
            auto eres = ExtractArchive(ereq, {});
            if (!eres.ok) std::fwprintf(stderr, L"  star extract error: %d %s\n", eres.exitCode, eres.errorMessage.c_str());
            Check(eres.ok && PathExists(root + L"\\star\\star\\dir\\c.txt"), L"Extract: '*' in output dir is replaced by archive name");

            const std::wstring dupArc = root + L"\\sub\\dir.7z";
            ::CreateDirectoryW((root + L"\\sub").c_str(), nullptr);
            UpdateRequest dreq;
            dreq.archivePath = dupArc;
            dreq.action = UpdateAction::Add;
            dreq.items = { work + L"\\dir" };
            dreq.compress.format = L"7z";
            auto dres = UpdateArchive(dreq, {});
            Check(dres.ok && PathExists(dupArc), L"Extract: dup.7z fixture created");
            ExtractRequest dupReq;
            dupReq.archivePath = dupArc;
            dupReq.outputDir = root + L"\\sub\\dir";
            dupReq.overwriteMode = OverwriteMode::Overwrite;
            dupReq.eliminateDuplicateFolder = true;
            auto dupRes = ExtractArchive(dupReq, {});
            if (!dupRes.ok) std::fwprintf(stderr, L"  elimdup error: %d %s\n", dupRes.exitCode, dupRes.errorMessage.c_str());
            Check(dupRes.ok && PathExists(root + L"\\sub\\dir\\c.txt") && !PathExists(root + L"\\sub\\dir\\dir\\c.txt"), L"Extract: -spe eliminates duplicate root folder");

            ExtractRequest noDupReq = dupReq;
            noDupReq.outputDir = root + L"\\sub\\keep";
            noDupReq.eliminateDuplicateFolder = false;
            auto noDupRes = ExtractArchive(noDupReq, {});
            Check(noDupRes.ok && PathExists(root + L"\\sub\\keep\\dir\\c.txt"), L"Extract: without -spe the root folder is kept");

            auto badType = ListArchive(starArc, nullptr, L"no_such_type");
            Check(!badType.ok && badType.error.find(L"Unsupported") != std::wstring::npos, L"List: unknown archiveType rejected");
            auto emptyListing = ListArchive(root + L"\\missing.7z");
            Check(!emptyListing.ok, L"List: missing archive fails");
        }
    }

    DeleteTree(root);

    if (g_failures != 0)
    {
        std::fwprintf(stderr, L"%d test(s) failed\n", g_failures);
        return 1;
    }
    std::wprintf(L"All Core tests passed.\n");
    return 0;
}
