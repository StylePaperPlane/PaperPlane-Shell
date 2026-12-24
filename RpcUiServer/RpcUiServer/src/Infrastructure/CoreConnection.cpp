#include "Infrastructure/CoreConnection.h"
#include "Infrastructure/CoreProcess.h"
#include "Infrastructure/CoreTaskState.h"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>

#include "pipe_client.h"
#include "pipe_config.h"

namespace rpc::ui {
namespace {

std::string SubmitError(ServerControlStatus status) {
    switch (status) {
    case ServerControlStatus::ClientNotFound:
    case ServerControlStatus::ClientOffline: return "主机已离线。";
    case ServerControlStatus::ClientUnsupported: return "主机的命令通道尚未就绪。";
    case ServerControlStatus::Busy: return "主机已有活动任务，请查看当前任务。";
    case ServerControlStatus::InvalidRequest: return "命令或超时参数无效。";
    default: return "Core 未能提交命令。";
    }
}

}

struct CoreConnection::Impl final : ServerEventSink {
    std::mutex mutex;
    std::condition_variable_any wake;
    std::deque<CoreRequest> requests;
    std::vector<CoreUpdate> updates;
    std::size_t pendingOutput = 0;
    std::unique_ptr<server_ipc::PipeClient> pipe;
    CoreProcess core;
    std::jthread worker;

    Impl() : worker([this](std::stop_token stop) { Run(stop); }) {}

    void Publish(CoreUpdate update) {
        const std::lock_guard lock(mutex);
        updates.push_back(std::move(update));
    }

    void OnClientConnected(const ServerClientSnapshot& value) override {
        Publish(ClientUpdate{value, false});
    }
    void OnClientDisconnected(const ServerClientSnapshot& value) override {
        Publish(ClientUpdate{value, true});
    }
    void OnClientStateChanged(const ServerClientSnapshot& value) override {
        Publish(ClientUpdate{value, false});
    }
    void OnCommandEvent(int sessionIndex, const AsyncCommandEvent& value) override {
        const std::lock_guard lock(mutex);
        CommandUpdate update{sessionIndex, value.taskId, value.kind, value.output, {}, value.truncated};
        if (value.completion) update.completion = ParseCoreTaskOutcome(value.completion->outcome);
        constexpr std::size_t outputLimit = 2 * 1024 * 1024;
        if (update.output.size() > outputLimit - pendingOutput) {
            update.output.clear();
            update.truncated = true;
        }
        pendingOutput += update.output.size();
        updates.push_back(std::move(update));
    }

    void Disconnect() {
        if (!pipe) return;
        pipe.reset();
        Publish(ConnectionStatus{false});
    }

    void Run(std::stop_token stop) {
        while (!stop.stop_requested()) {
            std::optional<CoreRequest> request;
            {
                std::unique_lock lock(mutex);
                wake.wait_for(lock, stop, std::chrono::milliseconds(200),
                    [this] { return !requests.empty(); });
                if (stop.stop_requested()) break;
                if (!requests.empty()) {
                    request = std::move(requests.front());
                    requests.pop_front();
                }
            }
            if (pipe && !pipe->IsConnected()) Disconnect();
            if (request) Dispatch(*request, stop);
        }
        Disconnect();
    }

    void Dispatch(const CoreRequest& request, std::stop_token stop) {
        CoreReply reply{request.action, request.client, request.tab, true, {}, {}};
        bool launched = false;
        try {
            if (request.action == CoreAction::Connect) {
                Disconnect();
                const auto pipeName = server_ipc::kDefaultPipeName;
                launched = core.EnsureRunning(pipeName, request.corePort, stop);
                pipe = std::make_unique<server_ipc::PipeClient>();
                pipe->Connect(pipeName, *this);
                const auto clients = pipe->Clients();
                Publish(ConnectionStatus{true, core.IsOwnedAndRunning()});
                Publish(ClientList{clients});
            } else if (request.action == CoreAction::Disconnect) {
                Disconnect();
            } else if (request.action == CoreAction::StopCore) {
                pipe.reset();
                core.Stop();
            } else if (!pipe) {
                reply.error = "Core 连接已断开。";
            } else {
                Apply(request, reply);
            }
        } catch (const CoreProcessError& error) {
            reply.error = error.what();
        } catch (const std::exception& error) {
            reply.error = request.action == CoreAction::Connect
                ? "Core 已启动，但无法建立本地连接。" : error.what();
            if (request.action == CoreAction::Connect) {
                pipe.reset();
                if (launched) {
                    try { core.Stop(); }
                    catch (const CoreProcessError& stopError) { reply.error = stopError.what(); }
                }
            } else if (pipe && !pipe->IsConnected()) Disconnect();
        }
        reply.ok = reply.error.empty();
        Publish(std::move(reply));
    }

    std::optional<ShellTask> ReadTask(std::string_view client) {
        auto task = pipe->TaskStatus(client);
        if (!task) return std::nullopt;
        return ShellTask{std::move(task->taskId), ParseCoreTaskPhase(task->phase), ParseCoreTaskOutcome(task->outcome)};
    }

    void Apply(const CoreRequest& request, CoreReply& reply) {
        switch (request.action) {
        case CoreAction::Resize:
            if (!pipe->ResizeTerminal(request.client, request.terminal))
                reply.error = "终端尺寸更新失败。";
            break;
        case CoreAction::List:
            Publish(ClientList{pipe->Clients()});
            break;
        case CoreAction::Inspect:
            reply.task = ReadTask(request.client);
            break;
        case CoreAction::Submit: {
            const auto result = pipe->SubmitCommand(request.client, request.text, request.timeout);
            if (result.status == ServerControlStatus::Success) {
                reply.task = ShellTask{result.taskId, ShellTaskPhase::Queued};
            } else {
                reply.error = SubmitError(result.status);
                reply.task = ReadTask(request.client);
            }
            break;
        }
        case CoreAction::Input:
            if (!pipe->SendInput(request.client, request.job, request.text)) {
                reply.error = "输入没有排队。任务可能已结束，或输入队列已满。";
                reply.task = ReadTask(request.client);
            }
            break;
        case CoreAction::Cancel: {
            auto active = ReadTask(request.client);
            if (!active || active->taskId != request.job || active->phase == ShellTaskPhase::Completed ||
                !pipe->CancelCommand(request.client)) {
                reply.error = "该任务已经结束或无法取消。";
                reply.task = std::move(active);
            } else {
                active->phase = ShellTaskPhase::CancelRequested;
                reply.task = std::move(active);
            }
            break;
        }
        default:
            throw std::logic_error("Invalid Core request");
        }
    }
};

CoreConnection::CoreConnection() : impl_(std::make_unique<Impl>()) {}
CoreConnection::~CoreConnection() = default;

void CoreConnection::Post(CoreRequest request) {
    {
        const std::lock_guard lock(impl_->mutex);
        auto& queue = impl_->requests;
        if (request.action == CoreAction::Resize && !queue.empty() &&
            queue.back().action == CoreAction::Resize &&
            queue.back().tab == request.tab) {
            queue.back().terminal = request.terminal;
        } else {
            queue.push_back(std::move(request));
        }
    }
    impl_->wake.notify_one();
}

std::vector<CoreUpdate> CoreConnection::Drain() {
    const std::lock_guard lock(impl_->mutex);
    impl_->pendingOutput = 0;
    return std::exchange(impl_->updates, {});
}

}
