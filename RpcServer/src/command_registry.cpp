#include "command_registry.h"

#include <utility>

bool CommandRegistry::Submit(
    const std::string& clientId,
    AsyncCommandOffer offer) {
    if (clientId.empty() ||
        offer.id.empty() ||
        offer.command.empty() ||
        offer.id.size() > 64 ||
        offer.command.size() > kAsyncCommandMaxLength) {
        return false;
    }

    const std::lock_guard lock(mutex_);
    auto& tasks = clients_[clientId];
    if (tasks.active) {
        return false;
    }
    offer.cancelRequested = false;
    offer.input.reset();
    tasks.active = std::move(offer);
    tasks.sequence = 0;
    tasks.inputSequence = 0;
    return true;
}

bool CommandRegistry::Cancel(const std::string& clientId) {
    const std::lock_guard lock(mutex_);
    const auto found = clients_.find(clientId);
    if (found == clients_.end() || !found->second.active) {
        return false;
    }
    found->second.active->cancelRequested = true;
    return true;
}

bool CommandRegistry::SendInput(
    const std::string& clientId,
    std::string_view taskId,
    std::string text) {
    if (text.size() > kAsyncCommandInputMaxLength) {
        return false;
    }

    const std::lock_guard lock(mutex_);
    const auto found = clients_.find(clientId);
    if (found == clients_.end()) {
        return false;
    }
    auto& tasks = found->second;
    if (!tasks.active ||
        tasks.active->id != taskId ||
        tasks.active->cancelRequested ||
        tasks.inputSequence == UINT32_MAX) {
        return false;
    }

    tasks.active->input = AsyncCommandInput{
        ++tasks.inputSequence,
        std::move(text)};
    return true;
}

std::optional<AsyncCommandStatus> CommandRegistry::Status(
    const std::string& clientId) const {
    const std::lock_guard lock(mutex_);
    const auto found = clients_.find(clientId);
    if (found == clients_.end()) {
        return std::nullopt;
    }

    const auto& tasks = found->second;
    if (!tasks.active) {
        return tasks.lastCompleted;
    }

    const auto& active = *tasks.active;
    std::string phase = tasks.sequence == 0 ? "queued" : "running";
    if (active.cancelRequested) {
        phase = "cancel_requested";
    } else if (active.input) {
        phase = "input_queued";
    }
    return AsyncCommandStatus{
        active.id,
        active.command,
        std::move(phase),
        {}};
}

CommandPoll CommandRegistry::Poll(
    const std::string& clientId,
    const std::optional<AsyncCommandEvent>& event) {
    const std::lock_guard lock(mutex_);
    const auto found = clients_.find(clientId);
    if (found == clients_.end()) {
        return {
            std::nullopt,
            event
                ? CommandReportDisposition::Unknown
                : CommandReportDisposition::None};
    }

    auto& tasks = found->second;
    const auto disposition =
        event ? tasks.Apply(*event) : CommandReportDisposition::None;
    return {tasks.active, disposition};
}

CommandReportDisposition CommandRegistry::ClientTasks::Apply(
    const AsyncCommandEvent& event) {
    if (!active || active->id != event.taskId) {
        return CommandReportDisposition::Unknown;
    }
    if (event.sequence != 0 && event.sequence <= sequence) {
        return CommandReportDisposition::Duplicate;
    }
    if (event.sequence != sequence + 1 ||
        (sequence == 0) !=
            (event.kind == AsyncCommandEventKind::Accepted) ||
        event.output.size() > kAsyncCommandOutputBufferLimit ||
        (event.kind == AsyncCommandEventKind::Completed) !=
            event.completion.has_value()) {
        return CommandReportDisposition::Invalid;
    }

    ++sequence;
    if (event.completion) {
        lastCompleted = AsyncCommandStatus{
            active->id,
            active->command,
            "completed",
            event.completion->outcome};
        active.reset();
    }
    return CommandReportDisposition::Applied;
}
