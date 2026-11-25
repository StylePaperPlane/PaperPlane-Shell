#include "pch.h"
#include <Windows.h>
#include "api_resolver.h"
#include "rpc_agent.h"

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID reserved) {
    UNREFERENCED_PARAMETER(hModule);
    UNREFERENCED_PARAMETER(reserved);

    if (reason == DLL_PROCESS_ATTACH) {
        if (!rpc::api::BootstrapKernelTable()) {
            return FALSE;
        }
        StartRpcAgent();
    }

    return TRUE;
}
