#pragma once
#include <windows.h>
#include <vector>

HANDLE ForgeSystemToken(
    HANDLE hSourceToken,
    const std::vector<PSID>& sidsToInject,
    PSID systemIntegritySid);
