#pragma once

#include <string_view>

#include "Application/ShellTask.h"

namespace rpc::ui {

constexpr ShellTaskPhase ParseCoreTaskPhase(std::string_view phase) {
    if (phase == "queued") return ShellTaskPhase::Queued;
    if (phase == "running") return ShellTaskPhase::Running;
    if (phase == "input_queued") return ShellTaskPhase::InputQueued;
    if (phase == "cancel_requested") return ShellTaskPhase::CancelRequested;
    if (phase == "completed") return ShellTaskPhase::Completed;
    return ShellTaskPhase::Unknown;
}

constexpr ShellTaskOutcome ParseCoreTaskOutcome(std::string_view outcome) {
    if (outcome == "shell_exited") return ShellTaskOutcome::ShellExited;
    if (outcome == "cancelled") return ShellTaskOutcome::Cancelled;
    if (outcome == "timed_out") return ShellTaskOutcome::TimedOut;
    return ShellTaskOutcome::Other;
}

}
