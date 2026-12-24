#pragma once

#include <rpc.h>
#include <string>

#include "message.h"

class RpcRequestRouter;

void SetRpcRequestRouter(RpcRequestRouter* router);
std::string RpcPeerAddress(RPC_BINDING_HANDLE binding);
RPC_STATUS CALLBACK RpcSecurityCallback(RPC_IF_HANDLE interfaceHandle, void* context);
