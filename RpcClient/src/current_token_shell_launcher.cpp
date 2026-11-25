#include "pch.h"
#include "current_token_shell_launcher.h"

#include "api_resolver.h"

ShellLaunchResult CurrentTokenShellLauncher::Launch(
    const ShellLaunchSpec& spec) {
    if (spec.application == nullptr ||
        spec.commandLine == nullptr ||
        spec.startupInfo == nullptr ||
        spec.processInfo == nullptr) {
        return {
            false,
            ERROR_INVALID_PARAMETER,
            ShellLaunchMode::CurrentToken};
    }

    const auto createProcessW =
        rpc::api::Resolve<decltype(&CreateProcessW)>(
            rpc::api::H_CreateProcessW);
    const auto getLastError =
        rpc::api::Resolve<decltype(&GetLastError)>(rpc::api::H_GetLastError);
    if (createProcessW == nullptr || getLastError == nullptr) {
        return {
            false,
            ERROR_PROC_NOT_FOUND,
            ShellLaunchMode::CurrentToken};
    }

    const BOOL created = createProcessW(
        spec.application,
        spec.commandLine,
        NULL,
        NULL,
        TRUE,
        CREATE_UNICODE_ENVIRONMENT,
        NULL,
        NULL,
        spec.startupInfo,
        spec.processInfo);
    return {
        created != FALSE,
        created ? ERROR_SUCCESS : getLastError(),
        ShellLaunchMode::CurrentToken};
}
