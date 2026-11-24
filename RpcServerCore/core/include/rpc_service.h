#pragma once

#include <rpc.h>

#include "message.h"

class RpcRequestRouter;

void SetRpcRequestRouter(RpcRequestRouter* router);
RPC_STATUS CALLBACK RpcSecurityCallback(RPC_IF_HANDLE interfaceHandle, void* context);
