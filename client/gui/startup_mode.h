#pragma once
#include "wt_types.h"
#include <windows.h>
#include <string>

inline std::wstring startup_command(const wchar_t *exe, WT_StartupMode mode) {
    if (mode == WT_STARTUP_OFF) return {};
    std::wstring command = L"\"" + std::wstring(exe) + L"\"";
    if (mode == WT_STARTUP_BACKGROUND) command += L" --minimized";
    return command;
}

inline LSTATUS write_startup_mode(const wchar_t *path, const wchar_t *name, const wchar_t *exe, WT_StartupMode mode) {
    HKEY key = nullptr;
    LSTATUS result = RegOpenKeyExW(HKEY_CURRENT_USER, path, 0, KEY_SET_VALUE, &key);
    if (result == ERROR_FILE_NOT_FOUND && mode == WT_STARTUP_OFF) return ERROR_SUCCESS;
    if (result == ERROR_FILE_NOT_FOUND) result = RegCreateKeyExW(HKEY_CURRENT_USER, path, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr);
    if (result != ERROR_SUCCESS) return result;
    if (mode == WT_STARTUP_OFF) {
        result = RegDeleteValueW(key, name);
        if (result == ERROR_FILE_NOT_FOUND) result = ERROR_SUCCESS;
    } else {
        const auto command = startup_command(exe, mode);
        result = RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE *>(command.c_str()),
                               static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
    }
    RegCloseKey(key);
    return result;
}
