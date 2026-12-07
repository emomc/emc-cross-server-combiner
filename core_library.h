#pragma once

#include <windows.h>

#include <string>
#include <vector>

using CorePaths = std::vector<std::wstring>;

bool ContainsCore(const CorePaths& paths, const std::wstring& path);
HRESULT PickCoreFiles(HWND owner, CorePaths& paths);
LSTATUS LoadCorePaths(CorePaths& paths);
LSTATUS AddCorePaths(const CorePaths& additions, CorePaths& updatedPaths);
