static bool availableDirectory(const std::wstring& path) {
    if (path.empty()) return false;
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
}

static std::wstring settingsDirectory() {
    wchar_t path[MAX_PATH];
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, path))) return {};
    std::wstring folder = std::wstring(path) + L"\\HSILite-V4";
    if (!CreateDirectoryW(folder.c_str(), nullptr) && !availableDirectory(folder)) return {};
    return folder;
}

class FolderHistory {
    std::wstring file;
    std::wstring last;
public:
    void load(const std::wstring& folder, const wchar_t* name) {
        last.clear();
        file = folder.empty() ? std::wstring() : folder + L"\\" + name;
        try {
            if (!file.empty() && hsi::exists(file)) last = hsi::wide(hsi::readText(file));
        } catch (...) {
            // The picker can still open when a preference cannot be loaded.
        }
    }

    std::wstring initialDirectory() const {
        return availableDirectory(last) ? last : std::wstring();
    }

    void remember(const std::wstring& path) {
        if (!availableDirectory(path)) return;
        last = path;
        if (file.empty()) return;
        wchar_t temporary[MAX_PATH];
        const auto folder = hsi::dirname(file);
        if (!GetTempFileNameW(folder.c_str(), L"hsi", 0, temporary)) return;
        try {
            hsi::writeText(temporary, hsi::utf8(last));
            if (MoveFileExW(temporary, file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return;
        } catch (...) {
            // Keep the in-session preference if saving it fails.
        }
        DeleteFileW(temporary);
    }
};
