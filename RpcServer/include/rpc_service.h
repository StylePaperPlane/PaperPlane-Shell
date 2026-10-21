#pragma once

#include <rpc.h>

#include "server_state.h"

void InitializeRpcService(ServerState& state);
RPC_STATUS CALLBACK RpcSecurityCallback(RPC_IF_HANDLE interfaceHandle, void* context);
