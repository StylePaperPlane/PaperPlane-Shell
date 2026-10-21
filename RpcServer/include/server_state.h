#pragma once

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

#include "client_state.h"

struct ServerState {
    std::mutex clientsMutex;
    std::unordered_map<std::string, std::shared_ptr<ClientState>> clients;
    std::string activeClientId;
    std::atomic<bool> inCommandMode{false};
    std::atomic<int> nextSessionIndex{1};
};
