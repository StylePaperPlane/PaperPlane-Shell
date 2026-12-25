#include "command_task.h"

#include <new>
#include <utility>

#include "api_resolver.h"

struct CommandTask::WorkerContext {
    CommandTask* task = nullptr;
    AsyncCommandInvocation invocation;
    std::stop_token stop;
};

CommandTask::CommandTask(AsyncCommandExecutor& executor)
    : executor_(executor) {}

CommandTask::~CommandTask() {
    if (worker_ != nullptr) {
        stopSource_.request_stop();
        JoinWorker();
    }
}

DWORD WINAPI CommandTask::WorkerThread(LPVOID parameter) {
    auto* context = static_cast<WorkerContext*>(parameter);
    if (context == nullptr || context->task == nullptr) {
        delete context;
        return ERROR_INVALID_PARAMETER;
    }

    CommandTask& task = *context->task;
    const AsyncCommandInvocation invocation = context->invocation;
    const std::stop_token stop = context->stop;
    delete context;

    auto completion = task.executor_.Run(
        invocation,
        stop,
        [&task](std::string_view output) {
            task.AppendOutput(output);
        },
        [&task] {
            return task.TakeInput();
        });
    const std::lock_guard lock(task.mutex_);
    task.completion_ = std::move(completion);
    return ERROR_SUCCESS;
}

void CommandTask::JoinWorker() {
    if (worker_ == nullptr) {
        return;
    }

    const auto waitForSingleObject =
        rpc::api::Resolve<decltype(&WaitForSingleObject)>(
            rpc::api::H_WaitForSingleObject);
    const auto closeHandle =
        rpc::api::Resolve<decltype(&CloseHandle)>(rpc::api::H_CloseHandle);
    if (waitForSingleObject != nullptr) {
        waitForSingleObject(worker_, INFINITE);
    }
    if (closeHandle != nullptr) {
        closeHandle(worker_);
    }
    worker_ = nullptr;
}

void CommandTask::Offer(const AsyncCommandOffer& offer) {
    bool startWorker = false;

    {
        const std::lock_guard lock(mutex_);
        if (!taskId_.empty()) {
            if (taskId_ != offer.id) {
                return;
            }
            if (offer.cancelRequested) {
                pendingInput_.clear();
                stopSource_.request_stop();
                return;
            }
        } else {
            taskId_ = offer.id;
            sequence_ = 0;
            pendingTruncation_ = false;
            truncated_ = false;
            pendingOutput_.clear();
            pendingInput_.clear();
            progress_ = {taskId_};
            stopSource_ = std::stop_source{};
            completion_.reset();
            if (offer.cancelRequested) {
                completion_ = AsyncCommandCompletion{"cancelled", std::nullopt};
            } else {
                startWorker = true;
            }
        }
        if (!completion_ && offer.input &&
            offer.input->id > progress_.receivedInput &&
            pendingInput_.size() < kAsyncCommandInputQueueLimit) {
            pendingInput_.push_back(*offer.input);
            progress_.receivedInput = offer.input->id;
        }
    }

    if (!startWorker) {
        return;
    }

    const auto createThread =
        rpc::api::Resolve<decltype(&CreateThread)>(rpc::api::H_CreateThread);
    auto* context = new (std::nothrow) WorkerContext{
        this,
        {offer.id, offer.command, offer.timeoutSeconds,
            [this](std::uint32_t applied, std::uint32_t idlePrompt) {
                const std::lock_guard lock(mutex_);
                progress_.appliedInput = applied;
                progress_.idlePrompt = idlePrompt;
            }, offer.codePage},
        stopSource_.get_token()};
    if (createThread == nullptr || context == nullptr) {
        delete context;
        const std::lock_guard lock(mutex_);
        completion_ = AsyncCommandCompletion{"worker_failed", std::nullopt};
        return;
    }

    worker_ = createThread(
        nullptr,
        0,
        WorkerThread,
        context,
        0,
        nullptr);
    if (worker_ == nullptr) {
        delete context;
        const std::lock_guard lock(mutex_);
        completion_ = AsyncCommandCompletion{"worker_failed", std::nullopt};
    }
}

AsyncShellDirectory CommandTask::ShellDirectory() const {
    auto directory = executor_.ShellDirectory();
    const std::lock_guard lock(mutex_);
    if (!taskId_.empty()) directory.commandProgress = progress_;
    return directory;
}

std::optional<AsyncCommandInput> CommandTask::TakeInput() {
    const std::lock_guard lock(mutex_);
    if (pendingInput_.empty()) {
        return std::nullopt;
    }
    auto input = std::move(pendingInput_.front());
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
        JoinWorker();
        const std::lock_guard lock(mutex_);
        taskId_.clear();
        pendingInput_.clear();
        progress_ = {};
    }
}

bool CommandTask::HasActiveTask() const {
    const std::lock_guard lock(mutex_);
    return !taskId_.empty();
}

void CommandTask::Reset() {
    if (worker_ != nullptr) {
        stopSource_.request_stop();
        JoinWorker();
    }

    const std::lock_guard lock(mutex_);
    taskId_.clear();
    sequence_ = 0;
    inflight_.reset();
    pendingOutput_.clear();
    pendingInput_.clear();
    progress_ = {};
    pendingTruncation_ = false;
    truncated_ = false;
    completion_.reset();
    stopSource_ = std::stop_source{};
}
