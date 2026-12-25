#include "shell_session_manager.h"

#include <algorithm>
#include <utility>

#include "shell_protocol.h"

ShellSessionManager::ShellSessionManager(std::string rootPromptToken) {
    frames_.push_back({ShellKind::Cmd, std::move(rootPromptToken), Phase::Ready});
}

ShellSessionInput ShellSessionManager::Submit(std::string_view input) {
    auto& current = frames_.back();
    if (current.phase != Phase::Ready) {
        // Foreground programs own their stdin. Never parse their input as a
        // shell launch or an exit, and never change the stack speculatively.
        return {ShellInputKind::Line, std::string(input)};
    }

    const std::string childToken = frames_.front().prompt.substr(
        0, frames_.front().prompt.size() - 1) +
        "_CHILD_" + std::to_string(++nextFrame_) + "__>";
    auto launch = PrepareShellLaunch(input, current.kind, childToken);
    std::string line = launch ? std::move(launch->command) : std::string(input);
    if (current.kind == ShellKind::Cmd) {
        line = BuildShellCommandLine(line, current.prompt, frames_.size() > 1);
    }
    if (launch) {
        current.phase = Phase::Running;
        frames_.push_back({launch->kind, childToken, Phase::Starting});
    } else {
        current.phase = Phase::Running;
    }
    return {ShellInputKind::Line, std::move(line)};
}

std::uint32_t ShellSessionManager::IdlePrompt() const {
    return frames_.size() > 1 && frames_.back().phase == Phase::Ready
        ? promptSequence_ : 0;
}

ShellSessionInput ShellSessionManager::ApplyInput(const AsyncCommandInput& input) {
    auto& current = frames_.back();
    if (input.text != kAsyncCommandInterruptInput) {
        if (current.phase == Phase::Ready &&
            input.text.find_first_not_of(" \t") == std::string::npos) {
            return {ShellInputKind::Line, input.text};
        }
        return Submit(input.text);
    }
    if (input.idlePrompt != 0) {
        if (IdlePrompt() == input.idlePrompt) {
            current.phase = Phase::Leaving;
            return {ShellInputKind::Line, "exit"};
        }
        return {};
    }
    if (current.phase == Phase::Running || current.phase == Phase::Starting) {
        current.phase = Phase::Interrupting;
        return {ShellInputKind::Interrupt, {}};
    }
    // Debounce until the prompt acknowledges an interrupt or exit. A
    // second keypress must not escape into the parent during that transition.
    return {};
}

ShellSessionOutput ShellSessionManager::Consume(std::string& pendingOutput) {
    ShellSessionOutput result;
    while (!pendingOutput.empty()) {
        std::size_t position = std::string::npos;
        std::size_t frameIndex = 0;
        for (std::size_t index = 0; index < frames_.size(); ++index) {
            const auto found = pendingOutput.find(frames_[index].prompt);
            if (found < position) {
                position = found;
                frameIndex = index;
            }
        }
        if (position == std::string::npos) {
            std::size_t prefix = 0;
            for (const auto& frame : frames_) {
                prefix = (std::max)(prefix, PendingShellTokenPrefixLength(
                    pendingOutput, frame.prompt));
            }
            const auto length = pendingOutput.size() - prefix;
            result.text.append(pendingOutput, 0, length);
            pendingOutput.erase(0, length);
            break;
        }

        result.text.append(pendingOutput, 0, position);
        pendingOutput.erase(0, position + frames_[frameIndex].prompt.size());
        frames_.resize(frameIndex + 1);
        frames_.back().phase = Phase::Ready;
        ++promptSequence_;
        result.readyDepth = frameIndex;
        if (frameIndex == 0) {
            break;
        }
    }
    return result;
}
