#pragma once

#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>

#include <Windows.h>

#include "async_command_executor.h"
#include "async_command_types.h"

class CommandTask {
public:
    explicit CommandTask(AsyncCommandExecutor& executor);
    ~CommandTask();

    CommandTask(const CommandTask&) = delete;
    CommandTask& operator=(const CommandTask&) = delete;

    void Offer(const AsyncCommandOffer& offer);
    std::optional<AsyncCommandEvent> PendingEvent();
    AsyncShellDirectory ShellDirectory() const;
    void Acknowledge(const AsyncCommandAcknowledgment& acknowledgment);
    bool HasActiveTask() const;
    void Reset();

private:
    struct WorkerContext;
    static DWORD WINAPI WorkerThread(LPVOID parameter);
    void AppendOutput(std::string_view output);
    std::optional<AsyncCommandInput> TakeInput();
    void JoinWorker();

    AsyncCommandExecutor& executor_;
    std::string taskId_;
    std::uint32_t sequence_ = 0;
    std::optional<AsyncCommandEvent> inflight_;
    mutable std::mutex mutex_;
    std::string pendingOutput_;
    std::deque<AsyncCommandInput> pendingInput_;
    AsyncCommandProgress progress_;
    bool pendingTruncation_ = false;
    bool truncated_ = false;
    std::optional<AsyncCommandCompletion> completion_;
    std::stop_source stopSource_;
    HANDLE worker_ = nullptr;
};
