#pragma once

#include <Windows.h>

#include <memory>
#include <string>
#include <string_view>

#include "privileged_shell_process.h"

class ShellProcessLauncher;

// Owns the persistent shell process and the prompt handshake used to know when
// it is ready for another command. Command framing belongs to ShellCommandRunner.
class ShellProcessSession {
public:
    ShellProcessSession();
    ~ShellProcessSession();

    ShellProcessSession(const ShellProcessSession&) = delete;
    ShellProcessSession& operator=(const ShellProcessSession&) = delete;

    bool Start();
    void Stop();
    bool IsRunning(DWORD* exitCode = nullptr) const;
    bool ExitCode(DWORD& exitCode) const;
    bool WaitForReady();
    bool IsReady() const;
    bool WriteLine(std::string_view text);
    bool Interrupt();
    ShellReadResult Read(std::string& bytes, DWORD maximumBytes);
    void AppendPendingRead(std::string_view bytes);
    DWORD LastErrorValue() const;

    const std::string& PromptToken() const;

private:
    std::unique_ptr<ShellProcessLauncher> launcher_;
    std::unique_ptr<PrivilegedShellProcess> process_;
    std::string promptToken_;
    std::string pendingRead_;
    bool ready_ = false;
};
