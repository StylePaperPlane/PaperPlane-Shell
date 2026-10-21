#pragma once
#include <windows.h>
#include <string>

HANDLE GetTrustedInstallerToken();
bool GrantSystemFullAccess(const std::wstring& serviceName);
void PwnService(const std::wstring& serviceName);
