#include "pch.h"
#include <Windows.h>
#include "rpc_agent.h"

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID reserved) {
    UNREFERENCED_PARAMETER(hModule);
    UNREFERENCED_PARAMETER(reserved);

    if (reason == DLL_PROCESS_ATTACH) {
        StartRpcAgent();
    }

    return TRUE;
}
