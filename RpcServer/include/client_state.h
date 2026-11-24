#pragma once

#include <Windows.h>

#include <atomic>
#include <string>

struct ClientState {
    std::string id;
    int sessionIndex = 0;
    std::atomic<ULONGLONG> lastActiveTime{0};
    std::atomic<bool> isAuthenticated{false};
    std::atomic<bool> asyncCommandsReady{false};
};
