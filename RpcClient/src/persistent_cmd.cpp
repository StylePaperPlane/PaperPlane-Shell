#include "pch.h"
#include "persistent_cmd.h"

#include <cstdint>
#include <memory>
#include <string>
#include <utility>

#include "api_resolver.h"
#include "internal/shell_command_runner.h"
#include "internal/shell_directory_probe.h"
#include "internal/shell_process_session.h"
#include "shell_protocol.h"

PersistentCmd::PersistentCmd()
    : shell_(std::make_unique<ShellProcessSession>()),
      directoryProbe_(std::make_unique<ShellDirectoryProbe>()),
      commandRunner_(
          std::make_unique<ShellCommandRunner>(*shell_)) {}

PersistentCmd::~PersistentCmd() {
    Cleanup();
}

bool PersistentCmd::Init() {
    Cleanup();

    const auto getCurrentProcessId =
        rpc::api::Resolve<decltype(&GetCurrentProcessId)>(
            rpc::api::H_GetCurrentProcessId);
    if (getCurrentProcessId == nullptr) {
        return false;
    }

    ++shellGeneration_;
    shellInstanceId_ =
        CreateShellInstanceId(getCurrentProcessId());
    {
        const std::lock_guard lock(directoryMutex_);
        shellDirectory_ = {
            shellGeneration_,
            shellInstanceId_,
            {}};
    }

    if (!directoryProbe_->Prepare() || !shell_->Start()) {
        Cleanup();
        return false;
    }
    if (!RefreshDirectoryState()) {
        // A live shell with an unknown directory is still useful. Keep the
        // session and report the unknown state rather than freezing startup.
        SetDirectoryPath({});
    }
    return true;
}

bool PersistentCmd::ResizeTerminal(TerminalSize size) {
    return shell_->Resize(size);
}

AsyncShellDirectory PersistentCmd::ShellDirectory() const {
    const std::lock_guard lock(directoryMutex_);
    return shellDirectory_;
}

bool PersistentCmd::EnsureShell() {
    DWORD exitCode = 0;
    if (shell_->IsRunning(&exitCode) && shell_->IsReady()) {
        return true;
    }
    shell_->Stop();
    return Init();
}

bool PersistentCmd::RefreshDirectoryState() {
    std::string directory;
    if (!directoryProbe_->Refresh(*shell_, directory)) {
        SetDirectoryPath({});
        return false;
    }
    SetDirectoryPath(std::move(directory));
    return true;
}

void PersistentCmd::SetDirectoryPath(std::string path) {
    const std::lock_guard lock(directoryMutex_);
    shellDirectory_.generation = shellGeneration_;
    shellDirectory_.instanceId = shellInstanceId_;
    shellDirectory_.workingDirectory = std::move(path);
}

AsyncCommandCompletion PersistentCmd::Run(
    const AsyncCommandInvocation& invocation,
    std::stop_token stop,
    const AsyncCommandOutput& onOutput,
    const AsyncCommandInputProvider& takeInput) {
    if (stop.stop_requested()) {
        return {"cancelled", std::nullopt};
    }
    if (!EnsureShell()) {
        return {
            "startup_failed",
            std::nullopt,
            shell_->LastErrorValue()};
    }

    auto completion = commandRunner_->Run(
        invocation,
        stop,
        onOutput,
        takeInput);
    if (shell_->IsRunning()) {
        RefreshDirectoryState();
    } else {
        SetDirectoryPath({});
    }
    return completion;
}

void PersistentCmd::Cleanup() {
    shell_->Stop();
    SetDirectoryPath({});
    directoryProbe_->Cleanup();
}
