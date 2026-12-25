#include "Application/HostWorkspace.h"

#include <algorithm>
#include <utility>

#include "Application/TerminalCommand.h"

namespace rpc::ui {

ShellStatus HostTab::Status() const {
    if (destroying != DestroyStage::None) return ShellStatus::Destroying;
    if (!online) return ShellStatus::Offline;
    if (!ready) return ShellStatus::NotReady;
    if (checking) return ShellStatus::Checking;
    if (pending) return ShellStatus::Submitting;
    if (!Active()) return ShellStatus::Ready;
    if (task->phase == ShellTaskPhase::Queued) return ShellStatus::Queued;
    if (task->phase == ShellTaskPhase::CancelRequested) return ShellStatus::Cancelling;
    return ShellStatus::Running;
}

HostWorkspace::HostWorkspace(std::unique_ptr<CoreGateway> connection) : connection_(std::move(connection)) {}

const HostTab* HostWorkspace::Tab(const std::string& client) const {
    const auto found = tabs_.find(client);
    return found == tabs_.end() ? nullptr : &found->second;
}

HostTab* HostWorkspace::FindTab(const std::string& client) {
    const auto found = tabs_.find(client);
    return found == tabs_.end() ? nullptr : &found->second;
}

const ServerClientSnapshot* HostWorkspace::FindClient(std::string_view id) const {
    const auto found = std::ranges::find(clients_, id, &ServerClientSnapshot::id);
    return found == clients_.end() ? nullptr : &*found;
}

bool HostWorkspace::Poll() {
    auto updates = connection_->Drain();
    for (auto& update : updates) {
        std::visit([this](auto&& value) { Apply(std::forward<decltype(value)>(value)); },
            std::move(update));
    }
    return !updates.empty();
}

void HostWorkspace::Connect(std::uint16_t port) {
    if (state_ != CoreState::Offline) return;
    notice_.clear();
    state_ = CoreState::Connecting;
    connection_->Post({CoreAction::Connect, {}, {}, {}, {}, 0, port});
}

void HostWorkspace::Disconnect() {
    if (state_ != CoreState::Online) return;
    state_ = CoreState::Disconnecting;
    connection_->Post({CoreAction::Disconnect, {}, {}, {}, {}});
}

void HostWorkspace::StopCore() {
    if (state_ != CoreState::Online || !ownsCore_) return;
    state_ = CoreState::Disconnecting;
    connection_->Post({CoreAction::StopCore, {}, {}, {}, {}});
}

std::vector<DevicePresenceChange> HostWorkspace::TakeDeviceChanges() {
    return std::exchange(deviceChanges_, {});
}

void HostWorkspace::Refresh() {
    if (state_ == CoreState::Online) connection_->Post({CoreAction::List, {}, {}, {}, {}});
}

void HostWorkspace::Inspect(const std::string& client, HostTab& tab) {
    if (!tab.online || !tab.ready || tab.checking || state_ != CoreState::Online) return;
    tab.checking = true;
    connection_->Post({CoreAction::Inspect, client, {}, {}, {}, tab.token});
}

bool HostWorkspace::Open(const std::string& client) {
    if (Tab(client)) return true;
    const auto* host = FindClient(client);
    if (!host || !host->authenticated || !host->asyncCommandsReady) return false;
    auto& tab = tabs_[client];
    tab.name = host->DisplayName();
    tab.token = ++nextTab_;
    tab.sessionIndex = host->sessionIndex;
    tab.path = host->shellDirectory.workingDirectory;
    tab.online = true;
    tab.ready = true;
    Inspect(client, tab);
    return true;
}

void HostWorkspace::Close(const std::string& client) {
    tabs_.erase(client);
}

void HostWorkspace::Destroy(const std::string& client) {
    auto* tab = FindTab(client);
    if (!tab || !tab->CanDestroy()) return;
    if (!tab->online || !tab->ready) {
        tab->destroyed = true;
        return;
    }
    if (state_ != CoreState::Online) return;
    tab->notice.clear();
    if (tab->Active()) {
        tab->destroying = DestroyStage::CancelActive;
        tab->destroyJob = tab->task->taskId;
        connection_->Post({CoreAction::Cancel, client, tab->destroyJob, {}, {}, tab->token});
    } else {
        ExitShell(client, *tab);
    }
}

void HostWorkspace::ExitShell(const std::string& client, HostTab& tab) {
    tab.destroying = DestroyStage::ExitIdle;
    tab.destroyJob.clear();
    connection_->Post({CoreAction::Submit, client, {}, "exit", ShellCommandOptions{15U}, tab.token});
}

void HostWorkspace::FinishDestroy(const std::string& client, HostTab& tab) {
    if (!tab.task || tab.task->taskId != tab.destroyJob || tab.task->phase != ShellTaskPhase::Completed) return;
    const auto outcome = tab.task->outcome;
    if (outcome == ShellTaskOutcome::ShellExited || outcome == ShellTaskOutcome::Cancelled || outcome == ShellTaskOutcome::TimedOut) {
        tab.destroyed = true;
    } else if (tab.destroying == DestroyStage::CancelActive) {
        // The task finished before cancellation reached it. Close its idle cmd.
        ExitShell(client, tab);
    } else {
        tab.notice = "Core 未确认 Shell 已退出。";
        tab.destroying = DestroyStage::None;
    }
}

void HostWorkspace::Clear(const std::string& client) {
    if (auto* tab = FindTab(client)) {
        tab->transcript.Clear();
    }
}

bool HostWorkspace::Send(const std::string& client, std::string text,
    ShellCommandOptions options) {
    auto* tab = FindTab(client);
    if (state_ != CoreState::Online || !tab || !tab->CanSend()) return false;
    if (IsClearCommand(text)) {
        Clear(client);
        return true;
    }
    const bool active = tab->Active();
    if (!active && text.find_first_not_of(" \t") == std::string::npos) return false;
    const auto limit = active ? kAsyncCommandInputMaxLength : kAsyncCommandMaxLength;
    if (text.size() > limit) {
        tab->notice = "输入超过长度限制。";
        return false;
    }
    if (!active) {
        tab->transcript.AppendCommand(tab->Prompt(), text);
    } else {
        const std::string prompt(tab->transcript.TrailingPrompt());
        if (!prompt.empty()) {
            tab->transcript.AppendCommand(prompt, text);
        }
    }
    tab->pending = true;
    tab->notice.clear();
    connection_->Post({active ? CoreAction::Input : CoreAction::Submit, client,
        active ? tab->task->taskId : std::string{}, std::move(text),
        active ? ShellCommandOptions{} : options, tab->token});
    return true;
}

bool HostWorkspace::Interrupt(const std::string& client) {
    const auto* tab = Tab(client);
    return tab && tab->Active() && Send(client, std::string(kAsyncCommandInterruptInput), {});
}

void HostWorkspace::Resize(const std::string& client, TerminalSize size) {
    auto* tab = FindTab(client);
    if (!tab || tab->destroyed || tab->terminal == size) return;
    tab->terminal = size;
    tab->transcript.Resize(size);
    if (tab->online && tab->ready) {
        connection_->Post(
            {CoreAction::Resize, client, {}, {}, {}, tab->token, 0, size});
    }
}

void HostWorkspace::Apply(const CoreReply& update) {
    if (update.client.empty()) {
        if (update.action == CoreAction::Connect && !update.ok) state_ = CoreState::Offline;
        if (update.action == CoreAction::StopCore) Apply(ConnectionStatus{false});
        if (!update.ok) notice_ = update.error;
        return;
    }
    auto* tab = FindTab(update.client);
    if (!tab || tab->token != update.tab || !tab->online || tab->destroyed) return;
    if (update.action == CoreAction::Resize) {
        if (!update.ok) tab->notice = update.error;
        return;
    }
    if (update.action == CoreAction::Inspect) tab->checking = false;
    else if (tab->destroying != DestroyStage::None) {
        const bool cancelling = tab->destroying == DestroyStage::CancelActive;
        if (update.action != (cancelling ? CoreAction::Cancel : CoreAction::Submit)) return;
        if (!update.ok && !(cancelling && update.task &&
                update.task->taskId == tab->destroyJob && update.task->phase == ShellTaskPhase::Completed)) {
            tab->destroying = DestroyStage::None;
            tab->notice = update.error;
            return;
        }
        if (!cancelling && update.task) tab->destroyJob = update.task->taskId;
    } else tab->pending = false;
    if (!update.ok) tab->notice = update.error;
    if (!update.task) return;
    // Events may arrive ahead of the response to Submit or Cancel.
    const bool alreadyCompleted = tab->task && tab->task->taskId == update.task->taskId &&
        tab->task->phase == ShellTaskPhase::Completed;
    if (!alreadyCompleted || update.task->phase == ShellTaskPhase::Completed) tab->task = update.task;
    if (tab->destroying != DestroyStage::None) FinishDestroy(update.client, *tab);
}

void HostWorkspace::Apply(const ConnectionStatus& update) {
    ownsCore_ = update.managed;
    if (update.connected) {
        state_ = CoreState::Online;
    } else {
        if (state_ == CoreState::Online) notice_ = "与 Core 的连接已断开。";
        state_ = CoreState::Offline;
        Apply(ClientList{});
    }
}

void HostWorkspace::Apply(ClientList update) {
    if (state_ != CoreState::Online && !update.clients.empty()) return;
    clients_ = std::move(update.clients);
    std::ranges::sort(clients_, {}, &ServerClientSnapshot::sessionIndex);
    ++clientsRevision_;
    SyncTabs();
}

void HostWorkspace::Apply(const ClientUpdate& update) {
    if (state_ != CoreState::Online) return;
    const auto& client = update.client;
    auto entry = std::ranges::find(clients_, client.id, &ServerClientSnapshot::id);
    const bool wasOnline = entry != clients_.end() && entry->authenticated;
    if (update.removed) {
        if (entry == clients_.end() || entry->sessionIndex != client.sessionIndex) return;
        clients_.erase(entry);
    } else if (entry == clients_.end()) {
        clients_.push_back(client);
    } else {
        *entry = client;
    }
    const bool online = !update.removed && client.authenticated;
    if (online != wasOnline) deviceChanges_.push_back({client.DisplayName(), online});
    std::ranges::sort(clients_, {}, &ServerClientSnapshot::sessionIndex);
    ++clientsRevision_;
    SyncTabs();
}

void HostWorkspace::SyncTabs() {
    for (auto& [id, tab] : tabs_) {
        const auto* client = FindClient(id);
        const bool wasAvailable = tab.online && tab.ready;
        const bool changedSession = client && tab.sessionIndex != client->sessionIndex;
        tab.online = client && client->authenticated;
        tab.ready = client && client->asyncCommandsReady;
        if (client) {
            tab.name = client->DisplayName();
            tab.sessionIndex = client->sessionIndex;
            tab.path = client->shellDirectory.workingDirectory;
        }
        if (!tab.online || !tab.ready || changedSession) {
            if (tab.destroying != DestroyStage::None && !tab.destroyed) {
                tab.notice = "连接已断开，无法确认 Shell 是否已退出。";
                tab.destroying = DestroyStage::None;
            }
            tab.pending = false;
            tab.checking = false;
            tab.task.reset();
            tab.token = ++nextTab_;
        }
        if ((!wasAvailable || changedSession) && tab.online && tab.ready) {
            if (tab.terminal) {
                connection_->Post(
                    {CoreAction::Resize, id, {}, {}, {}, tab.token, 0, *tab.terminal});
            }
            Inspect(id, tab);
        }
    }
}

void HostWorkspace::Apply(const CommandUpdate& update) {
    for (auto& [id, tab] : tabs_) {
        if (!tab.online || tab.destroyed || tab.sessionIndex != update.sessionIndex) continue;
        if (!tab.task || tab.task->taskId != update.taskId) {
            tab.task = ShellTask{update.taskId, ShellTaskPhase::Running};
            if (tab.destroying == DestroyStage::None) Inspect(id, tab);
        } else if (update.kind == AsyncCommandEventKind::Accepted) {
            tab.task->phase = ShellTaskPhase::Running;
        }
        if (update.kind == AsyncCommandEventKind::Output) tab.transcript.Append(update.output);
        if (update.truncated) tab.notice = "部分输出未完整接收。";
        if (update.completion) {
            tab.task->phase = ShellTaskPhase::Completed;
            tab.task->outcome = *update.completion;
            tab.transcript.FinishCommand();
            if (*update.completion == ShellTaskOutcome::TimedOut) tab.notice = "命令执行超时。";
            if (tab.destroying != DestroyStage::None) FinishDestroy(id, tab);
        }
        break;
    }
}

}
