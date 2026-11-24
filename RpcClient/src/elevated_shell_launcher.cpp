#include "pch.h"
#include "elevated_shell_launcher.h"

#include "current_token_shell_launcher.h"
#include "diag_log.h"
#include "privilege.h"

namespace {

class ImpersonationLease {
public:
    explicit ImpersonationLease(HANDLE token)
        : token_(token) {}

    ~ImpersonationLease() {
        if (token_ != NULL) {
            RevertToSelf();
            CloseHandle(token_);
        }
    }

    ImpersonationLease(const ImpersonationLease&) = delete;
    ImpersonationLease& operator=(const ImpersonationLease&) = delete;

private:
    HANDLE token_ = NULL;
};

}  // namespace

ShellLaunchResult ElevatedShellLauncher::Launch(
    const ShellLaunchSpec& spec) {
    CurrentTokenShellLauncher currentTokenLauncher;
    if (spec.application == nullptr ||
        spec.commandLine == nullptr ||
        spec.startupInfo == nullptr ||
        spec.processInfo == nullptr) {
        return {
            false,
            ERROR_INVALID_PARAMETER,
            ShellLaunchMode::CurrentToken};
    }

    HANDLE token = privilege();
    if (token == NULL) {
        DEBUG_OUTPUT(
            "[AGENT] No elevated token; spawning shell with current user token.\n");
        return currentTokenLauncher.Launch(spec);
    }

    ImpersonationLease lease(token);
    const BOOL created = CreateProcessWithTokenW(
        token,
        LOGON_WITH_PROFILE,
        spec.application,
        spec.commandLine,
        CREATE_UNICODE_ENVIRONMENT,
        NULL,
        NULL,
        spec.startupInfo,
        spec.processInfo);
    if (created != FALSE) {
        return {
            true,
            ERROR_SUCCESS,
            ShellLaunchMode::ElevatedToken};
    }

    DEBUG_OUTPUT(
        "[AGENT] CreateProcessWithTokenW failed (",
        GetLastError(),
        "); falling back to current user token.\n");
    return currentTokenLauncher.Launch(spec);
}
