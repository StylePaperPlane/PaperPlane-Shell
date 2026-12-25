#include "async_command_protocol.h"

#include <charconv>
#include <utility>

#include "wire_json.h"

namespace async_command_protocol {
namespace {

constexpr std::string_view kReauthenticationMessage =
    "Unauthenticated or disconnected";

void AddField(
    std::string& json,
    const char* name,
    std::string_view value) {
    if (json.back() != '{') {
        json += ',';
    }
    json += '"';
    json += name;
    json += "\":\"";
    json += wire_json::EscapeJsonString(value);
    json += '"';
}

std::optional<std::string> Field(
    const std::string& json,
    const char* name) {
    std::string value;
    if (!wire_json::ExtractJsonStringField(json, name, value)) {
        return std::nullopt;
    }
    return value;
}

bool ValidTaskId(std::string_view value) {
    return !value.empty() && value.size() <= 64;
}

bool ValidClientId(std::string_view value) {
    return !value.empty() && value.size() <= 128;
}

bool ValidShellInstanceId(std::string_view value) {
    return !value.empty() && value.size() <= kShellInstanceIdMaxLength;
}

std::optional<std::uint32_t> ParseNumber(std::string_view text) {
    if (text.empty()) {
        return std::nullopt;
    }
    std::uint32_t value = 0;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end) {
        return std::nullopt;
    }
    return value;
}

std::optional<std::uint64_t> ParseLargeNumber(std::string_view text) {
    if (text.empty()) {
        return std::nullopt;
    }
    std::uint64_t value = 0;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end) {
        return std::nullopt;
    }
    return value;
}

std::optional<std::uint32_t> ParsePositiveNumber(std::string_view text) {
    const auto value = ParseNumber(text);
    if (!value || *value == 0) {
        return std::nullopt;
    }
    return value;
}

std::string_view EventName(AsyncCommandEventKind kind) {
    switch (kind) {
    case AsyncCommandEventKind::Accepted: return "accepted";
    case AsyncCommandEventKind::Output: return "output";
    case AsyncCommandEventKind::Completed: return "completed";
    }
    return {};
}

std::optional<AsyncCommandEventKind> ParseEventKind(
    std::string_view name) {
    if (name == "accepted") {
        return AsyncCommandEventKind::Accepted;
    }
    if (name == "output") {
        return AsyncCommandEventKind::Output;
    }
    if (name == "completed") {
        return AsyncCommandEventKind::Completed;
    }
    return std::nullopt;
}

std::optional<AsyncCommandEvent> DecodeEvent(
    const std::string& json,
    std::string_view name) {
    auto id = Field(json, "task_id");
    const auto sequence = ParsePositiveNumber(Field(json, "sequence").value_or(""));
    const auto kind = ParseEventKind(name);
    if (!id || !ValidTaskId(*id) || !sequence || !kind) {
        return std::nullopt;
    }

    AsyncCommandEvent event{
        std::move(*id),
        *sequence,
        *kind,
        {},
        std::nullopt,
        Field(json, "truncated") == "1"};

    if (*kind == AsyncCommandEventKind::Output) {
        auto output = Field(json, "output");
        if (!output || output->size() > kAsyncCommandOutputBufferLimit) {
            return std::nullopt;
        }
        event.output = std::move(*output);
    } else if (*kind == AsyncCommandEventKind::Completed) {
        auto outcome = Field(json, "outcome");
        const auto exitText = Field(json, "exit_code");
        const auto errorText = Field(json, "win32_error");
        const auto exitCode = exitText ? ParseNumber(*exitText) : std::nullopt;
        const auto error = errorText ? ParseNumber(*errorText) : std::nullopt;
        if (!outcome || outcome->empty() || outcome->size() > 32 ||
            (exitText && !exitCode) || (errorText && !error)) {
            return std::nullopt;
        }
        event.completion = AsyncCommandCompletion{
            std::move(*outcome),
            exitCode,
            error.value_or(0)};
    }
    return event;
}

void EncodeEvent(std::string& json, const AsyncCommandEvent& event) {
    AddField(json, "task_id", event.taskId);
    AddField(json, "sequence", std::to_string(event.sequence));
    AddField(json, "report", EventName(event.kind));
    if (event.kind == AsyncCommandEventKind::Output) {
        AddField(json, "output", event.output);
    }
    if (event.completion) {
        AddField(json, "outcome", event.completion->outcome);
        AddField(json, "win32_error",
            std::to_string(event.completion->win32Error));
        if (event.completion->exitCode) {
            AddField(json, "exit_code",
                std::to_string(*event.completion->exitCode));
        }
    }
    if (event.truncated) {
        AddField(json, "truncated", "1");
    }
}

std::optional<AsyncCommandOffer> DecodeOffer(const std::string& json) {
    auto id = Field(json, "job_id");
    auto command = Field(json, "command");
    const auto timeoutText = Field(json, "timeout_seconds");
    const auto timeout = timeoutText
        ? ParsePositiveNumber(*timeoutText)
        : std::nullopt;
    if (!id || !ValidTaskId(*id) || !command || command->empty() ||
        command->size() > kAsyncCommandMaxLength ||
        (timeoutText && !timeout)) {
        return std::nullopt;
    }

    AsyncCommandOffer offer{
        std::move(*id),
        std::move(*command),
        timeout,
        Field(json, "cancel") == "1"};
    if (const auto page = Field(json, "code_page")) {
        if (*page == "936") offer.codePage = ShellCodePage::Gbk;
        else if (*page != "65001") return std::nullopt;
    }

    const auto inputId = Field(json, "input_id");
    const auto inputText = Field(json, "input_text");
    const auto inputPrompt = Field(json, "input_idle_prompt");
    if (inputId.has_value() != inputText.has_value() || (inputPrompt && !inputId)) {
        return std::nullopt;
    }
    if (inputId) {
        const auto requestId = ParsePositiveNumber(*inputId);
        if (!requestId ||
            inputText->size() > kAsyncCommandInputMaxLength) {
            return std::nullopt;
        }
        std::uint32_t idlePrompt = 0;
        if (inputPrompt) {
            const auto value = ParsePositiveNumber(*inputPrompt);
            if (!value || *inputText != kAsyncCommandInterruptInput) return std::nullopt;
            idlePrompt = *value;
        }
        offer.input = AsyncCommandInput{*requestId, std::move(*inputText), idlePrompt};
    }
    return offer;
}

std::optional<AsyncShellDirectory> DecodeDirectory(
    const std::string& json) {
    const auto instance = Field(json, "shell_instance");
    if (!instance) {
        return std::nullopt;
    }

    const auto generationText = Field(json, "shell_generation");
    const auto generation = generationText
        ? ParseLargeNumber(*generationText)
        : std::nullopt;
    const auto directoryText = Field(json, "working_directory");
    if (!ValidShellInstanceId(*instance) ||
        !generation ||
        *generation == 0 ||
        (directoryText &&
            directoryText->size() > kShellWorkingDirectoryMaxLength)) {
        return std::nullopt;
    }

    return AsyncShellDirectory{
        *generation,
        *instance,
        directoryText.value_or("")};
}

}  // namespace

std::optional<Request> DecodeRequest(
    const std::string& json,
    std::string_view& error) {
    const auto type = Field(json, "type");
    const auto clientId = Field(json, "id").value_or("");

    if (type == "auth") {
        Request request;
        request.kind = RequestKind::Authenticate;
        request.clientId = clientId;
        request.hostName = Field(json, "host_name").value_or("");
        request.token = Field(json, "token").value_or("");
        if (!ValidClientId(request.clientId) || request.hostName.size() > 128 ||
            request.token.size() > 128) {
            error = "Invalid authentication request";
            return std::nullopt;
        }
        return request;
    }

    if (!ValidClientId(clientId)) {
        error = "Missing or invalid client id";
        return std::nullopt;
    }
    if (type != "heartbeat") {
        error = "Unknown request type";
        return std::nullopt;
    }

    Request request;
    request.clientId = clientId;
    const auto version = Field(json, "protocol");
    request.asyncCommandsSupported = version == kProtocol;
    if (request.asyncCommandsSupported) {
        const auto progressTask = Field(json, "progress_job");
        const auto received = Field(json, "input_received");
        const auto applied = Field(json, "input_applied");
        const auto prompt = Field(json, "idle_prompt");
        if (progressTask || received || applied || prompt) {
            const auto receivedId = received ? ParseLargeNumber(*received) : std::nullopt;
            const auto appliedId = applied ? ParseLargeNumber(*applied) : std::nullopt;
            const auto idlePrompt = prompt ? ParsePositiveNumber(*prompt) : std::nullopt;
            if (!progressTask || !ValidTaskId(*progressTask) ||
                !receivedId || *receivedId > UINT32_MAX ||
                !appliedId || *appliedId > *receivedId || (prompt && !idlePrompt)) {
                error = "Invalid command progress";
                return std::nullopt;
            }
            request.commandProgress = AsyncCommandProgress{
                *progressTask, static_cast<std::uint32_t>(*receivedId),
                static_cast<std::uint32_t>(*appliedId), idlePrompt.value_or(0)};
        }
        if (Field(json, "shell_instance")) {
            request.directory = DecodeDirectory(json);
            if (!request.directory) {
                error = "Invalid shell directory report";
                return std::nullopt;
            }
        }
        const auto report = Field(json, "report");
        if (report && !report->empty()) {
            request.event = DecodeEvent(json, *report);
            if (!request.event) {
                error = "Invalid async command report";
                return std::nullopt;
            }
        }
    }
    return request;
}

std::string EncodeAuthenticationRequest(
    std::string_view clientId,
    std::string_view token,
    std::string_view hostName) {
    std::string json = "{";
    AddField(json, "type", "auth");
    AddField(json, "token", token);
    if (!hostName.empty()) AddField(json, "host_name", hostName);
    AddField(json, "id", clientId);
    return json + '}';
}

std::string EncodeHeartbeatRequest(
    std::string_view clientId,
    const std::optional<AsyncCommandEvent>& event,
    const std::optional<AsyncShellDirectory>& directory) {
    std::string json = "{";
    AddField(json, "type", "heartbeat");
    AddField(json, "protocol", kProtocol);
    AddField(json, "id", clientId);
    if (directory && !directory->instanceId.empty()) {
        AddField(json, "shell_instance", directory->instanceId);
        AddField(
            json,
            "shell_generation",
            std::to_string(directory->generation));
        if (!directory->workingDirectory.empty()) {
            AddField(
                json,
                "working_directory",
                directory->workingDirectory);
        }
    }
    if (directory && directory->commandProgress) {
        const auto& progress = *directory->commandProgress;
        AddField(json, "progress_job", progress.taskId);
        AddField(json, "input_received", std::to_string(progress.receivedInput));
        AddField(json, "input_applied", std::to_string(progress.appliedInput));
        if (progress.idlePrompt != 0) {
            AddField(json, "idle_prompt", std::to_string(progress.idlePrompt));
        }
    }
    if (event) {
        EncodeEvent(json, *event);
    }
    return json + '}';
}

std::optional<ResponseStatus> DecodeResponseStatus(
    const std::string& json) {
    const auto status = Field(json, "status");
    if (!status) {
        return std::nullopt;
    }
    if (*status == "success") {
        return ResponseStatus::Success;
    }
    const auto message = Field(json, "msg");
    if (message &&
        message->find(kReauthenticationMessage) != std::string::npos) {
        return ResponseStatus::Reauthenticate;
    }
    return ResponseStatus::Error;
}

std::optional<HeartbeatResponse> DecodeHeartbeatResponse(
    const std::string& json) {
    const auto status = DecodeResponseStatus(json);
    if (!status) {
        return std::nullopt;
    }

    HeartbeatResponse response;
    response.status = *status;
    if (*status != ResponseStatus::Success) {
        return response;
    }

    if (const auto field = Field(json, "terminal_size")) {
        const auto packed = ParseNumber(*field);
        if (!packed) return std::nullopt;
        response.terminal = TerminalSize::Decode(*packed);
        if (!response.terminal) return std::nullopt;
    }
    const auto ackId = Field(json, "ack_id");
    const auto ackSequence = Field(json, "ack_sequence");
    if (ackId || ackSequence) {
        const auto sequence = ackSequence
            ? ParsePositiveNumber(*ackSequence)
            : std::nullopt;
        if (!ackId || !ValidTaskId(*ackId) || !sequence) {
            return std::nullopt;
        }
        response.acknowledgment =
            AsyncCommandAcknowledgment{std::move(*ackId), *sequence};
    }

    const auto task = Field(json, "task");
    if (!task) {
        return std::nullopt;
    }
    if (*task == "command") {
        response.offer = DecodeOffer(json);
        if (!response.offer) {
            return std::nullopt;
        }
    }
    return response;
}

std::string EncodeAuthenticationResponse(bool authenticated) {
    return authenticated
        ? "{\"status\":\"success\",\"msg\":\"Authenticated\"}"
        : "{\"status\":\"failed\",\"msg\":\"Invalid token\"}";
}

std::string EncodeHeartbeatResponse(
    const std::optional<AsyncCommandAcknowledgment>& acknowledgment,
    const std::optional<AsyncCommandOffer>& offer,
    std::optional<TerminalSize> terminal) {
    std::string json = "{";
    AddField(json, "status", "success");
    if (terminal) AddField(json, "terminal_size", std::to_string(terminal->Packed()));
    if (acknowledgment) {
        AddField(json, "ack_id", acknowledgment->taskId);
        AddField(json, "ack_sequence",
            std::to_string(acknowledgment->sequence));
    }
    AddField(json, "task", offer ? "command" : "none");
    if (offer) {
        AddField(json, "job_id", offer->id);
        AddField(json, "command", offer->command);
        AddField(json, "code_page", std::to_string(static_cast<std::uint32_t>(offer->codePage)));
        if (offer->timeoutSeconds) {
            AddField(json, "timeout_seconds",
                std::to_string(*offer->timeoutSeconds));
        }
        if (offer->cancelRequested) {
            AddField(json, "cancel", "1");
        }
        if (offer->input) {
            AddField(json, "input_id", std::to_string(offer->input->id));
            AddField(json, "input_text", offer->input->text);
            if (offer->input->idlePrompt != 0) {
                AddField(json, "input_idle_prompt", std::to_string(offer->input->idlePrompt));
            }
        }
    }
    return json + '}';
}

std::string EncodeError(std::string_view message) {
    std::string json = "{";
    AddField(json, "status", "error");
    AddField(json, "msg", message);
    return json + '}';
}

std::string EncodeReauthenticate() {
    return EncodeError(kReauthenticationMessage);
}

}  // namespace async_command_protocol
