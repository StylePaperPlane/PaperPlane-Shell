#include "pch.h"
#include "internal/shell_directory_probe.h"

#include <cstdint>
#include <cwchar>
#include <string_view>
#include <utility>
#include <vector>

#include "api_resolver.h"
#include "async_command_types.h"
#include "internal/shell_process_session.h"
#include "shell_protocol.h"

namespace {

std::string OemPathFromWide(const std::wstring& path) {
    if (path.empty()) {
        return {};
    }
    const auto wideCharToMultiByte =
        rpc::api::Resolve<decltype(&WideCharToMultiByte)>(
            rpc::api::H_WideCharToMultiByte);
    if (wideCharToMultiByte == nullptr) {
        return {};
    }

    const int length = wideCharToMultiByte(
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
    if (wideCharToMultiByte(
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
    const auto multiByteToWideChar =
        rpc::api::Resolve<decltype(&MultiByteToWideChar)>(
            rpc::api::H_MultiByteToWideChar);
    const auto wideCharToMultiByte =
        rpc::api::Resolve<decltype(&WideCharToMultiByte)>(
            rpc::api::H_WideCharToMultiByte);
    if (multiByteToWideChar == nullptr ||
        wideCharToMultiByte == nullptr) {
        return {};
    }

    const int wideLength = multiByteToWideChar(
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
    if (multiByteToWideChar(
            CP_OEMCP,
            MB_ERR_INVALID_CHARS,
            text.data(),
            static_cast<int>(text.size()),
            wide.data(),
            wideLength) != wideLength) {
        return {};
    }

    const int utf8Length = wideCharToMultiByte(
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
        wideCharToMultiByte(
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

    const auto getTempPathW =
        rpc::api::Resolve<decltype(&GetTempPathW)>(rpc::api::H_GetTempPathW);
    const auto getTempFileNameW =
        rpc::api::Resolve<decltype(&GetTempFileNameW)>(
            rpc::api::H_GetTempFileNameW);
    const auto deleteFileW =
        rpc::api::Resolve<decltype(&DeleteFileW)>(rpc::api::H_DeleteFileW);
    if (getTempPathW == nullptr ||
        getTempFileNameW == nullptr ||
        deleteFileW == nullptr) {
        return false;
    }

    std::vector<wchar_t> temporaryPath(32768, L'\0');
    const DWORD temporaryLength = getTempPathW(
        static_cast<DWORD>(temporaryPath.size()),
        temporaryPath.data());
    if (temporaryLength == 0 ||
        temporaryLength >= temporaryPath.size()) {
        return false;
    }

    std::wstring filePath(32768, L'\0');
    if (getTempFileNameW(
            temporaryPath.data(),
            L"rpc",
            0,
            filePath.data()) == 0) {
        return false;
    }
    filePath.resize(std::wcslen(filePath.c_str()));

    const std::string commandPath = OemPathFromWide(filePath);
    if (commandPath.empty()) {
        deleteFileW(filePath.c_str());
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

    const auto createFileW =
        rpc::api::Resolve<decltype(&CreateFileW)>(rpc::api::H_CreateFileW);
    const auto readFile =
        rpc::api::Resolve<decltype(&ReadFile)>(rpc::api::H_ReadFile);
    const auto closeHandle =
        rpc::api::Resolve<decltype(&CloseHandle)>(rpc::api::H_CloseHandle);
    if (createFileW == nullptr ||
        readFile == nullptr ||
        closeHandle == nullptr) {
        return false;
    }

    const HANDLE file = createFileW(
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
        readFile(
            file,
            buffer,
            static_cast<DWORD>(sizeof(buffer)),
            &read,
            nullptr) &&
        read != 0) {
        bytes.append(buffer, read);
    }
    closeHandle(file);

    while (!bytes.empty() &&
        (bytes.back() == '\r' || bytes.back() == '\n')) {
        bytes.pop_back();
    }
    directory = Utf8FromOem(bytes);
    return !directory.empty();
}

void ShellDirectoryProbe::Cleanup() {
    if (!path_.empty()) {
        const auto deleteFileW =
            rpc::api::Resolve<decltype(&DeleteFileW)>(
                rpc::api::H_DeleteFileW);
        if (deleteFileW != nullptr) {
            deleteFileW(path_.c_str());
        }
    }
    commandPath_.clear();
    path_.clear();
}
