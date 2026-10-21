#pragma once

#include <Windows.h>

#include <cstdarg>
#include <cstdio>
#include <cwchar>
#include <iterator>

inline bool CryptoDiagEnabled() {
    static const bool enabled = []() {
        wchar_t value[8]{};
        return GetEnvironmentVariableW(
                   L"CRYPTO_DIAG",
                   value,
                   static_cast<DWORD>(std::size(value))) > 0;
    }();
    return enabled;
}

inline void CryptoDiagLog(const char* format, ...) {
    if (!CryptoDiagEnabled()) {
        return;
    }

    wchar_t tempPath[MAX_PATH]{};
    wchar_t logPath[MAX_PATH]{};
    if (GetTempPathW(static_cast<DWORD>(std::size(tempPath)), tempPath) == 0 ||
        swprintf_s(logPath, L"%sCryptoDiag.log", tempPath) <= 0) {
        return;
    }

    char message[1024]{};
    va_list arguments;
    va_start(arguments, format);
    _vsnprintf_s(message, sizeof(message), _TRUNCATE, format, arguments);
    va_end(arguments);

    SYSTEMTIME localTime{};
    GetLocalTime(&localTime);

    char line[1280]{};
    const int prefixLength = _snprintf_s(
        line,
        sizeof(line),
        _TRUNCATE,
        "%04u-%02u-%02u %02u:%02u:%02u.%03u pid=%lu ",
        localTime.wYear,
        localTime.wMonth,
        localTime.wDay,
        localTime.wHour,
        localTime.wMinute,
        localTime.wSecond,
        localTime.wMilliseconds,
        GetCurrentProcessId());
    if (prefixLength <= 0) {
        return;
    }

    _snprintf_s(
        line + prefixLength,
        sizeof(line) - static_cast<size_t>(prefixLength),
        _TRUNCATE,
        "%s\r\n",
        message);

    wchar_t wideLine[1280]{};
    const int wideLength = MultiByteToWideChar(
        CP_ACP,
        0,
        line,
        -1,
        wideLine,
        static_cast<int>(std::size(wideLine)));
    if (wideLength <= 1) {
        return;
    }

    char utf8Line[4096]{};
    const int utf8Length = WideCharToMultiByte(
        CP_UTF8,
        0,
        wideLine,
        -1,
        utf8Line,
        static_cast<int>(std::size(utf8Line)),
        nullptr,
        nullptr);
    if (utf8Length <= 1) {
        return;
    }

    HANDLE file = CreateFileW(
        logPath,
        FILE_APPEND_DATA,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }

    DWORD written = 0;
    WriteFile(
        file,
        utf8Line,
        static_cast<DWORD>(utf8Length - 1),
        &written,
        nullptr);
    CloseHandle(file);
}
