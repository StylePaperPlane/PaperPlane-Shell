#pragma once

#include <string>

namespace rpc::ui {

enum class ShellTaskPhase { Unknown, Queued, Running, InputQueued, CancelRequested, Completed };
enum class ShellTaskOutcome { Other, ShellExited, Cancelled, TimedOut };
enum class ShellStatus { Destroying, Offline, NotReady, Checking, Submitting, Ready, Queued, Cancelling, Running };

struct ShellTask {
    std::string taskId;
    ShellTaskPhase phase = ShellTaskPhase::Unknown;
    ShellTaskOutcome outcome = ShellTaskOutcome::Other;
};

}
