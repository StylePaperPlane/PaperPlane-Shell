#include "rpc_server_core.h"

#include <rpc.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>
#include <utility>

#include "api_resolver.h"
#include "client_directory.h"
#include "client_online_times.h"
#include "client_state.h"
#include "command_registry.h"
#include "message.h"
#include "rpc_request_router.h"
#include "rpc_service.h"
#include "server_state.h"
#include "transport_config.h"

namespace {

std::string CreateTaskId(bool& succeeded) {
    UUID uuid{};
    const RPC_STATUS status = UuidCreate(&uuid);
    RPC_CSTR text = nullptr;
    succeeded = (status == RPC_S_OK ||
            status == RPC_S_UUID_LOCAL_ONLY) &&
        UuidToStringA(&uuid, &text) == RPC_S_OK;
    if (!succeeded || text == nullptr) {
        return {};
    }
    std::string result(reinterpret_cast<const char*>(text));
    RpcStringFreeA(&text);
    return result;
}

}  // namespace

struct RpcServerCore::Impl {
    explicit Impl(RpcServerCoreOptions value)
        : options(std::move(value)) {}

    RpcServerCoreOptions options;
    ServerState state;
    ClientOnlineTimes onlineTimes;
    ServerEventSink* eventSink = nullptr;
    std::unique_ptr<RpcRequestRouter> router;
    std::jthread watchdog;
    std::atomic<bool> running{false};
    std::atomic<bool> startedOnce{false};
    std::atomic<DWORD> lastError{ERROR_SUCCESS};
    std::mutex lifecycleMutex;

    void Watchdog(std::stop_token stop) {
        ULONGLONG lastCheck = GetTickCount64();
        while (!stop.stop_requested()) {
            Sleep(200);
            const ULONGLONG now = GetTickCount64();
            if (now - lastCheck < 1000) {
                continue;
            }
            lastCheck = now;
            const auto removed = state.clients.RemoveTimedOut(
                now,
                rpcconfig::kClientTimeoutMs);
            for (const auto& client : removed) {
                eventSink->OnClientDisconnected(onlineTimes.Remove(SnapshotClient(*client)));
            }
        }
    }

    void StopListening() {
        if (!running.exchange(false)) {
            return;
        }

        SetRpcRequestRouter(nullptr);
        RpcMgmtStopServerListening(nullptr);
        RpcMgmtWaitServerListen();

        if (watchdog.joinable()) {
            watchdog.request_stop();
            watchdog.join();
        }
        RpcServerUnregisterIf(
            MessageRPC_v2_0_s_ifspec,
            nullptr,
            FALSE);
    }
};

RpcServerCore::RpcServerCore(
    RpcServerCoreOptions options)
    : impl_(std::make_unique<Impl>(std::move(options))) {}

RpcServerCore::~RpcServerCore() {
    Stop();
}

bool RpcServerCore::Start(ServerEventSink& eventSink) {
    const std::lock_guard lock(impl_->lifecycleMutex);
    if (impl_->running.load()) {
        return true;
    }
    if (impl_->startedOnce.exchange(true)) {
        impl_->lastError = ERROR_ALREADY_INITIALIZED;
        return false;
    }

    if (!rpc::api::Initialize()) {
        impl_->lastError = ERROR_PROC_NOT_FOUND;
        return false;
    }

    RPC_STATUS status = RpcServerUseProtseqEpA(
        reinterpret_cast<RPC_CSTR>(
            const_cast<char*>(rpcconfig::kProtocolA)),
        RPC_C_PROTSEQ_MAX_REQS_DEFAULT,
        reinterpret_cast<RPC_CSTR>(
            const_cast<char*>(impl_->options.endpoint.c_str())),
        nullptr);
    if (status != RPC_S_OK) {
        impl_->lastError = status;
        return false;
    }

    status = RpcServerRegisterIfEx(
        MessageRPC_v2_0_s_ifspec,
        nullptr,
        nullptr,
        RPC_IF_AUTOLISTEN | RPC_IF_ALLOW_CALLBACKS_WITH_NO_AUTH,
        RPC_C_LISTEN_MAX_CALLS_DEFAULT,
        RpcSecurityCallback);
    if (status != RPC_S_OK) {
        impl_->lastError = status;
        return false;
    }

    impl_->eventSink = &eventSink;
    impl_->router =
        std::make_unique<RpcRequestRouter>(impl_->state, eventSink, impl_->onlineTimes);
    SetRpcRequestRouter(impl_->router.get());
    status = RpcServerListen(
        1,
        RPC_C_LISTEN_MAX_CALLS_DEFAULT,
        TRUE);
    if (status != RPC_S_OK) {
        SetRpcRequestRouter(nullptr);
        impl_->router.reset();
        impl_->eventSink = nullptr;
        RpcServerUnregisterIf(
            MessageRPC_v2_0_s_ifspec,
            nullptr,
            FALSE);
        impl_->lastError = status;
        return false;
    }

    impl_->lastError = ERROR_SUCCESS;
    impl_->running = true;
    impl_->watchdog = std::jthread(
        [impl = impl_.get()](std::stop_token stop) {
            impl->Watchdog(stop);
        });
    return true;
}

void RpcServerCore::Stop() {
    const std::lock_guard lock(impl_->lifecycleMutex);
    impl_->StopListening();
    impl_->eventSink = nullptr;
    impl_->router.reset();
}

bool RpcServerCore::IsRunning() const {
    return impl_->running.load();
}

DWORD RpcServerCore::LastError() const {
    return impl_->lastError.load();
}

std::vector<ServerClientSnapshot> RpcServerCore::Clients() const {
    const auto clients = impl_->state.clients.Snapshot();
    std::vector<ServerClientSnapshot> result;
    result.reserve(clients.size());
    for (const auto& client : clients) {
        result.push_back(impl_->onlineTimes.WithTime(SnapshotClient(*client)));
    }
    return result;
}

std::optional<ServerTaskSnapshot> RpcServerCore::TaskStatus(
    std::string_view clientId) const {
    const auto status =
        impl_->state.commands.Status(std::string(clientId));
    if (!status) {
        return std::nullopt;
    }
    return ServerTaskSnapshot{
        status->id,
        status->command,
        status->phase,
        status->outcome};
}

SubmitCommandResult RpcServerCore::SubmitCommand(
    std::string_view clientId,
    std::string_view command,
    ShellCommandOptions options) {
    if (clientId.empty() || command.empty() ||
        command.size() > kAsyncCommandMaxLength) {
        return {ServerControlStatus::InvalidRequest};
    }

    const std::string clientKey(clientId);
    const auto client = impl_->state.clients.Find(clientKey);
    if (!client) {
        return {ServerControlStatus::ClientNotFound};
    }
    if (!client->isAuthenticated.load()) {
        return {ServerControlStatus::ClientOffline};
    }
    if (!client->asyncCommandsReady.load()) {
        return {ServerControlStatus::ClientUnsupported};
    }

    bool created = false;
    const std::string taskId = CreateTaskId(created);
    if (!created) {
        return {ServerControlStatus::InternalError};
    }
    AsyncCommandOffer offer{taskId, std::string(command), options.timeoutSeconds};
    offer.codePage = options.codePage;
    if (!impl_->state.commands.Submit(clientKey, std::move(offer))) {
        return {ServerControlStatus::Busy};
    }
    return {ServerControlStatus::Success, taskId};
}

bool RpcServerCore::ResizeTerminal(std::string_view clientId, TerminalSize size) {
    const std::string key(clientId);
    const auto client = impl_->state.clients.Find(key);
    if (!client || !client->isAuthenticated.load() ||
        !client->asyncCommandsReady.load()) {
        return false;
    }
    impl_->state.commands.ResizeTerminal(key, size);
    return true;
}

bool RpcServerCore::CancelCommand(std::string_view clientId) {
    return impl_->state.commands.Cancel(std::string(clientId));
}

bool RpcServerCore::SendInput(
    std::string_view clientId,
    std::string_view taskId,
    std::string text) {
    return impl_->state.commands.SendInput(
        std::string(clientId),
        taskId,
        std::move(text));
}
