#include "internal/pipe_transport.h"

#include <algorithm>
#include <stdexcept>

#include "internal/pipe_protocol.h"
#include "pipe_config.h"

namespace server_ipc {
namespace {

bool Finish(HANDLE pipe, OVERLAPPED& operation, HANDLE stop,
            HANDLE disconnected, DWORD timeout, DWORD& transferred) {
    HANDLE handles[] = {stop, operation.hEvent, disconnected};

    const DWORD result = WaitForMultipleObjects(disconnected ? 3 : 2, handles, FALSE, timeout);
    if (result != WAIT_OBJECT_0 + 1) {
        CancelIoEx(pipe, &operation);
        GetOverlappedResult(pipe, &operation, &transferred, TRUE);
        return false;
    }
    return GetOverlappedResult(pipe, &operation, &transferred, FALSE) != FALSE;
}

bool Transfer(HANDLE pipe, HANDLE stop, HANDLE disconnected,
              void* bytes, DWORD size, bool write, DWORD timeout) {
    Handle event(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (!event) 
        return false;
    auto* cursor = static_cast<char*>(bytes);
    const ULONGLONG began = GetTickCount64();
    while (size != 0) {
        if (WaitForSingleObject(stop, 0) == WAIT_OBJECT_0 ||
            (disconnected && WaitForSingleObject(disconnected, 0) == WAIT_OBJECT_0)) 
            return false;
        OVERLAPPED operation{};
        operation.hEvent = event;
        ResetEvent(event);
        DWORD transferred = 0;
        const BOOL ready = write
            ? WriteFile(pipe, cursor, size, &transferred, &operation)
            : ReadFile(pipe, cursor, size, &transferred, &operation);
        if (!ready) {
            if (GetLastError() != ERROR_IO_PENDING) 
                return false;
            const auto elapsed = GetTickCount64() - began;
            const DWORD remaining = timeout == INFINITE ? INFINITE
                : (elapsed >= timeout ? 0 : timeout - static_cast<DWORD>(elapsed));
            if (!Finish(pipe, operation, stop, disconnected, remaining, transferred)) 
                return false;
        }
        if (transferred == 0 || transferred > size) 
            return false;
        cursor += transferred;
        size -= transferred;
    }
    return true;
}

} // namespace

std::wstring PipePath(std::string_view name) {
    if (!IsValidPipeName(name))
        throw std::invalid_argument("Pipe name must contain 1-128 ASCII letters, digits, '.', '_' or '-'");
    return L"\\\\.\\pipe\\" + std::wstring(name.begin(), name.end());
}

bool ConnectPipe(HANDLE pipe, HANDLE stop) {
    Handle event(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (!event)
        return false;

    OVERLAPPED operation{};
    operation.hEvent = event;
    if (ConnectNamedPipe(pipe, &operation)) 
        return true;
    const auto error = GetLastError();
    if (error == ERROR_PIPE_CONNECTED) 
        return true;
    if (error != ERROR_IO_PENDING)
        return false;
    DWORD transferred = 0;
    return Finish(pipe, operation, stop, nullptr, INFINITE, transferred);
}

bool ReadFrame(HANDLE pipe, HANDLE stop, HANDLE disconnected, std::string& bytes) {
    char header[4];

    if (!Transfer(pipe, stop, disconnected, header, 4, false, INFINITE)) 
        return false;
    wire::Reader reader(std::string_view(header, 4));
    const auto size = reader.U32();

    if (size < 12 || size > wire::kMaxFrame) 
        return false;
    bytes.resize(size);
    return Transfer(pipe, stop, disconnected, bytes.data(), size, false, 5000);
}

bool WriteFrame(HANDLE pipe, HANDLE stop, HANDLE disconnected, std::string_view bytes) {
    if (bytes.size() < 12 || bytes.size() > wire::kMaxFrame)
        return false;
    wire::Writer frame;
    frame.U32(static_cast<std::uint32_t>(bytes.size()));
    frame.bytes.append(bytes);
    return Transfer(pipe, stop, disconnected, frame.bytes.data(),
        static_cast<DWORD>(frame.bytes.size()), true, 5000);
}

} // namespace server_ipc
