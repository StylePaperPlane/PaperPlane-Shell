#pragma once

#include <memory>
#include <string>
#include <vector>

#include "server_state.h"

struct ClientRegistration {
    std::shared_ptr<ClientState> client;
    bool isNew = false;
};

ClientRegistration RegisterClient(ServerState& state, const std::string& id);
std::shared_ptr<ClientState> FindClientById(ServerState& state, const std::string& id);
std::shared_ptr<ClientState> FindClientBySessionIndex(ServerState& state, int sessionIndex);
std::vector<std::shared_ptr<ClientState>> SnapshotClients(ServerState& state);
std::vector<std::shared_ptr<ClientState>> RemoveTimedOutClients(ServerState& state, ULONGLONG now, ULONGLONG timeoutMs);
void ActivateClient(ServerState& state, const std::string& clientId);
void ExitCommandMode(ServerState& state);
bool IsForegroundClient(ServerState& state, const std::string& clientId);
std::string GetActiveClientId(ServerState& state);
