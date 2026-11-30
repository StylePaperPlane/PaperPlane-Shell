#pragma once

#include <chrono>
#include <map>
#include <mutex>

#include "server_event_sink.h"

class ClientOnlineTimes {
public:
    ServerClientSnapshot Record(ServerClientSnapshot client) {
        using namespace std::chrono;
        const auto secondsSinceEpoch = duration_cast<seconds>(system_clock::now().time_since_epoch()).count();
        const std::lock_guard lock(mutex_);
        client.onlineSinceUnixSeconds = since_.try_emplace(client.sessionIndex,
            static_cast<std::uint64_t>(secondsSinceEpoch)).first->second;
        return client;
    }

    ServerClientSnapshot WithTime(ServerClientSnapshot client) const {
        const std::lock_guard lock(mutex_);
        const auto time = since_.find(client.sessionIndex);
        if (time != since_.end()) client.onlineSinceUnixSeconds = time->second;
        return client;
    }

    ServerClientSnapshot Remove(ServerClientSnapshot client) {
        const std::lock_guard lock(mutex_);
        const auto time = since_.extract(client.sessionIndex);
        if (time) client.onlineSinceUnixSeconds = time.mapped();
        return client;
    }

private:
    mutable std::mutex mutex_;
    std::map<int, std::uint64_t> since_;
};
