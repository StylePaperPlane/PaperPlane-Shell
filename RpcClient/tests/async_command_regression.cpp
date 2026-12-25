#include <atomic>
#include <Windows.h>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

#include "async_command_executor.h"
#include "async_command_protocol.h"
#include "api_resolver.h"
#include "command_registry.h"
#include "command_task.h"
#include "console_command.h"
#include "console_renderer.h"
#include "client_directory.h"
#include "client_state.h"
#include "internal/pipe_protocol.h"
#include "pipe_client.h"
#include "pipe_server.h"
#include "internal/command_control.h"
#include "rpc_server_core.h"
#include "shell_protocol.h"
#include "shell_stream_decoder.h"
#include "transport_crypto.h"
#include "wire_json.h"

using namespace std::chrono_literals;
namespace protocol = async_command_protocol;

// Core and both IPC adapters must share one definition of the public contract.
static_assert(std::is_base_of_v<ServerControl, RpcServerCore>);
static_assert(std::is_base_of_v<ServerControl, server_ipc::PipeClient>);
static_assert(std::is_constructible_v<server_ipc::PipeServer, RpcServerCore&>);

namespace {

void Check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

template <typename Predicate>
bool WaitFor(Predicate predicate, std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        if (predicate()) {
            return true;
        }
        std::this_thread::sleep_for(10ms);
    }
    return predicate();
}

std::optional<AsyncCommandEvent> WaitForCompletion(
    CommandTask& task,
    std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        const auto event = task.PendingEvent();
        if (event && event->completion) {
            return event;
        }
        if (event) {
            task.Acknowledge({event->taskId, event->sequence});
        }
        std::this_thread::sleep_for(10ms);
    }
    return std::nullopt;
}

class FakeExecutor final : public AsyncCommandExecutor {
public:
    AsyncShellDirectory ShellDirectory() const override {
        return {1, "fake-shell", "C:\\Work"};
    }

    AsyncCommandCompletion Run(
        const AsyncCommandInvocation& invocation,
        std::stop_token stop,
        const AsyncCommandOutput& onOutput,
        const AsyncCommandInputProvider& takeInput) override {
        onOutput("first-");
        if (invocation.command == "quick") {
            onOutput("second");
            return {"succeeded", 7};
        }
        if (invocation.command == "input") {
            onOutput("ready");
            while (!stop.stop_requested()) {
                if (auto input = takeInput()) {
                    inputValue = input->text;
                    ++inputCount;
                    onOutput("got:" + input->text);
                    return {"succeeded", 0};
                }
                std::this_thread::sleep_for(10ms);
            }
            return {"cancelled", std::nullopt};
        }
        while (!stop.stop_requested()) {
            std::this_thread::sleep_for(10ms);
        }
        return {"cancelled", std::nullopt};
    }

    std::atomic<int> inputCount{0};
    std::string inputValue;
};

void CheckClientIdentity() {
    const std::string id = "74bec1c1-38a8-485a-81df-4d9b009407af";
    std::string_view error;
    const auto request = protocol::DecodeRequest(
        protocol::EncodeAuthenticationRequest(id, "token", "工作站"), error);
    Check(request && request->hostName == "工作站" && request->clientId == id,
        "client identity in auth");

    ClientDirectory clients;
    const auto first = clients.Register(id, request->hostName, "127.0.0.1");
    first.client->ApplyShellDirectory({1, "shell", "C:\\Work"});
    const auto second = clients.Register(id, request->hostName, "::1");
    Check(first.client == second.previous && !first.client->isAuthenticated &&
            clients.Snapshot().size() == 1 &&
            second.client->sessionIndex != first.client->sessionIndex &&
            second.client->ShellDirectory().instanceId.empty(),
        "fresh session for one installation");

    server_ipc::wire::Writer data;
    server_ipc::wire::Encode(data, SnapshotClient(*second.client));
    server_ipc::wire::Reader reader(data.bytes);
    const auto view = server_ipc::wire::Client(reader);
    reader.End();
    Check(view.id == id && view.hostName == request->hostName &&
            view.ipAddress == "::1",
        "client snapshot");

    const auto expired =
        clients.RemoveTimedOut(second.client->lastActiveTime + 100, 50);
    Check(expired.size() == 1 && !clients.Find(id), "device timed out");
    const auto reconnect = clients.Register(id, request->hostName, "127.0.0.1");
    Check(reconnect.client->id == id && clients.Snapshot().size() == 1,
        "reconnect after timeout");
    clients.Register(
        "b7176817-5325-4816-8c0e-33ce55a56c84",
        request->hostName,
        "127.0.0.1");
    Check(clients.Snapshot().size() == 2,
        "different identities with identical host name and address");

    CommandRegistry commands;
    Check(commands.Submit(id, {"one", "ver", std::nullopt}),
        "task before reconnect");
    commands.Reset(id);
    Check(!commands.Poll(id, {}).offer && !commands.Status(id),
        "no previous session task after reconnect");
}

void CheckProtocol() {
    const AsyncCommandEvent output{
        "task-1",
        2,
        AsyncCommandEventKind::Output,
        "quoted \"text\"\nsecond line",
        std::nullopt,
        true};
    std::string_view error;
    const auto request = protocol::DecodeRequest(
        protocol::EncodeHeartbeatRequest("report", output),
        error);
    Check(request &&
            request->clientId == "report" &&
            request->asyncCommandsSupported &&
            request->event &&
            request->event->output == output.output &&
            request->event->truncated,
        "heartbeat output round trip");

    const AsyncCommandOffer offer{
        "task-1",
        "echo \"quoted\"",
        7,
        false,
        AsyncCommandInput{3, std::string(kAsyncCommandInterruptInput), 9},
        ShellCodePage::Gbk};
    const auto response = protocol::DecodeHeartbeatResponse(
        protocol::EncodeHeartbeatResponse(
            AsyncCommandAcknowledgment{"task-1", 2},
            offer));
    Check(response &&
            response->acknowledgment &&
            response->acknowledgment->sequence == 2 &&
            response->offer &&
            response->offer->command == offer.command &&
            response->offer->codePage == ShellCodePage::Gbk &&
            response->offer->input &&
            response->offer->input->text == offer.input->text &&
            response->offer->input->idlePrompt == 9,
        "offer round trip");
    const auto legacy = protocol::DecodeHeartbeatResponse(
        R"({"status":"success","task":"command","job_id":"old","command":"ver"})");
    Check(legacy && legacy->offer && legacy->offer->codePage == ShellCodePage::Utf8,
        "missing code page defaults to UTF-8");
    Check(!protocol::DecodeHeartbeatResponse(
        R"({"status":"success","task":"command","job_id":"bad","command":"ver","code_page":"1252"})"),
        "unsupported code page rejected");

    const auto sized = protocol::DecodeHeartbeatResponse(
        protocol::EncodeHeartbeatResponse(
            std::nullopt,
            std::nullopt,
            TerminalSize{120, 32}));
    Check(sized && sized->terminal == TerminalSize{120, 32},
        "terminal size round trip");
    Check(!TerminalSize::Decode(0) && !TerminalSize::Decode(0xffffffff),
        "invalid terminal sizes rejected");

    const AsyncShellDirectory directory{
        7,
        "shell-instance-7",
        "C:\\Work\\Output",
        AsyncCommandProgress{"task-1", 3, 2, 9}};
    const auto statefulRequest = protocol::DecodeRequest(
        protocol::EncodeHeartbeatRequest(
            "report",
            std::nullopt,
            directory),
        error);
    Check(statefulRequest &&
            statefulRequest->directory &&
            statefulRequest->directory->generation == 7 &&
            statefulRequest->directory->instanceId ==
                directory.instanceId &&
            statefulRequest->directory->workingDirectory ==
                directory.workingDirectory &&
            statefulRequest->commandProgress &&
            statefulRequest->commandProgress->receivedInput == 3 &&
            statefulRequest->commandProgress->appliedInput == 2 &&
            statefulRequest->commandProgress->idlePrompt == 9,
        "shell directory heartbeat round trip");

    const auto malformed = protocol::DecodeRequest(
        R"({"type":"heartbeat","id":"client","protocol":"async-command-v2","task_id":"job","sequence":"2","report":"output"})",
        error);
    Check(!malformed, "output report without output must fail");
}

void CheckMandatoryEncryption() {
    const std::string plain = R"({"status":"success","task":"none"})";
    std::string decoded;
    Check(!transportcrypto::DecodeTransportMessage(plain, decoded),
        "plaintext RPC payload must be rejected");

    const std::string envelope =
        transportcrypto::EncodeTransportMessage(plain);
    Check(!envelope.empty(), "RPC payload must encrypt");
    Check(transportcrypto::DecodeTransportMessage(envelope, decoded) &&
            decoded == plain,
        "encrypted RPC payload round trip");

    std::string nonce;
    std::string payload;
    Check(wire_json::ExtractJsonStringField(envelope, "nonce", nonce) &&
            wire_json::ExtractJsonStringField(envelope, "payload", payload),
        "encrypted envelope fields");
    const std::string unauthenticated =
        "{\"nonce\":\"" + nonce +
        "\",\"payload\":\"" + payload + "\"}";
    Check(!transportcrypto::DecodeTransportMessage(unauthenticated, decoded),
        "envelope without version and MAC must be rejected");

    std::string tampered = envelope;
    const auto mac = tampered.rfind("\"mac\"");
    Check(mac != std::string::npos, "encrypted envelope MAC");
    const auto value = tampered.find('"', mac + 5);
    Check(value != std::string::npos && value + 1 < tampered.size(),
        "encrypted envelope MAC value");
    tampered[value + 1] = tampered[value + 1] == '0' ? '1' : '0';
    Check(!transportcrypto::DecodeTransportMessage(tampered, decoded),
        "tampered RPC envelope must be rejected");
}

void CheckShellProtocol() {
    const std::string prompt =
        CreateShellPromptToken(1234);
    const std::string command =
        BuildShellCommandLine("echo hello", prompt);
    Check(command.find("echo hello & prompt ") != std::string::npos,
        "shell command resets prompt");

    const std::string directoryCommand =
        BuildShellDirectoryReadyCommand(
            "C:\\Temp\\probe.txt",
            prompt);
    Check(directoryCommand.find(
              "cd > \"C:\\Temp\\probe.txt\"") != std::string::npos &&
            directoryCommand.find("& prompt ") != std::string::npos,
        "shell directory probe has its own synchronization prompt");

    const std::string marker = BuildShellMarker("task-9");
    const std::string output =
        "hello\r\n" + marker + ":7\r\nnext";
    const auto completion =
        ParseShellCompletionLine(output, marker);
    Check(completion &&
            completion->markerPosition == 7 &&
            completion->exitCode == 7 &&
            completion->consumed ==
                output.find("\r\nnext") + 2,
        "shell completion parsing");

    Check(PendingShellTokenPrefixLength(
              "text" + prompt.substr(0, 5),
              prompt) == 5,
        "partial prompt prefix");
}

void CheckShellStreamDecoder() {
    const wchar_t text[] = L"已启用";
    const int bytesLength = WideCharToMultiByte(
        CP_UTF8,
        0,
        text,
        -1,
        nullptr,
        0,
        nullptr,
        nullptr);
    Check(bytesLength > 1, "UTF-8 text encoding");
    std::string encoded(static_cast<std::size_t>(bytesLength), '\0');
    Check(WideCharToMultiByte(
              CP_UTF8,
              0,
              text,
              -1,
              encoded.data(),
              bytesLength,
              nullptr,
              nullptr) == bytesLength,
        "UTF-8 text round trip");
    encoded.pop_back();

    ShellStreamDecoder decoder;
    std::string actual;
    const AsyncCommandOutput collect = [&](std::string_view output) {
        actual.append(output);
    };
    Check(decoder.Append(
              std::string_view(encoded).substr(0, encoded.size() - 1),
              collect),
        "partial UTF-8 stream decode");
    Check(decoder.Append(
              std::string_view(encoded).substr(encoded.size() - 1),
              collect),
        "UTF-8 stream completion chunk");
    Check(decoder.Complete(collect), "UTF-8 stream completion");
    Check(actual == encoded, "UTF-8 character at chunk tail");

    const std::string gbk = "  \xd6\xd0\xce\xc4  \r\n\r\n";
    for (std::size_t split = 0; split <= gbk.size(); ++split) {
        ShellStreamDecoder splitDecoder(ShellCodePage::Gbk);
        actual.clear();
        Check(splitDecoder.Append(std::string_view(gbk).substr(0, split), collect) &&
              splitDecoder.Append(std::string_view(gbk).substr(split), collect) &&
              splitDecoder.Complete(collect) && actual == "  中文  \r\n\r\n",
            "GBK split and whitespace round trip");
    }
    ShellStreamDecoder incomplete(ShellCodePage::Gbk);
    Check(incomplete.Append("\xd6", collect) && !incomplete.Complete(collect),
        "incomplete GBK character rejected");
}

void CheckConsoleParser() {
    Check(server_console::SanitizeText("  a  \r\n\r\n\tb  ") ==
            "  a  \n\n\tb  ",
        "console output preserves spacing and line breaks");
    const auto select = ParseConsoleCommand("cmd 2", false);
    Check(select.kind == ConsoleCommandKind::SelectClient &&
            select.target == "2",
        "console select");

    const auto send =
        ParseConsoleCommand("send task-1 hello world", true);
    Check(send.kind == ConsoleCommandKind::SendInput &&
            send.taskId == "task-1" &&
            send.input == "hello world",
        "console send");

    const auto timed =
        ParseConsoleCommand("--timeout 5 ping 127.0.0.1", true);
    Check(timed.kind == ConsoleCommandKind::RunCommand &&
            timed.timeoutSeconds == 5 &&
            timed.command == "ping 127.0.0.1",
        "console timeout command");

    const auto invalid =
        ParseConsoleCommand("--timeout nope ping", true);
    Check(invalid.kind == ConsoleCommandKind::Invalid,
        "console invalid timeout");

    const auto nestedInput =
        ParseConsoleCommand("whoami", true, true);
    Check(nestedInput.kind == ConsoleCommandKind::RunCommand &&
            nestedInput.command == "whoami",
        "active task forwards plain input");

    const auto nestedExit =
        ParseConsoleCommand("exit", true, true);
    Check(nestedExit.kind == ConsoleCommandKind::RunCommand &&
            nestedExit.command == "exit",
        "active task forwards shell exit");

    const auto leave =
        ParseConsoleCommand("leave", true, true);
    Check(leave.kind == ConsoleCommandKind::LeaveClient,
        "leave detaches while task is active");

    // Interactive shell classification belongs to the client dialect adapter.
    // Its behavior is covered by shell_session_regression, including real shells.
}

void CheckTaskAckReplay() {
    FakeExecutor executor;
    CommandTask task(executor);
    task.Offer({"quick", "quick"});

    auto event = task.PendingEvent();
    Check(event &&
            event->kind == AsyncCommandEventKind::Accepted &&
            event->sequence == 1,
        "accepted event");
    const auto accepted = *event;
    Check(task.PendingEvent()->sequence == accepted.sequence,
        "accepted replay before ack");
    task.Acknowledge({accepted.taskId, accepted.sequence});

    Check(WaitFor(
              [&] {
                  const auto pending = task.PendingEvent();
                  return pending &&
                      pending->kind == AsyncCommandEventKind::Output;
              },
              2s),
        "output event");
    event = task.PendingEvent();
    const auto outputSequence = event->sequence;
    Check(task.PendingEvent()->sequence == outputSequence,
        "output replay before ack");
    task.Acknowledge({event->taskId, event->sequence});

    Check(WaitFor(
              [&] {
                  const auto pending = task.PendingEvent();
                  return pending &&
                      pending->kind == AsyncCommandEventKind::Completed;
              },
              2s),
        "completed event");
    event = task.PendingEvent();
    Check(event->completion && event->completion->exitCode == 7,
        "completion exit code");
    task.Acknowledge({event->taskId, event->sequence});
    Check(!task.PendingEvent(), "task reset after completed ack");
}

void CheckInputIdempotence() {
    FakeExecutor executor;
    CommandTask task(executor);
    task.Offer({"input-task", "input"});
    auto accepted = task.PendingEvent();
    task.Acknowledge({accepted->taskId, accepted->sequence});

    const AsyncCommandInput input{5, "hello"};
    task.Offer({"input-task", "input", std::nullopt, false, input});
    task.Offer({"input-task", "input", std::nullopt, false, input});
    Check(WaitFor(
              [&] {
                  return executor.inputCount.load() == 1;
              },
              2s),
        "duplicate input delivered once");
    Check(executor.inputValue == "hello", "input value");

    auto completed = WaitForCompletion(task, 2s);
    Check(completed.has_value(), "input task completion");
    task.Acknowledge({completed->taskId, completed->sequence});
}

void CheckSessionReset() {
    FakeExecutor executor;
    CommandTask task(executor);
    task.Offer({"stale", "hold"});
    const auto accepted = task.PendingEvent();
    Check(accepted && accepted->taskId == "stale",
        "stale task accepted");
    task.Acknowledge({accepted->taskId, accepted->sequence});

    task.Reset();
    Check(!task.HasActiveTask(), "session reset clears stale task");

    task.Offer({"fresh", "quick"});
    const auto completed = WaitForCompletion(task, 2s);
    Check(completed &&
            completed->taskId == "fresh" &&
            completed->completion &&
            completed->completion->exitCode == 7,
        "new task accepted after session reset");
}

void CheckExplicitCancellation() {
    FakeExecutor executor;
    CommandTask task(executor);
    task.Offer({"interrupt", "input"});
    const auto accepted = task.PendingEvent();
    Check(accepted && accepted->kind == AsyncCommandEventKind::Accepted,
        "interrupt task accepted");
    task.Acknowledge({accepted->taskId, accepted->sequence});

    task.Offer({"interrupt", "input", std::nullopt, true, std::nullopt});
    task.Offer({"interrupt", "input", std::nullopt, true, std::nullopt});
    const auto completed = WaitForCompletion(task, 2s);
    Check(completed && completed->completion->outcome == "cancelled",
        "explicit cancel ends the task");
    Check(executor.inputCount.load() == 0, "cancel is not delivered as interactive input");
    task.Acknowledge({completed->taskId, completed->sequence});
}

void CheckRegistry() {
    CommandRegistry registry;
    Check(registry.Submit("client", {"task", "dir", std::nullopt}),
        "submit registry task");
    Check(registry.Poll(
              "client",
              AsyncCommandEvent{"task", 1, AsyncCommandEventKind::Accepted})
              .report == CommandReportDisposition::Applied,
        "registry accepted");
    Check(registry.Poll(
              "client",
              AsyncCommandEvent{
                  "task", 2, AsyncCommandEventKind::Output, "abc"})
              .report == CommandReportDisposition::Applied,
        "registry output");
    Check(registry.Poll(
              "client",
              AsyncCommandEvent{
                  "task", 2, AsyncCommandEventKind::Output, "abc"})
              .report == CommandReportDisposition::Duplicate,
        "registry duplicate");
    Check(registry.Poll(
              "client",
              AsyncCommandEvent{"task", 4, AsyncCommandEventKind::Output})
              .report == CommandReportDisposition::Invalid,
        "registry sequence gap");

    Check(registry.SendInput("client", "task", "answer"),
        "registry input");
    const auto pending = registry.Poll("client", std::nullopt);
    Check(pending.offer &&
            pending.offer->input &&
            pending.offer->input->text == "answer",
        "registry input replay");

    const AsyncCommandCompletion completion{"succeeded", 0};
    Check(registry.Poll(
              "client",
              AsyncCommandEvent{
                  "task",
                  3,
                  AsyncCommandEventKind::Completed,
                  {},
                  completion})
              .report == CommandReportDisposition::Applied,
        "registry completed");
    const auto status = registry.Status("client");
    Check(status &&
            status->phase == "completed" &&
            status->command == "dir",
        "registry final status");
}

void CheckSessionDirectoryState() {
    ClientState state;
    Check(state.ApplyShellDirectory(
              {1, "shell-one", "C:\\Work"}),
        "initial shell directory accepted");

    Check(!state.ApplyShellDirectory(
              {0, "shell-one", "C:\\Ignored"}),
        "generation zero rejected");
    Check(!state.ApplyShellDirectory(
              {1, "shell-two", "C:\\Stale"}),
        "different instance with same generation rejected");
    Check(state.ShellDirectory().workingDirectory == "C:\\Work",
        "stale instance did not overwrite directory");

    Check(state.ApplyShellDirectory(
              {1, "shell-one", "C:\\Work\\Next"}),
        "same shell instance updates directory");
    Check(state.ApplyShellDirectory(
              {2, "shell-two", "C:\\Restarted"}),
        "higher shell generation accepted");
    Check(!state.ApplyShellDirectory(
              {1, "shell-one", "C:\\Late"}),
        "late previous generation rejected");
    Check(state.ShellDirectory().workingDirectory == "C:\\Restarted",
        "new shell directory retained");

    Check(state.ApplyShellDirectory(
              {2, "shell-two", {}}),
        "current shell can explicitly invalidate its directory");
    Check(state.ShellDirectory().workingDirectory.empty(),
        "invalidated directory is reported as unknown");
}

void CheckPromptRendering() {
    ServerClientSnapshot client;
    client.id = "DESKTOP-TEST_1234";
    client.authenticated = true;
    client.asyncCommandsReady = true;

    const auto unknown = server_console::FormatShellPrompt(client);
    Check(unknown.find(
              "\x1b[93m(DESKTOP-TEST_1234)\x1b[0m "
              "\x1b[92m路径未知>\x1b[0m") != std::string::npos &&
            unknown.find("\x1b[92m") != std::string::npos &&
            unknown.find("\x1b[0m") != std::string::npos,
        "unknown directory uses colored explicit unknown prompt");

    client.shellDirectory = {
        2,
        "shell-two",
        "C:\\Windows>"};
    const auto known = server_console::FormatShellPrompt(client);
    Check(known.find(
              "\x1b[93m(DESKTOP-TEST_1234)\x1b[0m "
              "\x1b[92mC:\\Windows>>\x1b[0m") != std::string::npos,
        "directory text is data, not inferred prompt input");

    client.authenticated = false;
    Check(server_console::FormatShellPrompt(client).find("路径未知>") !=
            std::string::npos,
        "offline session invalidates displayed directory");
}

}  // namespace

int main() {
    Check(rpc::api::Initialize(), "API resolver initialization failed");
    CheckMandatoryEncryption();
    CheckShellProtocol();
    CheckShellStreamDecoder();
    CheckConsoleParser();
    CheckProtocol();
    CheckClientIdentity();
    CheckSessionDirectoryState();
    CheckPromptRendering();
    CheckTaskAckReplay();
    CheckInputIdempotence();
    CheckSessionReset();
    CheckExplicitCancellation();
    CheckRegistry();
    std::cout << "PASS: mandatory wire encryption, shell protocol, stream decoder, "
                 "console parser, prompt rendering, "
                 "session directory generations, "
                 "async command protocol, ACK replay, input idempotence, "
                 "session reset, explicit cancellation, "
                 "registry sequencing, and completion.\n";
}
