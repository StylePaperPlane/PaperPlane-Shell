#pragma once

#include "shell_process_launcher.h"

class ElevatedShellLauncher final : public ShellProcessLauncher {
public:
    ShellLaunchResult Launch(const ShellLaunchSpec& spec) override;
};
