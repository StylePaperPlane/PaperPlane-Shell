#include "pch.h"
#include "internal/shell_command_runner.h"

#include <cstdint>
#include <string>
#include <string_view>

#include "api_resolver.h"
#include "internal/shell_process_session.h"
#include "shell_protocol.h"
#include "shell_stream_decoder.h"
#include "shell_session_manager.h"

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
    ShellSessionManager sessions(promptToken);
    const auto initialInput = sessions.Submit(invocation.command);
    const std::string marker = BuildShellMarker(invocation.taskId);
    if (!shell_.WriteLine(initialInput.text)) {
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
    std::uint32_t appliedInput = 0;
    const auto report = [&] {
        if (invocation.reportProgress) {
            invocation.reportProgress(appliedInput, sessions.IdlePrompt());
        }
    };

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
            const auto output = sessions.Consume(raw);
            if (output.readyDepth) report();
            if (!decoder.Append(output.text, onOutput)) {
                shell_.Stop();
                return {"invalid_output", std::nullopt,
                    ERROR_NO_UNICODE_TRANSLATION};
            }
            if (output.readyDepth == 0) {
                if (!decoder.Complete(onOutput)) {
                    shell_.Stop();
                    return {
                        "invalid_output",
                        std::nullopt,
                        ERROR_NO_UNICODE_TRANSLATION};
                }
                if (!shell_.WriteLine(BuildShellMarkerCommand(marker))) {
                    const DWORD error = shell_.LastErrorValue();
                    shell_.Stop();
                    return {"input_failed", std::nullopt, error};
                }
                markerSent = true;
            }
        }

        // Observe the prompt before interpreting the next input. The completion
        // handshake owns stdin once the root prompt has returned.
        if (!markerSent && !eof && takeInput) {
            if (auto input = takeInput()) {
                const auto action = sessions.ApplyInput(*input);
                bool sent = true;
                if (action.kind == ShellInputKind::Interrupt) {
                    sent = shell_.Interrupt();
                } else if (action.kind == ShellInputKind::Line) {
                    sent = shell_.WriteLine(action.text);
                }
                if (!sent) {
                    const DWORD error = shell_.LastErrorValue();
                    shell_.Stop();
                    return {"input_failed", std::nullopt, error};
                }
                appliedInput = input->id;
                report();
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
