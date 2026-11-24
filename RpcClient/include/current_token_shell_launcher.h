#pragma once

#include "shell_process_launcher.h"

class CurrentTokenShellLauncher final : public ShellProcessLauncher {
public:
    ShellLaunchResult Launch(const ShellLaunchSpec& spec) override;
};
