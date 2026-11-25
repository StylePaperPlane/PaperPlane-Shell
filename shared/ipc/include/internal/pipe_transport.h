#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <string>
#include <string_view>

namespace server_ipc {

// Only a short local name is accepted; UNC/remote pipe paths cannot be supplied.
std::wstring PipePath(std::string_view name);

class Handle {
public:
    explicit Handle(HANDLE value = nullptr) : value_(value) {}
    ~Handle() { if (*this) CloseHandle(value_); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    operator HANDLE() const { return value_; }
    explicit operator bool() const { return value_ && value_ != INVALID_HANDLE_VALUE; }
private:
    HANDLE value_;
};

bool ConnectPipe(HANDLE pipe, HANDLE stop);
bool ReadFrame(HANDLE pipe, HANDLE stop, HANDLE disconnected, std::string& bytes);
bool WriteFrame(HANDLE pipe, HANDLE stop, HANDLE disconnected, std::string_view bytes);

} // namespace server_ipc
