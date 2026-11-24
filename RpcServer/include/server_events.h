#pragma once

#include <functional>

#include "async_command_types.h"
#include "client_state.h"

struct ServerEvents {
    std::function<void(const ClientState&)> onConnected;
    std::function<void(int, const AsyncCommandEvent&)> onCommandEvent;
};
