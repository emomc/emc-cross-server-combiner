#include "core_library.h"

#include <shobjidl.h>
#include <wrl/client.h>

#include <algorithm>
#include <cwchar>
#include <iterator>
#include <limits>
#include <memory>
#include <utility>

namespace {

constexpr wchar_t SettingsKey[] = L"Software\\EMC\\ServerCoreCombiner";
constexpr wchar_t CoreListValue[] = L"CorePaths";

bool IsJar(const std::wstring& path) {
    constexpr int extensionLength = 4;
    return path.size() >= extensionLength &&
        CompareStringOrdinal(path.c_str() + path.size() - extensionLength, extensionLength,
            L".jar", extensionLength, TRUE) == CSTR_EQUAL;
}

LSTATUS SaveCorePaths(const CorePaths& paths) {
    std::wstring contents;
    for (const auto& path : paths) {
        contents.append(path);
        contents.push_back(L'\0');
    }
    contents.push_back(L'\0');
    if (contents.size() > std::numeric_limits<DWORD>::max() / sizeof(wchar_t)) {
        return ERROR_FILE_TOO_LARGE;
    }

    HKEY key = nullptr;
    const LSTATUS openResult = RegCreateKeyExW(HKEY_CURRENT_USER, SettingsKey, 0, nullptr,
        REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr, &key, nullptr);
    if (openResult != ERROR_SUCCESS) return openResult;

    const auto bytes = static_cast<DWORD>(contents.size() * sizeof(wchar_t));
    const LSTATUS result = RegSetValueExW(key, CoreListValue, 0, REG_MULTI_SZ,
        reinterpret_cast<const BYTE*>(contents.data()), bytes);
    RegCloseKey(key);
    return result;
}

} // namespace

bool ContainsCore(const CorePaths& paths, const std::wstring& path) {
    return std::any_of(paths.begin(), paths.end(), [&path](const std::wstring& existing) {
        return CompareStringOrdinal(existing.c_str(), -1, path.c_str(), -1, TRUE) == CSTR_EQUAL;
    });
}

HRESULT PickCoreFiles(HWND owner, CorePaths& paths) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IFileOpenDialog> dialog;
    HRESULT result = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(dialog.GetAddressOf()));
    if (FAILED(result)) return result;

    FILEOPENDIALOGOPTIONS options = 0;
    result = dialog->GetOptions(&options);
    if (FAILED(result)) return result;
    result = dialog->SetOptions(options | FOS_ALLOWMULTISELECT | FOS_FILEMUSTEXIST |
        FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR);
    if (FAILED(result)) return result;

    const COMDLG_FILTERSPEC fileTypes[] = {{L"Minecraft 服务器核心 (*.jar)", L"*.jar"}};
    result = dialog->SetFileTypes(static_cast<UINT>(std::size(fileTypes)), fileTypes);
    if (FAILED(result)) return result;
    dialog->SetTitle(L"选择 Minecraft 服务器核心");
    dialog->SetOkButtonLabel(L"选择文件");
    result = dialog->Show(owner);
    if (FAILED(result)) return result;

    ComPtr<IShellItemArray> items;
    result = dialog->GetResults(items.GetAddressOf());
    if (FAILED(result)) return result;

    DWORD count = 0;
    result = items->GetCount(&count);
    if (FAILED(result)) return result;

    CorePaths selection;
    selection.reserve(count);
    for (DWORD index = 0; index < count; ++index) {
        ComPtr<IShellItem> item;
        result = items->GetItemAt(index, item.GetAddressOf());
        if (FAILED(result)) return result;

        PWSTR rawPath = nullptr;
        result = item->GetDisplayName(SIGDN_FILESYSPATH, &rawPath);
        if (FAILED(result)) return result;
        std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> path(rawPath, CoTaskMemFree);
        if (!IsJar(path.get())) return HRESULT_FROM_WIN32(ERROR_BAD_FORMAT);
        if (!ContainsCore(selection, path.get())) selection.emplace_back(path.get());
    }
    paths = std::move(selection);
    return S_OK;
}

LSTATUS LoadCorePaths(CorePaths& paths) {
    DWORD bytes = 0;
    constexpr DWORD flags = RRF_RT_REG_MULTI_SZ;
    LSTATUS result = RegGetValueW(HKEY_CURRENT_USER, SettingsKey, CoreListValue, flags,
        nullptr, nullptr, &bytes);
    if (result == ERROR_FILE_NOT_FOUND) {
        paths.clear();
        return ERROR_SUCCESS;
    }
    if (result != ERROR_SUCCESS) return result;

    std::vector<wchar_t> contents;
    do {
        contents.assign(bytes / sizeof(wchar_t) + 2, L'\0');
        DWORD bufferSize = static_cast<DWORD>(contents.size() * sizeof(wchar_t));
        result = RegGetValueW(HKEY_CURRENT_USER, SettingsKey, CoreListValue, flags,
            nullptr, contents.data(), &bufferSize);
        bytes = bufferSize;
    } while (result == ERROR_MORE_DATA);
    if (result != ERROR_SUCCESS) return result;

    CorePaths loaded;
    for (const wchar_t* entry = contents.data(); *entry; entry += std::wcslen(entry) + 1) {
        loaded.emplace_back(entry);
    }
    paths = std::move(loaded);
    return ERROR_SUCCESS;
}

LSTATUS AddCorePaths(const CorePaths& additions, CorePaths& updatedPaths) {
    HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Local\\EMC.ServerCoreCombiner.CorePaths");
    if (!mutex) return static_cast<LSTATUS>(GetLastError());

    const DWORD wait = WaitForSingleObject(mutex, 3000);
    LSTATUS result = wait == WAIT_TIMEOUT ? ERROR_TIMEOUT : static_cast<LSTATUS>(GetLastError());
    if (wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED) {
        result = LoadCorePaths(updatedPaths);
        if (result == ERROR_SUCCESS) {
            for (const auto& path : additions) {
                if (!ContainsCore(updatedPaths, path)) updatedPaths.push_back(path);
            }
            result = SaveCorePaths(updatedPaths);
        }
        ReleaseMutex(mutex);
    }
    CloseHandle(mutex);
    return result;
}
