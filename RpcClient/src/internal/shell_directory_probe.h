#pragma once

#include <string>

class ShellProcessSession;

// Reads the execution layer's current directory through a private redirected
// snapshot. Command stdout is never searched for a prompt or path.
class ShellDirectoryProbe {
public:
    ShellDirectoryProbe() = default;
    ~ShellDirectoryProbe();

    ShellDirectoryProbe(const ShellDirectoryProbe&) = delete;
    ShellDirectoryProbe& operator=(const ShellDirectoryProbe&) = delete;

    bool Prepare();
    bool Refresh(
        ShellProcessSession& shell,
        std::string& directory);
    void Cleanup();

private:
    std::string commandPath_;
    std::wstring path_;
};
