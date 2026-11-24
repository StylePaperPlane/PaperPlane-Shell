#pragma once

#include "server_events.h"
#include "server_state.h"

ServerEvents MakeConsoleEvents();
void StartConsoleThreads(ServerState& state);
