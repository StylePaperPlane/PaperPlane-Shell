#include "pch.h"
#include "current_token_shell_launcher.h"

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

    const BOOL created = CreateProcessW(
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
        created ? ERROR_SUCCESS : GetLastError(),
        ShellLaunchMode::CurrentToken};
}
