#include "pch.h"
#include "persistent_cmd.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

#include "elevated_shell_launcher.h"
#include "privileged_shell_process.h"
#include "shell_protocol.h"
#include "shell_stream_decoder.h"

namespace {

constexpr DWORD kPollIntervalMs = 25;
constexpr DWORD kReadBufferSize = 4096;

AsyncCommandCompletion StopShell(
    PrivilegedShellProcess& process,
    AsyncCommandCompletion result) {
    process.Stop();
    return result;
}

}  // namespace

PersistentCmd::PersistentCmd()
    : launcher_(std::make_unique<ElevatedShellLauncher>()),
      process_(std::make_unique<PrivilegedShellProcess>(*launcher_)) {}

PersistentCmd::~PersistentCmd() {
    Cleanup();
}

bool PersistentCmd::Init() {
    Cleanup();
    if (!process_->Start()) {
        return false;
    }

    promptToken_ = CreateShellPromptToken(GetCurrentProcessId());
    if (!WriteInputLine(BuildShellPromptCommand(promptToken_))) {
        Cleanup();
        return false;
    }
    return true;
}

bool PersistentCmd::EnsureShell() {
    DWORD exitCode = 0;
    if (process_->IsRunning(&exitCode)) {
        return true;
    }
    process_->Stop();
    return Init();
}

bool PersistentCmd::WaitForReady() {
    if (promptToken_.empty()) {
        return false;
    }

    const ULONGLONG deadline = GetTickCount64() + 5000;
    std::string output;
    output.swap(pendingRead_);
    while (GetTickCount64() < deadline) {
        const auto prompt = FindShellToken(output, promptToken_);
        if (prompt) {
            pendingRead_ = output.substr(*prompt + promptToken_.size());
            return true;
        }

        const ShellReadResult readResult =
            process_->Read(output, kReadBufferSize);
        if (readResult == ShellReadResult::Closed ||
            readResult == ShellReadResult::Error) {
            return false;
        }
        if (!process_->IsRunning()) {
            return false;
        }
        Sleep(kPollIntervalMs);
    }
    return false;
}

bool PersistentCmd::WriteInputLine(std::string_view text) {
    return process_->WriteLine(text);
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
        return {"startup_failed", std::nullopt, process_->LastErrorValue()};
    }
    if (!WaitForReady()) {
        return {"shell_not_ready", std::nullopt, process_->LastErrorValue()};
    }

    const std::string marker = BuildShellMarker(invocation.taskId);
    if (!WriteInputLine(
            BuildShellCommandLine(invocation.command, promptToken_))) {
        return {"input_failed", std::nullopt, process_->LastErrorValue()};
    }

    const ULONGLONG start = GetTickCount64();
    const ULONGLONG timeoutMs =
        1000ULL * invocation.timeoutSeconds.value_or(0);
    ShellStreamDecoder decoder;
    std::string raw;
    bool eof = false;
    bool markerSent = false;

    while (true) {
        if (stop.stop_requested()) {
            return StopShell(*process_, {"cancelled", std::nullopt});
        }
        if (timeoutMs != 0 &&
            GetTickCount64() - start >= timeoutMs) {
            return StopShell(*process_, {"timed_out", std::nullopt});
        }

        if (takeInput) {
            if (auto input = takeInput()) {
                if (!WriteInputLine(*input)) {
                    return StopShell(
                        *process_,
                        {"input_failed",
                            std::nullopt,
                            process_->LastErrorValue()});
                }
            }
        }

        if (!eof) {
            const ShellReadResult readResult =
                process_->Read(raw, kReadBufferSize);
            if (readResult == ShellReadResult::Closed) {
                eof = true;
            } else if (readResult == ShellReadResult::Error) {
                return StopShell(
                    *process_,
                    {"read_failed",
                        std::nullopt,
                        process_->LastErrorValue()});
            }
        }

        if (!markerSent && !eof) {
            const auto prompt = FindShellToken(raw, promptToken_);
            if (prompt) {
                if (!decoder.Append(
                        std::string_view(raw).substr(0, *prompt),
                        onOutput) ||
                    !decoder.Complete(onOutput)) {
                    return StopShell(
                        *process_,
                        {"invalid_output",
                            std::nullopt,
                            ERROR_NO_UNICODE_TRANSLATION});
                }
                raw.erase(0, *prompt + promptToken_.size());
                if (!WriteInputLine(BuildShellMarkerCommand(marker))) {
                    return StopShell(
                        *process_,
                        {"input_failed",
                            std::nullopt,
                            process_->LastErrorValue()});
                }
                markerSent = true;
            } else {
                const std::size_t safeLength =
                    raw.size() -
                    PendingShellTokenPrefixLength(raw, promptToken_);
                if (safeLength != 0) {
                    if (!decoder.Append(
                            std::string_view(raw).substr(0, safeLength),
                            onOutput)) {
                        return StopShell(
                            *process_,
                            {"invalid_output",
                                std::nullopt,
                                ERROR_NO_UNICODE_TRANSLATION});
                    }
                    raw.erase(0, safeLength);
                }
            }
        }

        if (markerSent) {
            const auto completion =
                ParseShellCompletionLine(raw, marker);
            if (completion) {
                if (!decoder.Append(
                        std::string_view(raw).substr(
                            0,
                            completion->markerPosition),
                        onOutput) ||
                    !decoder.Complete(onOutput)) {
                    return StopShell(
                        *process_,
                        {"invalid_output",
                            std::nullopt,
                            ERROR_NO_UNICODE_TRANSLATION});
                }
                pendingRead_.append(raw.substr(completion->consumed));
                return {"succeeded", completion->exitCode};
            }
        }

        if (!process_->IsRunning()) {
            eof = true;
        }

        if (eof) {
            if (!raw.empty()) {
                if (!decoder.Append(raw, onOutput) ||
                    !decoder.Complete(onOutput)) {
                    process_->Stop();
                    return {"invalid_output",
                        std::nullopt,
                        ERROR_NO_UNICODE_TRANSLATION};
                }
            } else if (!decoder.Complete(onOutput)) {
                process_->Stop();
                return {"invalid_output",
                    std::nullopt,
                    ERROR_NO_UNICODE_TRANSLATION};
            }

            DWORD exitCode = 0;
            const bool gotExitCode = process_->ExitCode(exitCode);
            process_->Stop();
            return {
                "shell_exited",
                gotExitCode
                    ? std::optional<std::uint32_t>(exitCode)
                    : std::nullopt,
                gotExitCode ? 0 : GetLastError()};
        }

        Sleep(kPollIntervalMs);
    }
}

void PersistentCmd::Cleanup() {
    process_->Stop();
    promptToken_.clear();
    pendingRead_.clear();
}
