#include "pipe_client.h"

#include "internal/pipe_transport.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

#include "internal/pipe_protocol.h"

namespace server_ipc {

struct PipeClient::Impl {
    std::unique_ptr<Handle> pipe;
    Handle stop{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    ServerEventSink* sink = nullptr;
    std::atomic<bool> connected{false};
    bool used = false;
    std::thread reader;
    std::thread events;
    std::mutex requests;
    std::mutex mutex;
    std::condition_variable changed;
    std::uint32_t nextId = 0;
    std::uint32_t pendingId = 0;
    std::uint32_t pendingKind = 0;
    std::optional<std::string> response;
    std::deque<std::string> queue;
    std::size_t queuedBytes = 0;

    void Fail() {
        connected = false;
        SetEvent(stop);
        { const std::lock_guard lock(mutex); }
        changed.notify_all();
    }

    std::string Request(wire::Kind kind, const wire::Writer& payload = {}) {
        const std::lock_guard serialize(requests);
        if (!connected) 
            throw std::runtime_error("Core is disconnected");
        if (++nextId == 0) 
            ++nextId;
        auto out = wire::Message(kind, nextId);
        out.bytes += payload.bytes;
        {
            const std::lock_guard lock(mutex);
            pendingId = nextId;
            pendingKind = static_cast<std::uint32_t>(kind) | wire::kResponse;
            response.reset();
        }
        if (!WriteFrame(*pipe, stop, nullptr, out.bytes)) {
            Fail(); 
            throw std::runtime_error("Failed to send request to Core");
        }
        std::unique_lock lock(mutex);
        const bool ready = changed.wait_for(lock, std::chrono::seconds(5), [&] {
            return response.has_value() || !connected;
        });
        if (!ready || !response) {
            lock.unlock(); 
            Fail();
            throw std::runtime_error("Core disconnected or request timed out; request was not retried");
        }
        auto result = std::move(*response);
        pendingId = 0;
        return result;
    }

    void ReadLoop() {
        try {
            std::string bytes;
            while (ReadFrame(*pipe, stop, nullptr, bytes)) {
                wire::Reader in(bytes);
                if (in.U32() != wire::kVersion)
                    break;
                const auto kind = in.U32();
                const auto id = in.U32();
                {
                    const std::lock_guard lock(mutex);
                    if (kind & wire::kResponse) {
                        if (id != pendingId || kind != pendingKind || response)
                            break;
                        response = bytes.substr(12);
                    } else {
                        if (id != 0 || kind < static_cast<std::uint32_t>(wire::Kind::Connected) ||
                            kind > static_cast<std::uint32_t>(wire::Kind::CommandEvent) ||
                            queuedBytes + bytes.size() > 4 * wire::kMaxFrame)
                            break;
                        queuedBytes += bytes.size();
                        queue.push_back(std::move(bytes));
                    }
                }
                changed.notify_all();
            }
        } catch (const std::exception&) {}
        Fail();
    }

    void EventLoop() {
        try {
            while (true) {
                std::string bytes;
                {
                    std::unique_lock lock(mutex);
                    changed.wait(lock, [&] {
                        return !queue.empty() || !connected; 
                        });
                    if (!connected) 
                        return;
                    bytes = std::move(queue.front());
                    queue.pop_front();
                    queuedBytes -= bytes.size();
                }
                wire::Reader in(bytes);
                in.U32();
                const auto kind = static_cast<wire::Kind>(in.U32());
                in.U32();
                if (kind == wire::Kind::CommandEvent) {
                    const auto session = static_cast<int>(in.U32());
                    const auto event = wire::Event(in); 
                    in.End();
                    sink->OnCommandEvent(session, event);
                } else {
                    const auto client = wire::Client(in);
                    in.End();
                    if (kind == wire::Kind::Connected)
                        sink->OnClientConnected(client);
                    else if (kind == wire::Kind::ClientUpdated)
                        sink->OnClientStateChanged(client);
                    else
                        sink->OnClientDisconnected(client);
                }
            }
        } catch (const std::exception&) { 
            Fail();
        }
    }
};

PipeClient::PipeClient() : impl_(std::make_unique<Impl>()) {}
PipeClient::~PipeClient() { 
    Disconnect();
}

void PipeClient::Connect(const std::string& pipeName, ServerEventSink& sink) {
    if (impl_->used) 
        throw std::runtime_error("Create a new PipeClient to reconnect");
    if (!impl_->stop) 
        throw std::runtime_error("Could not create IPC stop event");
    const auto path = PipePath(pipeName);
    const auto began = GetTickCount64();
    HANDLE pipe = INVALID_HANDLE_VALUE;
    while (GetTickCount64() - began < 5000) {
        pipe = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
            OPEN_EXISTING, FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        if (pipe != INVALID_HANDLE_VALUE) 
            break;
        if (GetLastError() != ERROR_PIPE_BUSY)
            break;
        WaitNamedPipeW(path.c_str(), 200);
    }
    if (pipe == INVALID_HANDLE_VALUE)
        throw std::runtime_error("Cannot connect to Core (Win32 error " + std::to_string(GetLastError()) + ")");
    impl_->used = true;
    impl_->pipe = std::make_unique<Handle>(pipe);
    impl_->sink = &sink;
    impl_->connected = true;
    try {
        impl_->reader = std::thread(
            [impl = impl_.get()] { 
                impl->ReadLoop(); 
            });
        impl_->events = std::thread(
            [impl = impl_.get()] { 
                impl->EventLoop(); 
            });
        const auto response = impl_->Request(wire::Kind::Hello);
        wire::Reader(response).End();
    } catch (...) {
        Disconnect(); 
        throw; 
    }
}

void PipeClient::Disconnect() {
    impl_->Fail();
    if (impl_->reader.joinable()) 
        impl_->reader.join();
    if (impl_->events.joinable()) 
        impl_->events.join();
    // Wait for any outstanding control call before closing the pipe handle.
    const std::lock_guard serialize(impl_->requests);
    impl_->pipe.reset();
}
bool PipeClient::IsConnected() const { 
    return impl_->connected.load();
}

std::vector<ServerClientSnapshot> PipeClient::Clients() const {
    const auto response = impl_->Request(wire::Kind::Clients);
    wire::Reader in(response);
    const auto count = in.U32();
    if (count > wire::kMaxFrame / 16) 
        throw std::runtime_error("Invalid IPC client count");
    std::vector<ServerClientSnapshot> result;
    result.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) 
        result.push_back(wire::Client(in));
    in.End(); 
    return result;
}

std::optional<ServerTaskSnapshot> PipeClient::TaskStatus(std::string_view clientId) const {
    wire::Writer payload; payload.String(clientId);
    const auto response = impl_->Request(wire::Kind::TaskStatus, payload);
    wire::Reader in(response);
    std::optional<ServerTaskSnapshot> result;
    if (in.Bool()) result = wire::Task(in);
    in.End();
    return result;
}

SubmitCommandResult PipeClient::SubmitCommand(std::string_view clientId,
    std::string_view command, ShellCommandOptions options) {
    wire::Writer payload; payload.String(clientId);
    payload.String(command);
    payload.Bool(options.timeoutSeconds.has_value());
    if (options.timeoutSeconds) payload.U32(*options.timeoutSeconds);
    payload.Bool(options.codePage == ShellCodePage::Gbk);
    const auto response = impl_->Request(wire::Kind::Submit, payload);
    wire::Reader in(response);
    const auto status = in.U32();
    if (status > static_cast<std::uint32_t>(ServerControlStatus::InternalError))
        throw std::runtime_error("Invalid IPC control status");
    SubmitCommandResult result{
        static_cast<ServerControlStatus>(status), 
        in.String()
    };
    in.End();
    return result;
}

bool PipeClient::ResizeTerminal(std::string_view clientId, TerminalSize size) {
    wire::Writer payload;
    payload.String(clientId);
    payload.U32(size.Packed());
    const auto response = impl_->Request(wire::Kind::ResizeTerminal, payload);
    wire::Reader in(response);
    const bool result = in.Bool();
    in.End();
    return result;
}

bool PipeClient::CancelCommand(std::string_view clientId) {
    wire::Writer payload; 
    payload.String(clientId);
    const auto response = impl_->Request(wire::Kind::Cancel, payload);
    wire::Reader in(response); 
    const bool result = in.Bool(); 
    in.End(); 
    return result;
}

bool PipeClient::SendInput(std::string_view clientId, std::string_view taskId, std::string text) {
    wire::Writer payload;
    payload.String(clientId);
    payload.String(taskId);
    payload.String(text);
    const auto response = impl_->Request(wire::Kind::Input, payload);
    wire::Reader in(response);
    const bool result = in.Bool();
    in.End(); 
    return result;
}

} // namespace server_ipc
