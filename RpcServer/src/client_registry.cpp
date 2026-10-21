#include "client_registry.h"

#include <utility>

ClientRegistration RegisterClient(ServerState& state, const std::string& id) {
    std::lock_guard<std::mutex> lock(state.clientsMutex);

    const auto existing = state.clients.find(id);
    if (existing != state.clients.end()) {
        const std::shared_ptr<ClientState>& client = existing->second;
        client->lastActiveTime = GetTickCount64();
        client->isAuthenticated = true;
        return {client, false};
    }

    auto client = std::make_shared<ClientState>();
    client->id = id;
    client->sessionIndex = state.nextSessionIndex++;
    client->lastActiveTime = GetTickCount64();
    client->isAuthenticated = true;

    state.clients.emplace(id, client);
    return {client, true};
}

std::shared_ptr<ClientState> FindClientById(ServerState& state, const std::string& id) {
    std::lock_guard<std::mutex> lock(state.clientsMutex);
    const auto it = state.clients.find(id);
    if (it == state.clients.end()) {
        return nullptr;
    }
    return it->second;
}

std::shared_ptr<ClientState> FindClientBySessionIndex(ServerState& state, int sessionIndex) {
    std::lock_guard<std::mutex> lock(state.clientsMutex);
    for (const auto& pair : state.clients) {
        if (pair.second->sessionIndex == sessionIndex) {
            return pair.second;
        }
    }
    return nullptr;
}

std::vector<std::shared_ptr<ClientState>> SnapshotClients(ServerState& state) {
    std::vector<std::shared_ptr<ClientState>> snapshot;

    std::lock_guard<std::mutex> lock(state.clientsMutex);
    snapshot.reserve(state.clients.size());
    for (const auto& pair : state.clients) {
        snapshot.push_back(pair.second);
    }

    return snapshot;
}

std::vector<std::shared_ptr<ClientState>> RemoveTimedOutClients(ServerState& state, ULONGLONG now, ULONGLONG timeoutMs) {
    std::vector<std::shared_ptr<ClientState>> removedClients;

    std::lock_guard<std::mutex> lock(state.clientsMutex);
    for (auto it = state.clients.begin(); it != state.clients.end();) {
        const std::shared_ptr<ClientState>& client = it->second;
        const bool timedOut = client->isAuthenticated.load() &&
            (now - client->lastActiveTime.load() > timeoutMs);

        if (!timedOut) {
            ++it;
            continue;
        }

        client->isAuthenticated = false;
        client->ResetPendingCommands();

        if (state.activeClientId == it->first) {
            state.inCommandMode = false;
            state.activeClientId.clear();
        }

        removedClients.push_back(client);
        it = state.clients.erase(it);
    }

    return removedClients;
}

void ActivateClient(ServerState& state, const std::string& clientId) {
    std::lock_guard<std::mutex> lock(state.clientsMutex);
    state.activeClientId = clientId;
    state.inCommandMode = true;
}

void ExitCommandMode(ServerState& state) {
    std::lock_guard<std::mutex> lock(state.clientsMutex);
    state.activeClientId.clear();
    state.inCommandMode = false;
}

bool IsForegroundClient(ServerState& state, const std::string& clientId) {
    std::lock_guard<std::mutex> lock(state.clientsMutex);
    return state.inCommandMode.load() && state.activeClientId == clientId;
}

std::string GetActiveClientId(ServerState& state) {
    std::lock_guard<std::mutex> lock(state.clientsMutex);
    return state.activeClientId;
}
