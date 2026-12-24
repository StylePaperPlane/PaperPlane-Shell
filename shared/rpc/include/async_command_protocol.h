#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "async_command_types.h"
#include "terminal_size.h"

namespace async_command_protocol {

inline constexpr std::string_view kProtocol = "async-command-v2";

enum class RequestKind {
    Authenticate,
    Heartbeat,
};

enum class ResponseStatus {
    Success,
    Error,
    Reauthenticate,
};

struct Request {
    RequestKind kind = RequestKind::Heartbeat;
    std::string clientId;
    std::string hostName;
    std::string token;
    bool asyncCommandsSupported = false;
    std::optional<AsyncCommandEvent> event;
    std::optional<AsyncShellDirectory> directory;
    std::optional<AsyncCommandProgress> commandProgress;
};

struct HeartbeatResponse {
    ResponseStatus status = ResponseStatus::Error;
    std::optional<AsyncCommandAcknowledgment> acknowledgment;
    std::optional<AsyncCommandOffer> offer;
    std::optional<TerminalSize> terminal;
};

std::optional<Request> DecodeRequest(const std::string& json, std::string_view& error);

std::string EncodeAuthenticationRequest(
    std::string_view clientId,
    std::string_view token,
    std::string_view hostName = {});

std::string EncodeHeartbeatRequest(
    std::string_view clientId,
    const std::optional<AsyncCommandEvent>& event,
    const std::optional<AsyncShellDirectory>& directory = std::nullopt);

std::optional<ResponseStatus> DecodeResponseStatus(const std::string& json);

std::optional<HeartbeatResponse> DecodeHeartbeatResponse(
    const std::string& json);

std::string EncodeAuthenticationResponse(bool authenticated);

std::string EncodeHeartbeatResponse(
    const std::optional<AsyncCommandAcknowledgment>& acknowledgment,
    const std::optional<AsyncCommandOffer>& offer,
    std::optional<TerminalSize> terminal = std::nullopt);

std::string EncodeError(std::string_view message);

std::string EncodeReauthenticate();

}  // namespace async_command_protocol
