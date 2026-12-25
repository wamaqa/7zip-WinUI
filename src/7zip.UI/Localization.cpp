#include "Localization.h"

#include <windows.h>

namespace SevenZip::UI
{
    UiLanguage GetSystemUiLanguage()
    {
        const LANGID lang = ::GetUserDefaultUILanguage();
        if (PRIMARYLANGID(lang) == LANG_CHINESE)
        {
            return UiLanguage::Chinese;
        }
        return UiLanguage::English;
    }

    UiLanguage ResolveUiLanguage(LanguageMode mode)
    {
        switch (mode)
        {
        case LanguageMode::English: return UiLanguage::English;
        case LanguageMode::Chinese: return UiLanguage::Chinese;
        case LanguageMode::System:
        default: return GetSystemUiLanguage();
        }
    }

    std::wstring GetUiString(UiString id, UiLanguage language)
    {
        const bool zh = (language == UiLanguage::Chinese);
        switch (id)
        {
        case UiString::TooltipBack: return zh ? L"后退" : L"Back";
        case UiString::TooltipForward: return zh ? L"前进" : L"Forward";
        case UiString::TooltipUp: return zh ? L"上一级" : L"Up";
        case UiString::TooltipRefresh: return zh ? L"刷新" : L"Refresh";
        case UiString::TooltipExtract: return zh ? L"将所选项目（或全部）解压到文件夹" : L"Extract selected items (or all) to a folder";
        case UiString::TooltipTest: return zh ? L"测试压缩包" : L"Test the archive";
        case UiString::TooltipAdd: return zh ? L"将所选项目添加到压缩包" : L"Add selected items to an archive";
        case UiString::TooltipAbout: return zh ? L"关于 7zip-WinUI" : L"About 7zip-WinUI";
        case UiString::TooltipSettings: return zh ? L"设置" : L"Settings";
        case UiString::PlaceholderPath: return zh ? L"输入路径或压缩包" : L"Path or archive";
        case UiString::PlaceholderDrives: return zh ? L"驱动器" : L"Drives";
        case UiString::PlaceholderFilter: return zh ? L"筛选" : L"Filter";
        case UiString::ButtonExtract: return zh ? L"解压" : L"Extract";
        case UiString::ButtonTest: return zh ? L"测试" : L"Test";
        case UiString::ButtonAdd: return zh ? L"添加" : L"Add";
        case UiString::HeaderName: return zh ? L"名称" : L"Name";
        case UiString::HeaderSize: return zh ? L"大小" : L"Size";
        case UiString::HeaderModified: return zh ? L"修改时间" : L"Modified";
        case UiString::HeaderAttributes: return zh ? L"属性" : L"Attributes";
        case UiString::HeaderCRC: return zh ? L"CRC" : L"CRC";
        case UiString::MenuOpen: return zh ? L"打开" : L"Open";
        case UiString::MenuExtractToFolder: return zh ? L"解压到文件夹..." : L"Extract to folder...";
        case UiString::MenuExtractHere: return zh ? L"解压到当前文件夹" : L"Extract here";
        case UiString::MenuExtractToSubfolder: return zh ? L"解压到子文件夹" : L"Extract to subfolder";
        case UiString::MenuTestArchive: return zh ? L"测试压缩包" : L"Test archive";
        case UiString::MenuAddToArchive: return zh ? L"添加到压缩包..." : L"Add to archive...";
        case UiString::MenuRename: return zh ? L"重命名..." : L"Rename...";
        case UiString::MenuDelete: return zh ? L"删除" : L"Delete";
        case UiString::MenuCopy: return zh ? L"复制" : L"Copy";
        case UiString::MenuCut: return zh ? L"剪切" : L"Cut";
        case UiString::MenuPaste: return zh ? L"粘贴" : L"Paste";
        case UiString::MenuCopyPath: return zh ? L"复制路径" : L"Copy path";
        case UiString::MenuProperties: return zh ? L"属性" : L"Properties";
        case UiString::StatusReady: return zh ? L"就绪" : L"Ready";
        case UiString::ButtonClose: return zh ? L"关闭" : L"Close";
        case UiString::ButtonOpenFolder: return zh ? L"打开文件夹" : L"Open folder";
        case UiString::ButtonCancel: return zh ? L"取消" : L"Cancel";
        case UiString::ButtonOk: return zh ? L"确定" : L"OK";
        case UiString::ButtonYes: return zh ? L"是" : L"Yes";
        case UiString::ButtonYesToAll: return zh ? L"全部是" : L"Yes to All";
        case UiString::ButtonAutoRename: return zh ? L"自动重命名" : L"Auto Rename";
        case UiString::ButtonNoToAll: return zh ? L"全部否" : L"No to All";
        case UiString::ButtonNo: return zh ? L"否" : L"No";
        case UiString::TitleExtracting: return zh ? L"正在解压" : L"Extracting";
        case UiString::TitleTesting: return zh ? L"正在测试压缩包" : L"Testing archive";
        case UiString::TitlePasswordRequired: return zh ? L"需要密码" : L"Password required";
        case UiString::MessageEnterPassword: return zh ? L"请输入此压缩包的密码:" : L"Enter the password for this archive:";
        case UiString::MessageWrongPassword: return zh ? L"密码不正确，请重新输入:" : L"The password is incorrect. Please enter it again:";
        case UiString::PasswordPlaceholder: return zh ? L"密码" : L"Password";
        case UiString::PasswordConfirmPlaceholder: return zh ? L"确认密码" : L"Confirm password";
        case UiString::TitleConfirmReplace: return zh ? L"确认替换文件" : L"Confirm file replacement";
        case UiString::TitleProperties: return zh ? L"属性" : L"Properties";
        case UiString::TitleRename: return zh ? L"重命名" : L"Rename";
        case UiString::HintEnterNewName: return zh ? L"请输入新名称:" : L"Enter a new name:";
        case UiString::TitleAddToArchive: return zh ? L"添加到压缩包" : L"Add to archive";
        case UiString::ItemSelected: return zh ? L"个项目已选中" : L"item selected";
        case UiString::ItemsSelected: return zh ? L"个项目已选中" : L"items selected";
        case UiString::LabelArchiveName: return zh ? L"压缩包名称" : L"Archive name";
        case UiString::PlaceholderArchiveName: return zh ? L"压缩包的完整路径或文件名" : L"Full path or file name of the archive";
        case UiString::LabelArchiveFormat: return zh ? L"压缩包格式" : L"Archive format";
        case UiString::LabelCompressionLevel: return zh ? L"压缩级别" : L"Compression level";
        case UiString::LabelMethod: return zh ? L"方法" : L"Method";
        case UiString::LabelDictionarySize: return zh ? L"字典大小 (如 16m)" : L"Dictionary size (e.g. 16m)";
        case UiString::LabelWordSize: return zh ? L"字长 (如 64)" : L"Word size (e.g. 64)";
        case UiString::LabelThreads: return zh ? L"线程数" : L"Threads";
        case UiString::LabelVolumeSize: return zh ? L"分卷大小 (如 10m)" : L"Split into volumes (e.g. 10m)";
        case UiString::PlaceholderAuto: return zh ? L"自动" : L"auto";
        case UiString::PlaceholderSingleFile: return zh ? L"单个文件" : L"single file";
        case UiString::LabelSolidBlock: return zh ? L"固实块" : L"Solid block";
        case UiString::LabelEncryptWithPassword: return zh ? L"使用密码加密" : L"Encrypt with password";
        case UiString::LabelEncryptHeaders: return zh ? L"加密文件名与头信息 (7z)" : L"Encrypt file names and headers (7z)";
        case UiString::LabelZipAes: return zh ? L"AES-256 (zip)" : L"AES-256 (zip)";
        case UiString::LabelAdvancedParams: return zh ? L"高级参数 (-m，以空格或分号分隔)" : L"Advanced parameters (-m, space or semicolon separated)";
        case UiString::PlaceholderAdvancedParams: return zh ? L"例如 fb=64 mc=24" : L"e.g. fb=64 mc=24";
        case UiString::MethodDefault: return zh ? L"(默认)" : L"(default)";
        case UiString::LevelStore: return zh ? L"仅存储 (0)" : L"Store (0)";
        case UiString::LevelFastest: return zh ? L"最快 (1)" : L"Fastest (1)";
        case UiString::LevelFast: return zh ? L"较快 (3)" : L"Fast (3)";
        case UiString::LevelNormal: return zh ? L"标准 (5)" : L"Normal (5)";
        case UiString::LevelMaximum: return zh ? L"最大 (7)" : L"Maximum (7)";
        case UiString::LevelUltra: return zh ? L"极限 (9)" : L"Ultra (9)";
        case UiString::ThreadsAuto: return zh ? L"自动" : L"Auto";
        case UiString::TitleSettings: return zh ? L"设置" : L"Settings";
        case UiString::LabelTheme: return zh ? L"主题" : L"Theme";
        case UiString::ThemeSystem: return zh ? L"跟随系统" : L"Follow system";
        case UiString::ThemeLight: return zh ? L"浅色" : L"Light";
        case UiString::ThemeDark: return zh ? L"深色" : L"Dark";
        case UiString::LabelLanguage: return zh ? L"语言" : L"Language";
        case UiString::LanguageSystem: return zh ? L"跟随系统" : L"System";
        case UiString::LanguageEnglish: return L"English";
        case UiString::LanguageChinese: return L"中文";
        case UiString::LabelShowHiddenFiles: return zh ? L"显示隐藏文件" : L"Show hidden files";
        case UiString::LabelDefaultCompressFormat: return zh ? L"默认压缩格式" : L"Default archive format";
        case UiString::LabelDefaultCompressLevel: return zh ? L"默认压缩级别" : L"Default compression level";
        case UiString::LabelDefaultHashMethods: return zh ? L"默认哈希算法" : L"Default hash methods";
        case UiString::PlaceholderHashMethods: return zh ? L"例如 SHA256,CRC32" : L"e.g. SHA256,CRC32";
        case UiString::TitleHashing: return zh ? L"正在计算哈希" : L"Hashing";
        case UiString::TitleBenchmark: return zh ? L"基准测试" : L"Benchmark";
        case UiString::SubtitleBenchmark: return zh ? L"正在测量压缩与解压速度..." : L"Measuring compression and decompression speed...";
        case UiString::SubtitleExtractingArchive: return zh ? L"正在解压压缩包" : L"Extracting archive";
        case UiString::SubtitleTestingArchive: return zh ? L"正在测试压缩包" : L"Testing archive";
        case UiString::SubtitleHashing: return zh ? L"正在计算哈希" : L"Hashing";
        case UiString::ButtonOpenFolderGui: return zh ? L"打开文件夹" : L"Open folder";
        case UiString::AboutTitle: return zh ? L"关于 7zip-WinUI" : L"About 7zip-WinUI";
        case UiString::AboutSubtitle: return zh ? L"7zip-WinUI 文件管理器 (WinUI 3)" : L"7zip-WinUI File Manager (WinUI 3)";
        case UiString::AboutDescription: return zh ? L"基于 7-Zip 压缩核心的 7-Zip WinUI 实现。" : L"A 7-Zip WinUI implementation powered by the 7-Zip compression core.";
        case UiString::AboutLicense: return zh ? L"7-Zip 是遵循 GNU LGPL 的自由软件；RAR 解压代码受 UnRAR 限制条款约束。" : L"7-Zip is free software distributed under the GNU LGPL. The UnRAR restriction applies to RAR decompression code.";
        case UiString::StatusCompleted: return zh ? L"已完成" : L"Completed";
        case UiString::StatusFailed: return zh ? L"失败" : L"Failed";
        case UiString::StatusCanceled: return zh ? L"已取消" : L"Canceled";
        case UiString::LabelElapsed: return zh ? L"已用时间" : L"Elapsed time";
        case UiString::LabelRemaining: return zh ? L"剩余时间" : L"Remaining time";
        case UiString::LabelFiles: return zh ? L"文件" : L"Files";
        case UiString::LabelTotalSize: return zh ? L"总大小" : L"Total size";
        case UiString::LabelSpeed: return zh ? L"速度" : L"Speed";
        case UiString::LabelProcessed: return zh ? L"已处理" : L"Processed";
        case UiString::LabelPackedSize: return zh ? L"压缩后大小" : L"Compressed size";
        case UiString::LabelRatio: return zh ? L"压缩率" : L"Ratio";
        case UiString::StatusPreparing: return zh ? L"正在准备..." : L"Preparing...";
        case UiString::StatusScanningFiles: return zh ? L"正在搜索..." : L"Scanning...";
        case UiString::StatusOpeningArchive: return zh ? L"正在打开压缩包..." : L"Opening archive...";
        case UiString::StatusCreatingArchive: return zh ? L"正在创建压缩包..." : L"Creating archive...";
        case UiString::StatusUpdatingArchive: return zh ? L"正在更新压缩包..." : L"Updating archive...";
        case UiString::StatusAddingFiles: return zh ? L"正在添加文件..." : L"Adding files...";
        case UiString::StatusDeletingItems: return zh ? L"正在删除项目..." : L"Deleting items...";
        case UiString::StatusDeletingSourceFiles: return zh ? L"正在删除源文件..." : L"Deleting source files...";
        case UiString::StatusHashingFiles: return zh ? L"正在计算哈希..." : L"Hashing files...";
        case UiString::StatusCompressing: return zh ? L"正在压缩..." : L"Compressing...";
        case UiString::StatusDecompressing: return zh ? L"正在解压..." : L"Decompressing...";
        case UiString::StatusExtracting: return zh ? L"正在解压..." : L"Extracting...";
        case UiString::StatusTesting: return zh ? L"正在测试..." : L"Testing...";
        case UiString::StatusCanceling: return zh ? L"正在取消..." : L"Canceling...";
        case UiString::SubtitleCompressing: return zh ? L"正在压缩" : L"Compressing";
        case UiString::SubtitleUpdatingArchive: return zh ? L"正在更新压缩包" : L"Updating archive";
        case UiString::SubtitleDeletingItems: return zh ? L"正在删除项目" : L"Deleting items";
        case UiString::SubtitleRenamingItems: return zh ? L"正在重命名项目" : L"Renaming items";
        default: return {};
        }
    }
}
