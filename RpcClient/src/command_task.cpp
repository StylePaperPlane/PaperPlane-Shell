#include "command_task.h"

#include <system_error>
#include <utility>

CommandTask::CommandTask(AsyncCommandExecutor& executor)
    : executor_(executor) {}

CommandTask::~CommandTask() {
    if (worker_.joinable()) {
        worker_.request_stop();
        worker_.join();
    }
}

void CommandTask::Offer(const AsyncCommandOffer& offer) {
    bool startWorker = false;
    bool stopWorker = false;

    {
        const std::lock_guard lock(mutex_);
        if (!taskId_.empty()) {
            if (taskId_ != offer.id) {
                return;
            }
            if (offer.cancelRequested) {
                stopWorker = true;
            } else if (offer.input && offer.input->id > lastInputId_) {
                lastInputId_ = offer.input->id;
                pendingInput_.push_back(offer.input->text);
            }
        } else {
            taskId_ = offer.id;
            sequence_ = 0;
            pendingTruncation_ = false;
            truncated_ = false;
            pendingOutput_.clear();
            pendingInput_.clear();
            lastInputId_ = 0;
            completion_.reset();
            if (offer.cancelRequested) {
                completion_ = AsyncCommandCompletion{"cancelled", std::nullopt};
            } else {
                startWorker = true;
            }
        }
    }

    if (stopWorker) {
        worker_.request_stop();
    }
    if (!startWorker) {
        return;
    }

    try {
        worker_ = std::jthread(
            [this,
                taskId = offer.id,
                command = offer.command,
                timeout = offer.timeoutSeconds](std::stop_token stop) {
                auto completion = executor_.Run(
                    {taskId, command, timeout},
                    stop,
                    [this](std::string_view output) {
                        AppendOutput(output);
                    },
                    [this] {
                        return TakeInput();
                    });
                const std::lock_guard lock(mutex_);
                completion_ = std::move(completion);
            });
    } catch (const std::system_error&) {
        const std::lock_guard lock(mutex_);
        completion_ = AsyncCommandCompletion{"worker_failed", std::nullopt};
    }
}

AsyncShellDirectory CommandTask::ShellDirectory() const {
    return executor_.ShellDirectory();
}

std::optional<std::string> CommandTask::TakeInput() {
    const std::lock_guard lock(mutex_);
    if (pendingInput_.empty()) {
        return std::nullopt;
    }
    std::string input = std::move(pendingInput_.front());
    pendingInput_.pop_front();
    return input;
}

void CommandTask::AppendOutput(std::string_view output) {
    const std::lock_guard lock(mutex_);
    const auto unacknowledged =
        pendingOutput_.size() + (inflight_ ? inflight_->output.size() : 0);
    if (unacknowledged >= kAsyncCommandOutputBufferLimit ||
        output.size() > kAsyncCommandOutputBufferLimit - unacknowledged) {
        pendingTruncation_ = true;
        truncated_ = true;
        return;
    }
    pendingOutput_.append(output);
}

std::optional<AsyncCommandEvent> CommandTask::PendingEvent() {
    const std::lock_guard lock(mutex_);
    if (inflight_) {
        return inflight_;
    }
    if (taskId_.empty()) {
        return std::nullopt;
    }

    if (sequence_ == 0) {
        inflight_ = AsyncCommandEvent{
            taskId_,
            ++sequence_,
            AsyncCommandEventKind::Accepted};
    } else if (!pendingOutput_.empty() || pendingTruncation_) {
        inflight_ = AsyncCommandEvent{
            taskId_,
            ++sequence_,
            AsyncCommandEventKind::Output,
            {},
            std::nullopt,
            std::exchange(pendingTruncation_, false)};
        inflight_->output.swap(pendingOutput_);
    } else if (completion_) {
        inflight_ = AsyncCommandEvent{
            taskId_,
            ++sequence_,
            AsyncCommandEventKind::Completed,
            {},
            completion_,
            truncated_};
    }
    return inflight_;
}

void CommandTask::Acknowledge(
    const AsyncCommandAcknowledgment& acknowledgment) {
    bool completed = false;
    {
        const std::lock_guard lock(mutex_);
        if (!inflight_ ||
            inflight_->taskId != acknowledgment.taskId ||
            inflight_->sequence != acknowledgment.sequence) {
            return;
        }
        completed = inflight_->completion.has_value();
        inflight_.reset();
    }

    if (completed) {
        if (worker_.joinable()) {
            worker_.join();
        }
        const std::lock_guard lock(mutex_);
        taskId_.clear();
        pendingInput_.clear();
    }
}

bool CommandTask::HasActiveTask() const {
    const std::lock_guard lock(mutex_);
    return !taskId_.empty();
}
