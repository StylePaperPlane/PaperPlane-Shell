#include "pch.h"
#include "elevated_shell_launcher.h"

#include "api_resolver.h"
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
            const auto revertToSelf =
                rpc::api::Resolve<decltype(&RevertToSelf)>(
                    rpc::api::H_RevertToSelf);
            const auto closeHandle =
                rpc::api::Resolve<decltype(&CloseHandle)>(
                    rpc::api::H_CloseHandle);
            if (revertToSelf != nullptr) {
                revertToSelf();
            }
            if (closeHandle != nullptr) {
                closeHandle(token_);
            }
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

    const auto createProcessWithTokenW =
        rpc::api::Resolve<decltype(&CreateProcessWithTokenW)>(
            rpc::api::H_CreateProcessWithTokenW);
    const auto getLastError =
        rpc::api::Resolve<decltype(&GetLastError)>(rpc::api::H_GetLastError);
    if (createProcessWithTokenW == nullptr || getLastError == nullptr) {
        return currentTokenLauncher.Launch(spec);
    }

    ImpersonationLease lease(token);
    const BOOL created = createProcessWithTokenW(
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
        getLastError(),
        "); falling back to current user token.\n");
    return currentTokenLauncher.Launch(spec);
}
