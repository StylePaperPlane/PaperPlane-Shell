#pragma once

#include <Windows.h>

#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "client_state.h"

struct ClientRegistration {
    std::shared_ptr<ClientState> client;
    std::shared_ptr<ClientState> previous;
};

class ClientDirectory {
public:
    ClientRegistration Register(
        const std::string& id,
        const std::string& hostName,
        std::string address);
    std::shared_ptr<ClientState> Find(const std::string& id) const;
    std::shared_ptr<ClientState> TouchAuthenticated(const std::string& id);
    std::shared_ptr<ClientState> FindBySessionIndex(int sessionIndex) const;
    std::vector<std::shared_ptr<ClientState>> Snapshot() const;
    std::vector<std::shared_ptr<ClientState>> RemoveTimedOut(
        ULONGLONG now,
        ULONGLONG timeoutMs);

private:
    mutable std::mutex mutex_;
    std::unordered_map<std::string, std::shared_ptr<ClientState>> clients_;
    int nextSessionIndex_ = 1;
};
