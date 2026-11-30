#include "pch.h"
#include "Infrastructure/CoreProcess.h"

#include <wil/resource.h>

#include "Infrastructure/ExecutablePath.h"
#include "internal/pipe_transport.h"

namespace rpc::ui {
namespace {

constexpr wchar_t kStartupMutex[] = L"Local\\PaperPlane.RemoteShell.Core.Startup.v1";
constexpr ULONGLONG kStartupTimeoutMs = 10000;

CoreProcessError Win32Error(std::string_view operation, DWORD code = GetLastError()) {
    return CoreProcessError(std::string(operation) + "（错误 " + std::to_string(code) + "）。");
}

bool PipeExists(const std::wstring& path) {
    return WaitNamedPipeW(path.c_str(), 1) || GetLastError() != ERROR_FILE_NOT_FOUND;
}

std::filesystem::path FindCompanion(const wchar_t* file, const char* missingMessage) {
    const auto application = ApplicationPath();
    if (application.empty()) throw CoreProcessError("无法定位 PaperPlane Remote Shell 的安装目录。");
    const auto path = application.parent_path() / file;
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error)) throw CoreProcessError(missingMessage);
    return path;
}

wil::unique_handle StartCore(const std::filesystem::path& path, std::uint16_t port, HANDLE job) {
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<std::byte> buffer(size);
    const auto attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(buffer.data());
    if (!InitializeProcThreadAttributeList(attributes, 1, 0, &size))
        throw Win32Error("无法初始化 Core 启动参数");
    const auto cleanup = wil::scope_exit([attributes] { DeleteProcThreadAttributeList(attributes); });
    if (!UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, &job, sizeof(job), nullptr, nullptr))
        throw Win32Error("无法配置 Core 进程组");

    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.lpAttributeList = attributes;
    PROCESS_INFORMATION process{};
    auto command = L'"' + path.native() + L"\" --endpoint " + std::to_wstring(port);
    if (!CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, FALSE,
            EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW, nullptr, path.parent_path().c_str(),
            &startup.StartupInfo, &process)) throw Win32Error("无法启动 RpcServerCore.exe");
    const wil::unique_handle thread{process.hThread};
    return wil::unique_handle{process.hProcess};
}

}

struct CoreProcess::Impl {
    wil::unique_handle job;
    wil::unique_handle process;
};

CoreProcess::CoreProcess() : impl_(std::make_unique<Impl>()) {}
CoreProcess::~CoreProcess() = default;

bool CoreProcess::EnsureRunning(std::string_view pipe, std::uint16_t port, std::stop_token stop) {
    const wil::unique_handle mutex{CreateMutexW(nullptr, FALSE, kStartupMutex)};
    if (!mutex) throw Win32Error("无法协调 Core 启动");
    const auto deadline = GetTickCount64() + kStartupTimeoutMs;
    for (;;) {
        if (stop.stop_requested()) throw CoreProcessError("Core 启动已取消。");
        const auto result = WaitForSingleObject(mutex.get(), 50);
        if (result == WAIT_OBJECT_0 || result == WAIT_ABANDONED) break;
        if (result != WAIT_TIMEOUT) throw Win32Error("无法等待另一个窗口启动 Core");
        if (GetTickCount64() >= deadline) throw CoreProcessError("等待另一个窗口启动 Core 超时。");
    }
    const auto release = wil::scope_exit([&] { ReleaseMutex(mutex.get()); });

    const auto pipePath = server_ipc::PipePath(pipe);
    if (PipeExists(pipePath)) return false;
    const bool starting = !IsOwnedAndRunning();
    if (starting) {
        const auto path = FindCompanion(L"RpcServerCore.exe", "找不到 RpcServerCore.exe。请将 Core 与 pplrs.exe 放在同一目录。");
        wil::unique_handle job{CreateJobObjectW(nullptr, nullptr)};
        if (!job) throw Win32Error("无法创建 Core 进程组");
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
            throw Win32Error("无法配置 Core 进程组");
        impl_->process = StartCore(path, port, job.get());
        impl_->job = std::move(job);
    }

    const auto readyDeadline = GetTickCount64() + kStartupTimeoutMs;
    while (!stop.stop_requested() && GetTickCount64() < readyDeadline) {
        if (WaitForSingleObject(impl_->process.get(), 50) == WAIT_OBJECT_0) {
            DWORD code = 0;
            GetExitCodeProcess(impl_->process.get(), &code);
            if (PipeExists(pipePath)) return false;
            throw Win32Error("Core 在启动完成前已退出", code);
        }
        if (PipeExists(pipePath)) return starting;
    }
    Stop();
    throw CoreProcessError(stop.stop_requested() ? "Core 启动已取消。" : "Core 未在规定时间内就绪。");
}

bool CoreProcess::IsOwnedAndRunning() const {
    return impl_->process && WaitForSingleObject(impl_->process.get(), 0) == WAIT_TIMEOUT;
}

void CoreProcess::Stop() {
    impl_->job.reset();
    if (impl_->process && WaitForSingleObject(impl_->process.get(), 5000) != WAIT_OBJECT_0)
        throw CoreProcessError("等待 Core 退出超时。");
    impl_->process.reset();
}

std::optional<std::string> OpenConsoleHost() {
    try {
        const auto path = FindCompanion(L"ConsoleHost.exe",
            "找不到 ConsoleHost.exe。请将控制台程序与 pplrs.exe 放在同一目录。");
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(path.c_str(), nullptr, nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE, nullptr,
                path.parent_path().c_str(), &startup, &process)) throw Win32Error("无法打开控制台程序");
        const wil::unique_handle thread{process.hThread};
        const wil::unique_handle child{process.hProcess};
        return std::nullopt;
    } catch (const CoreProcessError& error) {
        return error.what();
    }
}

}
