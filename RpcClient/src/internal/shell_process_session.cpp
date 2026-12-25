#include "pch.h"
#include "internal/shell_process_session.h"

#include <utility>

#include "api_resolver.h"
#include "elevated_shell_launcher.h"
#include "shell_protocol.h"

namespace {

constexpr DWORD kPollIntervalMs = 25;
constexpr DWORD kReadBufferSize = 4096;

}  // namespace

ShellProcessSession::ShellProcessSession()
    : launcher_(std::make_unique<ElevatedShellLauncher>()),
      process_(std::make_unique<PrivilegedShellProcess>(*launcher_)) {}

ShellProcessSession::~ShellProcessSession() {
    Stop();
}

bool ShellProcessSession::Start() {
    Stop();
    {
        const std::lock_guard lock(sizeMutex_);
        if (!process_->Start()) {
            return false;
        }
        if (!process_->Resize(requested_)) {
            process_->Stop();
            return false;
        }
        applied_ = requested_;
    }

    const auto getCurrentProcessId =
        rpc::api::Resolve<decltype(&GetCurrentProcessId)>(
            rpc::api::H_GetCurrentProcessId);
    if (getCurrentProcessId == nullptr) {
        Stop();
        return false;
    }

    promptToken_ = CreateShellPromptToken(getCurrentProcessId());
    return SetCodePage(ShellCodePage::Utf8);
}

bool ShellProcessSession::SetCodePage(ShellCodePage page) {
    if (codePage_ == page) return true;
    const std::string initialize =
        R"("%SystemRoot%\System32\chcp.com" )" +
        std::to_string(static_cast<std::uint32_t>(page)) +
        ">nul & " + BuildShellPromptCommand(promptToken_);
    if (!WriteLine(initialize) || !WaitForReady()) {
        Stop();
        return false;
    }
    codePage_ = page;
    return true;
}

bool ShellProcessSession::Resize(TerminalSize size) {
    const std::lock_guard lock(sizeMutex_);
    requested_ = size;
    if (!applied_ || applied_ == size) {
        return true;
    }
    if (!process_->Resize(size)) {
        return false;
    }
    applied_ = size;
    return true;
}

void ShellProcessSession::Stop() {
    const std::lock_guard lock(sizeMutex_);
    applied_.reset();
    codePage_.reset();
    process_->Stop();
    promptToken_.clear();
    pendingRead_.clear();
    ready_ = false;
}

bool ShellProcessSession::IsRunning(DWORD* exitCode) const {
    return process_->IsRunning(exitCode);
}

bool ShellProcessSession::ExitCode(DWORD& exitCode) const {
    return process_->ExitCode(exitCode);
}

bool ShellProcessSession::WaitForReady() {
    if (promptToken_.empty()) {
        ready_ = false;
        return false;
    }
    if (ready_) {
        return true;
    }

    const auto getTickCount64 =
        rpc::api::Resolve<decltype(&GetTickCount64)>(
            rpc::api::H_GetTickCount64);
    const auto sleep =
        rpc::api::Resolve<decltype(&Sleep)>(rpc::api::H_Sleep);
    if (getTickCount64 == nullptr || sleep == nullptr) {
        ready_ = false;
        return false;
    }

    const ULONGLONG deadline = getTickCount64() + 5000;
    std::string output;
    output.swap(pendingRead_);
    while (getTickCount64() < deadline) {
        const auto prompt = FindShellToken(output, promptToken_);
        if (prompt) {
            pendingRead_ = output.substr(*prompt + promptToken_.size());
            ready_ = true;
            return true;
        }

        const ShellReadResult readResult =
            process_->Read(output, kReadBufferSize);
        if (readResult == ShellReadResult::Closed ||
            readResult == ShellReadResult::Error ||
            !process_->IsRunning()) {
            ready_ = false;
            return false;
        }
        sleep(kPollIntervalMs);
    }
    ready_ = false;
    return false;
}

bool ShellProcessSession::WriteLine(std::string_view text) {
    ready_ = false;
    if (process_->WriteLine(text)) {
        return true;
    }
    return false;
}

bool ShellProcessSession::Interrupt() {
    return process_->Interrupt();
}

bool ShellProcessSession::IsReady() const {
    return ready_;
}

ShellReadResult ShellProcessSession::Read(
    std::string& bytes,
    DWORD maximumBytes) {
    if (!pendingRead_.empty()) {
        bytes.append(pendingRead_);
        pendingRead_.clear();
        return ShellReadResult::Data;
    }
    return process_->Read(bytes, maximumBytes);
}

void ShellProcessSession::AppendPendingRead(std::string_view bytes) {
    if (!bytes.empty()) {
        pendingRead_.insert(0, bytes);
    }
}

DWORD ShellProcessSession::LastErrorValue() const {
    return process_->LastErrorValue();
}

const std::string& ShellProcessSession::PromptToken() const {
    return promptToken_;
}
