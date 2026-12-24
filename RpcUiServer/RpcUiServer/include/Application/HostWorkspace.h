#pragma once

#include <map>
#include <memory>

#include "Application/CoreGateway.h"
#include "Application/ShellTranscript.h"

namespace rpc::ui {

enum class CoreState { Offline, Connecting, Online, Disconnecting };
enum class DestroyStage { None, CancelActive, ExitIdle };

struct DevicePresenceChange {
    std::string name;
    bool online;
};

struct HostTab {
    std::string name;
    std::uint64_t token = 0;
    bool online = false;
    bool ready = false;
    bool pending = false;
    bool checking = false;
    int sessionIndex = 0;
    std::string path;
    std::optional<ShellTask> task;
    std::string notice;
    ShellTranscript transcript;
    std::optional<TerminalSize> terminal;
    DestroyStage destroying = DestroyStage::None;
    std::string destroyJob;
    bool destroyed = false;

    bool Active() const { return task && task->phase != ShellTaskPhase::Completed; }
    ShellStatus Status() const;
    bool CanDestroy() const { return !pending && !checking && !destroyed &&
        destroying == DestroyStage::None; }
    bool CanSend() const { return online && ready && CanDestroy(); }
    std::string Prompt() const { return path + '>'; }
};

// A local tab observes a Core client. Tab lifetime and history are local to
// this window; the remote task is shared by all Hosts attached to that client.
class HostWorkspace {
public:
    explicit HostWorkspace(std::unique_ptr<CoreGateway> connection);
    CoreState State() const { return state_; }
    bool OwnsCore() const { return ownsCore_; }
    const std::string& Notice() const { return notice_; }
    const std::vector<ServerClientSnapshot>& Clients() const { return clients_; }
    std::uint64_t ClientsRevision() const { return clientsRevision_; }
    const HostTab* Tab(const std::string& client) const;
    bool Poll();

    void Connect(std::uint16_t port);
    void Disconnect();
    void StopCore();
    std::vector<DevicePresenceChange> TakeDeviceChanges();
    void Refresh();
    void DismissNotice() { notice_.clear(); }
    bool Open(const std::string& client);
    void Close(const std::string& client);
    void Destroy(const std::string& client);
    void Clear(const std::string& client);
    bool Send(const std::string& client, std::string text, std::optional<std::uint32_t> timeout);
    bool Interrupt(const std::string& client);
    void Resize(const std::string& client, TerminalSize size);

private:
    void Apply(const CoreReply& update);
    void Apply(const ConnectionStatus& update);
    void Apply(ClientList update);
    void Apply(const ClientUpdate& update);
    void Apply(const CommandUpdate& update);
    void SyncTabs();
    void Inspect(const std::string& client, HostTab& tab);
    void ExitShell(const std::string& client, HostTab& tab);
    void FinishDestroy(const std::string& client, HostTab& tab);
    HostTab* FindTab(const std::string& client);
    const ServerClientSnapshot* FindClient(std::string_view id) const;

    std::unique_ptr<CoreGateway> connection_;
    CoreState state_ = CoreState::Offline;
    bool ownsCore_ = false;
    std::vector<ServerClientSnapshot> clients_;
    std::vector<DevicePresenceChange> deviceChanges_;
    std::map<std::string, HostTab> tabs_;
    std::string notice_;
    std::uint64_t clientsRevision_ = 0;
    std::uint64_t nextTab_ = 0;
};

}
