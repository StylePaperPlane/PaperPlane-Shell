#pragma once

#include <iostream>
#include <mutex>
#include <ostream>

namespace rpc::console {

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

}  // namespace rpc::console
