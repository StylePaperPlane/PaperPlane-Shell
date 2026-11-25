#include "pch.h"
#include "internal/shell_command_runner.h"

#include <cstdint>
#include <string>
#include <string_view>

#include "api_resolver.h"
#include "internal/shell_process_session.h"
#include "shell_protocol.h"
#include "shell_stream_decoder.h"

namespace {

constexpr DWORD kPollIntervalMs = 25;
constexpr DWORD kReadBufferSize = 4096;

}  // namespace

ShellCommandRunner::ShellCommandRunner(ShellProcessSession& shell)
    : shell_(shell) {}

AsyncCommandCompletion ShellCommandRunner::Run(
    const AsyncCommandInvocation& invocation,
    std::stop_token stop,
    const AsyncCommandOutput& onOutput,
    const AsyncCommandInputProvider& takeInput) {
    if (stop.stop_requested()) {
        return {"cancelled", std::nullopt};
    }
    if (!shell_.IsReady()) {
        shell_.Stop();
        return {
            "shell_not_ready",
            std::nullopt,
            shell_.LastErrorValue()};
    }

    const auto getTickCount64 =
        rpc::api::Resolve<decltype(&GetTickCount64)>(
            rpc::api::H_GetTickCount64);
    const auto getLastError =
        rpc::api::Resolve<decltype(&GetLastError)>(rpc::api::H_GetLastError);
    const auto sleep =
        rpc::api::Resolve<decltype(&Sleep)>(rpc::api::H_Sleep);
    if (getTickCount64 == nullptr ||
        getLastError == nullptr ||
        sleep == nullptr) {
        return {"startup_failed", std::nullopt, ERROR_PROC_NOT_FOUND};
    }

    const auto& promptToken = shell_.PromptToken();
    const std::string marker = BuildShellMarker(invocation.taskId);
    if (!shell_.WriteLine(
            BuildShellCommandLine(invocation.command, promptToken))) {
        const DWORD error = shell_.LastErrorValue();
        shell_.Stop();
        return {"input_failed", std::nullopt, error};
    }

    const ULONGLONG start = getTickCount64();
    const ULONGLONG timeoutMs =
        1000ULL * invocation.timeoutSeconds.value_or(0);
    ShellStreamDecoder decoder;
    std::string raw;
    bool eof = false;
    bool markerSent = false;

    while (true) {
        if (stop.stop_requested()) {
            shell_.Stop();
            return {"cancelled", std::nullopt};
        }
        if (timeoutMs != 0 &&
            getTickCount64() - start >= timeoutMs) {
            shell_.Stop();
            return {"timed_out", std::nullopt};
        }

        if (takeInput) {
            if (auto input = takeInput()) {
                if (!shell_.WriteLine(*input)) {
                    const DWORD error = shell_.LastErrorValue();
                    shell_.Stop();
                    return {"input_failed", std::nullopt, error};
                }
            }
        }

        if (!eof) {
            const ShellReadResult readResult =
                shell_.Read(raw, kReadBufferSize);
            if (readResult == ShellReadResult::Closed) {
                eof = true;
            } else if (readResult == ShellReadResult::Error) {
                const DWORD error = shell_.LastErrorValue();
                shell_.Stop();
                return {"read_failed", std::nullopt, error};
            }
        }

        if (!markerSent && !eof) {
            const auto prompt = FindShellToken(raw, promptToken);
            if (prompt) {
                if (!decoder.Append(
                        std::string_view(raw).substr(0, *prompt),
                        onOutput) ||
                    !decoder.Complete(onOutput)) {
                    shell_.Stop();
                    return {
                        "invalid_output",
                        std::nullopt,
                        ERROR_NO_UNICODE_TRANSLATION};
                }
                raw.erase(0, *prompt + promptToken.size());
                if (!shell_.WriteLine(BuildShellMarkerCommand(marker))) {
                    const DWORD error = shell_.LastErrorValue();
                    shell_.Stop();
                    return {"input_failed", std::nullopt, error};
                }
                markerSent = true;
            } else {
                const std::size_t safeLength =
                    raw.size() -
                    PendingShellTokenPrefixLength(raw, promptToken);
                if (safeLength != 0) {
                    if (!decoder.Append(
                            std::string_view(raw).substr(0, safeLength),
                            onOutput)) {
                        shell_.Stop();
                        return {
                            "invalid_output",
                            std::nullopt,
                            ERROR_NO_UNICODE_TRANSLATION};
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
                    shell_.Stop();
                    return {
                        "invalid_output",
                        std::nullopt,
                        ERROR_NO_UNICODE_TRANSLATION};
                }
                shell_.AppendPendingRead(raw.substr(completion->consumed));
                if (!shell_.WaitForReady()) {
                    shell_.Stop();
                    return {
                        "succeeded",
                        completion->exitCode};
                }
                return {"succeeded", completion->exitCode};
            }
        }

        if (!shell_.IsRunning()) {
            eof = true;
        }

        if (eof) {
            if (!raw.empty()) {
                if (!decoder.Append(raw, onOutput) ||
                    !decoder.Complete(onOutput)) {
                    shell_.Stop();
                    return {
                        "invalid_output",
                        std::nullopt,
                        ERROR_NO_UNICODE_TRANSLATION};
                }
            } else if (!decoder.Complete(onOutput)) {
                shell_.Stop();
                return {
                    "invalid_output",
                    std::nullopt,
                    ERROR_NO_UNICODE_TRANSLATION};
            }

            DWORD exitCode = 0;
            const bool gotExitCode = shell_.ExitCode(exitCode);
            const DWORD error = gotExitCode ? 0 : getLastError();
            shell_.Stop();
            return {
                "shell_exited",
                gotExitCode
                    ? std::optional<std::uint32_t>(exitCode)
                    : std::nullopt,
                error};
        }

        sleep(kPollIntervalMs);
    }
}
