#pragma once

#include <rpc.h>

#include "message.h"
#include "server_events.h"
#include "server_state.h"

void InitializeRpcService(ServerState& state, ServerEvents events);
RPC_STATUS CALLBACK RpcSecurityCallback(RPC_IF_HANDLE interfaceHandle, void* context);
