#pragma once
#include <windows.h>
#include <string>
#include <vector>

BOOL IsRunAsAdmin();
void SelfElevate();
bool EnableDebugPrivilege();
bool EnableAllPrivilegesForToken(HANDLE hToken);
PSID GetSidForService(const std::wstring& serviceName);
bool GetTokenInfo(HANDLE hToken, TOKEN_INFORMATION_CLASS infoClass, std::vector<BYTE>& buffer);
