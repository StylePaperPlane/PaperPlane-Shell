#include "pch.h"
#include "internal/shell_directory_probe.h"

#include <cstdint>
#include <cwchar>
#include <string_view>
#include <utility>
#include <vector>

#include "async_command_types.h"
#include "internal/shell_process_session.h"
#include "shell_protocol.h"

namespace {

std::string OemPathFromWide(const std::wstring& path) {
    if (path.empty()) {
        return {};
    }
    const int length = WideCharToMultiByte(
        CP_OEMCP,
        0,
        path.data(),
        static_cast<int>(path.size()),
        nullptr,
        0,
        nullptr,
        nullptr);
    if (length <= 0) {
        return {};
    }

    std::string result(static_cast<std::size_t>(length), '\0');
    if (WideCharToMultiByte(
            CP_OEMCP,
            0,
            path.data(),
            static_cast<int>(path.size()),
            result.data(),
            length,
            nullptr,
            nullptr) != length) {
        return {};
    }
    return result;
}

std::string Utf8FromOem(std::string_view text) {
    if (text.empty()) {
        return {};
    }
    const int wideLength = MultiByteToWideChar(
        CP_OEMCP,
        MB_ERR_INVALID_CHARS,
        text.data(),
        static_cast<int>(text.size()),
        nullptr,
        0);
    if (wideLength <= 0) {
        return {};
    }

    std::wstring wide(static_cast<std::size_t>(wideLength), L'\0');
    if (MultiByteToWideChar(
            CP_OEMCP,
            MB_ERR_INVALID_CHARS,
            text.data(),
            static_cast<int>(text.size()),
            wide.data(),
            wideLength) != wideLength) {
        return {};
    }

    const int utf8Length = WideCharToMultiByte(
        CP_UTF8,
        0,
        wide.data(),
        wideLength,
        nullptr,
        0,
        nullptr,
        nullptr);
    if (utf8Length < 0) {
        return {};
    }

    std::string result(static_cast<std::size_t>(utf8Length), '\0');
    if (utf8Length != 0 &&
        WideCharToMultiByte(
            CP_UTF8,
            0,
            wide.data(),
            wideLength,
            result.data(),
            utf8Length,
            nullptr,
            nullptr) != utf8Length) {
        return {};
    }
    return result;
}

}  // namespace

ShellDirectoryProbe::~ShellDirectoryProbe() {
    Cleanup();
}

bool ShellDirectoryProbe::Prepare() {
    Cleanup();

    std::vector<wchar_t> temporaryPath(32768, L'\0');
    const DWORD temporaryLength = GetTempPathW(
        static_cast<DWORD>(temporaryPath.size()),
        temporaryPath.data());
    if (temporaryLength == 0 ||
        temporaryLength >= temporaryPath.size()) {
        return false;
    }

    std::wstring filePath(32768, L'\0');
    if (GetTempFileNameW(
            temporaryPath.data(),
            L"rpc",
            0,
            filePath.data()) == 0) {
        return false;
    }
    filePath.resize(std::wcslen(filePath.c_str()));

    const std::string commandPath = OemPathFromWide(filePath);
    if (commandPath.empty()) {
        DeleteFileW(filePath.c_str());
        return false;
    }
    path_ = std::move(filePath);
    commandPath_ = commandPath;
    return true;
}

bool ShellDirectoryProbe::Refresh(
    ShellProcessSession& shell,
    std::string& directory) {
    directory.clear();
    if (commandPath_.empty() || path_.empty()) {
        return false;
    }

    if (!shell.WriteLine(BuildShellDirectoryReadyCommand(
            commandPath_,
            shell.PromptToken())) ||
        !shell.WaitForReady()) {
        return false;
    }

    const HANDLE file = CreateFileW(
        path_.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }

    std::string bytes;
    char buffer[4096] = {};
    DWORD read = 0;
    while (bytes.size() < kShellWorkingDirectoryMaxLength &&
        ReadFile(
            file,
            buffer,
            static_cast<DWORD>(sizeof(buffer)),
            &read,
            nullptr) &&
        read != 0) {
        bytes.append(buffer, read);
    }
    CloseHandle(file);

    while (!bytes.empty() &&
        (bytes.back() == '\r' || bytes.back() == '\n')) {
        bytes.pop_back();
    }
    directory = Utf8FromOem(bytes);
    return !directory.empty();
}

void ShellDirectoryProbe::Cleanup() {
    if (!path_.empty()) {
        DeleteFileW(path_.c_str());
    }
    commandPath_.clear();
    path_.clear();
}
