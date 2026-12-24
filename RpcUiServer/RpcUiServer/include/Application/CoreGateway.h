#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "Application/ShellTask.h"
#include "server_event_sink.h"
#include "terminal_size.h"

namespace rpc::ui {

enum class CoreAction { Connect, Disconnect, StopCore, List, Inspect, Submit, Input, Cancel, Resize };

struct CoreRequest {
    CoreAction action;
    std::string client;
    std::string job;
    std::string text;
    std::optional<std::uint32_t> timeout;
    std::uint64_t tab = 0;
    std::uint16_t corePort = 0;
    TerminalSize terminal{};
};

struct CoreReply {
    CoreAction action;
    std::string client;
    std::uint64_t tab = 0;
    bool ok = true;
    std::string error;
    std::optional<ShellTask> task;
};

struct ConnectionStatus { bool connected; bool managed = false; };
struct ClientList { std::vector<ServerClientSnapshot> clients; };
struct ClientUpdate { ServerClientSnapshot client; bool removed; };
struct CommandUpdate {
    int sessionIndex;
    std::string taskId;
    AsyncCommandEventKind kind;
    std::string output;
    std::optional<ShellTaskOutcome> completion;
    bool truncated;
};
using CoreUpdate = std::variant<CoreReply, ConnectionStatus, ClientList, ClientUpdate, CommandUpdate>;

class CoreGateway {
public:
    virtual ~CoreGateway() = default;
    // The workspace posts requests and drains replies in delivery order on its own thread.
    virtual void Post(CoreRequest request) = 0;
    virtual std::vector<CoreUpdate> Drain() = 0;
};

}
