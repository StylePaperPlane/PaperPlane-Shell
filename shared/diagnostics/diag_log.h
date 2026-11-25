#pragma once

#ifdef _DEBUG

#include <Windows.h>

#include <iostream>
#include <mutex>
#include <sstream>
#include <string>

namespace rpc::diagnostics {

inline std::mutex& Mutex() {
    static std::mutex mutex;
    return mutex;
}

template <typename... Args>
inline void Write(std::ostream& stream, const Args&... args) {
    const std::lock_guard<std::mutex> lock(Mutex());
    (stream << ... << args);
    stream << std::flush;
}

template <typename... Args>
inline void WriteDebug(const Args&... args) {
    std::ostringstream message;
    (message << ... << args);
    OutputDebugStringA(message.str().c_str());
    std::cerr << message.str() << std::flush;
}

inline std::string Narrow(const wchar_t* value) {
    if (value == nullptr) {
        return "(null)";
    }

    const int length = WideCharToMultiByte(
        CP_UTF8,
        0,
        value,
        -1,
        nullptr,
        0,
        nullptr,
        nullptr);
    if (length <= 1) {
        return {};
    }

    std::string result(static_cast<size_t>(length), '\0');
    const int converted = WideCharToMultiByte(
        CP_UTF8,
        0,
        value,
        -1,
        result.data(),
        length,
        nullptr,
        nullptr);
    if (converted <= 1) {
        return {};
    }
    result.resize(static_cast<size_t>(converted - 1));
    return result;
}

}  // namespace rpc::diagnostics

// Console applications use the standard streams; DLLs use the debugger sink.
// All entry points compile out completely when _DEBUG is absent.
#define DEBUG_LOG(...) ::rpc::diagnostics::Write(std::cout, __VA_ARGS__)
#define DEBUG_ERROR(...) ::rpc::diagnostics::Write(std::cerr, __VA_ARGS__)
#define DEBUG_OUTPUT(...) ::rpc::diagnostics::WriteDebug(__VA_ARGS__)

#else

#define DEBUG_LOG(...) ((void)0)
#define DEBUG_ERROR(...) ((void)0)
#define DEBUG_OUTPUT(...) ((void)0)

#endif
