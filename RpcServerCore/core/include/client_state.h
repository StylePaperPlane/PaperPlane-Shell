#pragma once

#include <Windows.h>

#include <atomic>
#include <mutex>
#include <string>
#include <utility>

#include "server_event_sink.h"

struct ClientState {
    bool ApplyShellDirectory(const AsyncShellDirectory& update);
    AsyncShellDirectory ShellDirectory() const;

    std::string id;
    std::string hostName;
    std::string ipAddress;
    int sessionIndex = 0;
    std::atomic<ULONGLONG> lastActiveTime{0};
    std::atomic<bool> isAuthenticated{false};
    std::atomic<bool> asyncCommandsReady{false};
    mutable std::mutex directoryMutex;
    AsyncShellDirectory shellDirectory;
};

inline bool SameShellDirectory(
    const AsyncShellDirectory& left,
    const AsyncShellDirectory& right) {
    return left.generation == right.generation &&
        left.instanceId == right.instanceId &&
        left.workingDirectory == right.workingDirectory;
}

inline bool ClientState::ApplyShellDirectory(
    const AsyncShellDirectory& update) {
    const std::lock_guard lock(directoryMutex);
    if (update.generation == 0 || update.instanceId.empty()) {
        return false;
    }
    if (update.generation < shellDirectory.generation) {
        return false;
    }
    if (update.generation == shellDirectory.generation &&
        !shellDirectory.instanceId.empty() &&
        update.instanceId != shellDirectory.instanceId) {
        return false;
    }
    if (SameShellDirectory(shellDirectory, update)) {
        return false;
    }
    shellDirectory = update;
    return true;
}

inline AsyncShellDirectory ClientState::ShellDirectory() const {
    const std::lock_guard lock(directoryMutex);
    return shellDirectory;
}

inline ServerClientSnapshot SnapshotClient(const ClientState& client) {
    return {
        client.id,
        client.sessionIndex,
        client.isAuthenticated.load(),
        client.asyncCommandsReady.load(),
        client.ShellDirectory(), 0, client.hostName, client.ipAddress};
}
