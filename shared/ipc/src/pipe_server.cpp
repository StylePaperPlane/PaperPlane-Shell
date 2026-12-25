#include "pipe_server.h"

#include "internal/pipe_transport.h"
#include <sddl.h>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

#include "internal/pipe_protocol.h"

#pragma comment(lib, "Advapi32.lib")

namespace server_ipc {
namespace {
constexpr DWORD kInstances = 16;
constexpr std::size_t kQueueLimit = 4 * wire::kMaxFrame;

class LocalSecurity {
public:
    LocalSecurity() {
        HANDLE tokenValue = nullptr;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tokenValue)) 
            return;
        Handle token(tokenValue);
        DWORD size = 0;
        GetTokenInformation(token, TokenUser, nullptr, 0, &size);

        std::vector<unsigned char> buffer(size);
        if (!GetTokenInformation(token, TokenUser, buffer.data(), size, &size))
            return;
        LPWSTR sid = nullptr;
        if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid, &sid))
            return;
        const std::wstring sddl = L"D:P(A;;GA;;;SY)(A;;GA;;;" + std::wstring(sid) + L")";
        LocalFree(sid);
        ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &descriptor_, nullptr);
        attributes.lpSecurityDescriptor = descriptor_;
    }
    ~LocalSecurity() { 
        if (descriptor_) 
            LocalFree(descriptor_); 
    }
    explicit operator bool() const {
        return descriptor_ != nullptr; 
    }
    SECURITY_ATTRIBUTES attributes{
        sizeof(SECURITY_ATTRIBUTES), nullptr, FALSE
    };
private:
    PSECURITY_DESCRIPTOR descriptor_ = nullptr;
};
} // namespace

struct PipeServer::Impl {
    explicit Impl(ServerControl& value) : control(value) {}
    struct Slot {
        explicit Slot(HANDLE value) : pipe(value) {}
        Handle pipe;
        Handle disconnected{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
        std::mutex mutex;
        std::condition_variable changed;
        std::deque<std::string> queue;
        std::size_t queuedBytes = 0;
        bool subscribed = false;
        std::thread worker;

        void Enqueue(std::string bytes, bool event = false) {
            const std::lock_guard lock(mutex);
            if ((event && !subscribed) ||
                WaitForSingleObject(disconnected, 0) == WAIT_OBJECT_0) 
                return;
            if (bytes.size() > wire::kMaxFrame || queuedBytes + bytes.size() > kQueueLimit) {
                subscribed = false;
                SetEvent(disconnected);
            } else {
                queuedBytes += bytes.size();
                queue.push_back(std::move(bytes));
            }
            changed.notify_one();
        }
    };
    ServerControl& control;
    Handle stop{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    std::vector<std::unique_ptr<Slot>> slots;
    DWORD lastError = ERROR_SUCCESS;
    bool started = false;

    std::string Dispatch(Slot& slot, std::string_view bytes) {
        wire::Reader in(bytes);
        if (in.U32() != wire::kVersion) throw std::runtime_error("Unsupported IPC version");
        const auto kind = static_cast<wire::Kind>(in.U32());
        const auto id = in.U32();
        if (!id) 
            throw std::runtime_error("Missing IPC request ID");
        auto out = wire::Message(kind, id, true);
        if (kind == wire::Kind::Hello) {
            in.End();
            const std::lock_guard lock(slot.mutex);
            slot.subscribed = true;
            return out.bytes;
        }
        {
            const std::lock_guard lock(slot.mutex);
            if (!slot.subscribed)
                throw std::runtime_error("IPC handshake required");
        }
        switch (kind) {
        case wire::Kind::Clients: {
            in.End();
            const auto clients = control.Clients();
            out.U32(static_cast<std::uint32_t>(clients.size()));
            for (const auto& client : clients) 
                wire::Encode(out, client);
            break;
        }
        case wire::Kind::TaskStatus: {
            const auto client = in.String(); 
            in.End();
            const auto task = control.TaskStatus(client);
            out.Bool(task.has_value());
            if (task)
                wire::Encode(out, *task);
            break;
        }
        case wire::Kind::Submit: {
            const auto client = in.String();
            const auto command = in.String();
            ShellCommandOptions options;
            if (in.Bool()) options.timeoutSeconds = in.U32();
            if (in.Bool()) options.codePage = ShellCodePage::Gbk;
            in.End();
            const auto result = control.SubmitCommand(client, command, options);
            out.U32(static_cast<std::uint32_t>(result.status));
            out.String(result.taskId);
            break;
        }
        case wire::Kind::ResizeTerminal: {
            const auto client = in.String();
            const auto size = TerminalSize::Decode(in.U32());
            in.End();
            out.Bool(size && control.ResizeTerminal(client, *size));
            break;
        }
        case wire::Kind::Cancel: {
            const auto client = in.String(); 
            in.End();
            out.Bool(control.CancelCommand(client));
            break;
        }
        case wire::Kind::Input: {
            const auto client = in.String();
            const auto task = in.String();
            auto text = in.String();
            in.End();
            out.Bool(control.SendInput(client, task, std::move(text)));
            break;
        }
        default: throw std::runtime_error("Unknown IPC request");
        }
        return out.bytes;
    }

    void Serve(Slot& slot) {
        while (WaitForSingleObject(stop, 0) != WAIT_OBJECT_0) {
            ResetEvent(slot.disconnected);
            if (!ConnectPipe(slot.pipe, stop)) break;
            std::thread writer([&] {
                while (true) {
                    std::string bytes;
                    {
                        std::unique_lock lock(slot.mutex);
                        slot.changed.wait(lock, [&] {
                            return !slot.queue.empty() ||
                                WaitForSingleObject(stop, 0) == WAIT_OBJECT_0 ||
                                WaitForSingleObject(slot.disconnected, 0) == WAIT_OBJECT_0;
                        });
                        if (WaitForSingleObject(stop, 0) == WAIT_OBJECT_0 ||
                            WaitForSingleObject(slot.disconnected, 0) == WAIT_OBJECT_0) 
                            break;
                        bytes = std::move(slot.queue.front());
                        slot.queue.pop_front();
                        slot.queuedBytes -= bytes.size();
                    }
                    if (!WriteFrame(slot.pipe, stop, slot.disconnected, bytes)) {
                        SetEvent(slot.disconnected);
                        break;
                    }
                }
            });
            try {
                std::string request;
                while (ReadFrame(slot.pipe, stop, slot.disconnected, request))
                    slot.Enqueue(Dispatch(slot, request));
            } catch (const std::exception&) {
                // Bad/mismatched local clients are disconnected, without touching Core state.
            }
            {
                const std::lock_guard lock(slot.mutex);
                slot.subscribed = false;
                SetEvent(slot.disconnected);
            }
            slot.changed.notify_one();
            writer.join();
            DisconnectNamedPipe(slot.pipe);
            {
                const std::lock_guard lock(slot.mutex);
                slot.queue.clear(); 
                slot.queuedBytes = 0;
            }
        }
    }

    void Broadcast(const wire::Writer& message) {
        for (const auto& slot : slots) slot->Enqueue(message.bytes, true);
    }

    void BroadcastClient(wire::Kind kind, const ServerClientSnapshot& client) {
        auto out = wire::Message(kind);
        wire::Encode(out, client);
        Broadcast(out);
    }
};

PipeServer::PipeServer(ServerControl& control) : impl_(std::make_unique<Impl>(control)) {}
PipeServer::~PipeServer() { 
    Stop(); 
}

bool PipeServer::Start(const std::string& pipeName) {
    if (impl_->started) { 
        impl_->lastError = ERROR_ALREADY_INITIALIZED; 
        return false; 
    }
    impl_->started = true;
    if (!impl_->stop) { 
        impl_->lastError = ERROR_NOT_ENOUGH_MEMORY;
        return false;
    }
    LocalSecurity security;
    if (!security) { 
        impl_->lastError = ERROR_ACCESS_DENIED;
        return false; 
    }


    const auto path = PipePath(pipeName);
    for (DWORD i = 0; i < kInstances; ++i) {
        const HANDLE pipe = CreateNamedPipeW(path.c_str(),
            PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | (i == 0 ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0),
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
            kInstances, 64 * 1024, 64 * 1024, 0, &security.attributes);
        if (pipe == INVALID_HANDLE_VALUE) {
            impl_->lastError = GetLastError();
            impl_->slots.clear();
            return false;
        }
        auto slot = std::make_unique<Impl::Slot>(pipe);
        if (!slot->disconnected) {
            impl_->lastError = ERROR_NOT_ENOUGH_MEMORY;
            impl_->slots.clear();
            return false;
        }
        impl_->slots.push_back(std::move(slot));
    }
    try {
        for (const auto& slot : impl_->slots)
            slot->worker = std::thread(
                [impl = impl_.get(), slot = slot.get()] {
                    impl->Serve(*slot); 
                }
            );
    } catch (const std::exception&) {
        impl_->lastError = ERROR_NOT_ENOUGH_MEMORY;
        Stop();
        return false;
    }
    return true;
}

void PipeServer::Stop() {
    SetEvent(impl_->stop);
    for (const auto& slot : impl_->slots) {
        // Pair with the writer's condition-variable predicate to avoid lost wakeups.
        { const std::lock_guard lock(slot->mutex); }
        slot->changed.notify_all();
    }
    for (const auto& slot : impl_->slots)
        if (slot->worker.joinable()) 
            slot->worker.join();
}

unsigned long PipeServer::LastError() const { 
    return impl_->lastError;
}
void PipeServer::OnClientConnected(const ServerClientSnapshot& client) {
    impl_->BroadcastClient(wire::Kind::Connected, client);
}
void PipeServer::OnClientDisconnected(const ServerClientSnapshot& client) {
    impl_->BroadcastClient(wire::Kind::Disconnected, client);
}
void PipeServer::OnClientStateChanged(const ServerClientSnapshot& client) {
    impl_->BroadcastClient(wire::Kind::ClientUpdated, client);
}
void PipeServer::OnCommandEvent(int sessionIndex, const AsyncCommandEvent& event) {
    auto out = wire::Message(wire::Kind::CommandEvent);
    out.U32(static_cast<std::uint32_t>(sessionIndex));
    wire::Encode(out, event);
    impl_->Broadcast(out);
}

} // namespace server_ipc
