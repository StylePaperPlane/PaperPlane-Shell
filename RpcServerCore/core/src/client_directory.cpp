#include "client_directory.h"

#include <utility>

ClientRegistration ClientDirectory::Register(
    const std::string& id,
    const std::string& hostName,
    std::string address) {
    const std::lock_guard lock(mutex_);

    auto client = std::make_shared<ClientState>();
    client->id = id;
    client->hostName = hostName;
    client->ipAddress = std::move(address);
    client->sessionIndex = nextSessionIndex_++;
    client->lastActiveTime = GetTickCount64();
    client->isAuthenticated = true;
    auto previous = std::exchange(clients_[id], client);
    if (previous) previous->isAuthenticated = false;
    return {client, std::move(previous)};
}

std::shared_ptr<ClientState> ClientDirectory::Find(
    const std::string& id) const {
    const std::lock_guard lock(mutex_);
    const auto found = clients_.find(id);
    return found == clients_.end() ? nullptr : found->second;
}

std::shared_ptr<ClientState> ClientDirectory::TouchAuthenticated(
    const std::string& id) {
    const std::lock_guard lock(mutex_);
    const auto found = clients_.find(id);
    if (found == clients_.end() ||
        !found->second->isAuthenticated.load()) {
        return nullptr;
    }
    found->second->lastActiveTime = GetTickCount64();
    return found->second;
}

std::shared_ptr<ClientState> ClientDirectory::FindBySessionIndex(
    int sessionIndex) const {
    const std::lock_guard lock(mutex_);
    for (const auto& pair : clients_) {
        if (pair.second->sessionIndex == sessionIndex) {
            return pair.second;
        }
    }
    return nullptr;
}

std::vector<std::shared_ptr<ClientState>> ClientDirectory::Snapshot() const {
    const std::lock_guard lock(mutex_);
    std::vector<std::shared_ptr<ClientState>> snapshot;
    snapshot.reserve(clients_.size());
    for (const auto& pair : clients_) {
        snapshot.push_back(pair.second);
    }
    return snapshot;
}

std::vector<std::shared_ptr<ClientState>> ClientDirectory::RemoveTimedOut(
    ULONGLONG now,
    ULONGLONG timeoutMs) {
    const std::lock_guard lock(mutex_);
    std::vector<std::shared_ptr<ClientState>> removed;
    for (auto iterator = clients_.begin(); iterator != clients_.end();) {
        const auto& client = iterator->second;
        const auto lastActive = client->lastActiveTime.load();
        const bool timedOut = client->isAuthenticated.load() &&
            now >= lastActive &&
            now - lastActive > timeoutMs;
        if (!timedOut) {
            ++iterator;
            continue;
        }

        client->isAuthenticated = false;
        client->asyncCommandsReady = false;
        removed.push_back(client);
        iterator = clients_.erase(iterator);
    }
    return removed;
}
