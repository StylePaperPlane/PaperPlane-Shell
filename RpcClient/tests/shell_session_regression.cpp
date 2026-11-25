#include <Windows.h>

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "console_input.h"
#include "console_command.h"
#include "command_registry.h"
#include "internal/command_control.h"
#include "internal/shell_dialect.h"
#include "shell_protocol.h"
#include "shell_session_manager.h"

namespace {

const std::string root = CreateShellPromptToken(GetCurrentProcessId());

void Check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// A simulated shell evaluates the prompt-setting expression returned by the
// dialect adapter. This does not assume the manager's private frame numbering.
std::string PromptFromLaunch(const std::string& command) {
    const auto begin = command.find(root.substr(0, root.size() - 1));
    Check(begin != std::string::npos, "launch sets a private prompt");
    const auto end = command.find_first_of("$'", begin);
    Check(end != std::string::npos, "launch constructs prompt at execution time");
    return command.substr(begin, end - begin) + ">";
}

ShellSessionOutput Prompt(ShellSessionManager& sessions, std::string token) {
    return sessions.Consume(token);
}

ShellSessionInput Interrupt(ShellSessionManager& sessions, std::uint32_t idlePrompt = 0) {
    return sessions.ApplyInput({0, std::string(kAsyncCommandInterruptInput), idlePrompt});
}

void CheckStateMachine() {
    ShellSessionManager sessions(root);
    Check(Interrupt(sessions).kind == ShellInputKind::Ignore,
        "root idle interrupt is handled by host navigation");
    sessions.Submit("ping -t 127.0.0.1");
    Check(Interrupt(sessions).kind == ShellInputKind::Interrupt,
        "running root command gets foreground interrupt");
    Check(Interrupt(sessions).kind == ShellInputKind::Ignore,
        "duplicate interrupt waits for acknowledgment");
    std::string spoof = "PS C:\\Fake>";
    Check(!sessions.Consume(spoof).readyDepth,
        "ordinary output cannot spoof readiness");
    Check(Prompt(sessions, root).readyDepth == 0,
        "interrupted command returns to root shell");

    std::vector<std::string> prompts{root};
    for (const char* command : {"cmd /d /k", "powershell -NoProfile", "pwsh", "cmd"}) {
        const auto input = sessions.Submit(command);
        Check(input.kind == ShellInputKind::Line, "launch is a line");
        prompts.push_back(PromptFromLaunch(input.text));
        Check(input.text.find(prompts.back()) == std::string::npos,
            "input echo cannot produce a complete handshake");
        Check(Interrupt(sessions).kind == ShellInputKind::Interrupt,
            "startup is foreground work until the child acknowledges");
        Check(Interrupt(sessions).kind == ShellInputKind::Ignore,
            "repeat startup interruption waits for acknowledgment");
        Check(Prompt(sessions, prompts.back()).readyDepth == prompts.size() - 1,
            "child handshake commits new active shell");
    }

    sessions.Submit("Start-Sleep -Seconds 30");
    Check(sessions.Submit("powershell").text == "powershell",
        "program stdin is not interpreted as a shell launch");
    Check(Interrupt(sessions).kind == ShellInputKind::Interrupt,
        "nested foreground work is interrupted");
    Check(Prompt(sessions, prompts.back()).readyDepth == 4,
        "foreground interrupt preserves nested session");
    Check(Interrupt(sessions).kind == ShellInputKind::Ignore,
        "late foreground interrupt cannot exit an idle shell");

    while (prompts.size() > 1) {
        const auto idlePrompt = sessions.IdlePrompt();
        const auto input = Interrupt(sessions, idlePrompt);
        Check(input.kind == ShellInputKind::Line && input.text == "exit",
            "idle interrupt exits exactly one shell");
        Check(Interrupt(sessions, idlePrompt).kind == ShellInputKind::Ignore,
            "repeated interrupt cannot consume parent shell");
        prompts.pop_back();
        Check(Prompt(sessions, prompts.back()).readyDepth == prompts.size() - 1,
            "parent prompt confirms one-level return");
        Check(Interrupt(sessions, idlePrompt).kind == ShellInputKind::Ignore,
            "delay cannot turn old idle exit into exit from the parent");
    }

    auto failed = sessions.Submit("pwsh");
    Check(failed.text != "pwsh", "interactive launch is managed");
    Check(Prompt(sessions, root).readyDepth == 0,
        "failed child launch reconciles to parent");
    const auto child = PromptFromLaunch(sessions.Submit("powershell").text);
    Prompt(sessions, child);
    sessions.Submit("exit");
    Check(Prompt(sessions, root).readyDepth == 0,
        "native exit reconciles stack from observed ancestor");

    for (std::size_t split = 1; split < child.size(); ++split) {
        ShellSessionManager fragmented(root);
        const auto token = PromptFromLaunch(fragmented.Submit("powershell").text);
        const auto actualSplit = (std::min)(split, token.size() - 1);
        std::string pending = "visible" + token.substr(0, actualSplit);
        auto output = fragmented.Consume(pending);
        Check(output.text == "visible" && !output.readyDepth,
            "partial token is withheld, visible output is streamed");
        pending += token.substr(actualSplit);
        output = fragmented.Consume(pending);
        Check(output.text.empty() && output.readyDepth == 1 && pending.empty(),
            "fragmented child handshake is consumed once");
    }
    std::cout << "PASS: session state, mixed nesting, repeated interrupts, failed launches, native exit, fragmented prompts\n";
}

void CheckDialects() {
    for (const char* command : {"cmd /c dir",
            "powershell -Command whoami", "powershell -File a.ps1", "pwsh -c 1",
            "pwsh -EncodedCommand AAAA", "cmd & whoami", "echo PS C:\\Fake>"}) {
        Check(!PrepareShellLaunch(command, ShellKind::Cmd, root),
            "scripts and compound commands remain foreground tasks");
    }
    const auto path = PrepareShellLaunch(
        "\"C:\\Program Files\\PowerShell\\7\\pwsh.exe\" -NoProfile",
        ShellKind::Cmd, root);
    Check(path && path->kind == ShellKind::PowerShell, "quoted executable path");
    const auto fromPS = PrepareShellLaunch("cmd /k", ShellKind::PowerShell, root);
    Check(fromPS && fromPS->command.find("'prompt $_") != std::string::npos &&
            fromPS->command.find("$_$P$G'") != std::string::npos,
        "PowerShell quoting preserves cmd prompt dollar expressions");
    Check(PrepareShellLaunch("cmd /d /k echo hello", ShellKind::Cmd, root).has_value(),
        "cmd with startup command is a managed shell");
    const auto fromPSPath = PrepareShellLaunch("& 'C:\\Program Files\\PowerShell\\7\\pwsh.exe'",
        ShellKind::WindowsPowerShell, root);
    Check(fromPSPath && fromPSPath->command.starts_with("& '"),
        "PowerShell call operator and quoted path");
    std::cout << "PASS: shell dialect grammar and parent-specific quoting\n";
}

void CheckCompletionFraming() {
    const auto marker = BuildShellMarker("check");
    const auto echo = BuildShellMarkerCommand(marker);
    Check(!ParseShellCompletionLine(echo + "\r\n", marker),
        "echoed marker command does not complete the task");
    const auto completion = ParseShellCompletionLine(echo + "\r\n" + marker + ":7\r\r\n", marker);
    Check(completion && completion->exitCode == 7U, "ConPTY trailing carriage returns preserve exit code");
    const auto withTitle = ParseShellCompletionLine(marker + ":7\r\x1b]0;cmd.exe\x07\n", marker);
    Check(withTitle && withTitle->exitCode == 7U, "ConPTY title updates preserve exit code");
    const auto withoutLf = ParseShellCompletionLine(marker + ":7:END\x1b[17;1H" + root, marker);
    Check(withoutLf && withoutLf->exitCode == 7U && withoutLf->consumed == marker.size() + 6,
        "a ConPTY cursor move can replace the newline before the prompt");
    const auto negative = ParseShellCompletionLine(marker + ":-1\r\n", marker);
    Check(negative && negative->exitCode == UINT32_MAX, "signed cmd exit code is preserved");
    std::cout << "PASS: task completion framing and exit code\n";
}

void CheckSequencedInput() {
    CommandRegistry registry;
    Check(registry.Submit("client", {"shell", "powershell", std::nullopt}),
        "submit shell task");
    const auto poll = [&](const AsyncCommandProgress& progress) {
        return *registry.Poll("client", std::nullopt, progress).offer;
    };
    const auto interrupt = [&] {
        Check(registry.SendInput("client", "shell", std::string(kAsyncCommandInterruptInput)),
            "interrupt queued");
    };
    poll({"shell", 0, 0, 1});
    Check(registry.SendInput("client", "shell", "Start-Sleep -Seconds 30"), "line queued");
    interrupt();
    auto offer = poll({"shell", 0, 0, 1});
    Check(offer.input && offer.input->id == 1 &&
        offer.input->text == "Start-Sleep -Seconds 30", "first heartbeat delivers earlier line");
    Check(poll({"other", 1, 1, 8}).input->id == 1, "foreign progress cannot ack input");
    Check(poll({"shell", 0, 0, 1}).input->id == 1, "replay before ack");
    offer = poll({"shell", 1, 0, 1});
    Check(offer.input && !offer.cancelRequested && offer.input->id == 2 &&
        offer.input->text == kAsyncCommandInterruptInput && offer.input->idlePrompt == 0,
        "keypress after queued line targets foreground only");
    Check(!poll({"shell", 2, 2, 2}).input, "queue drained by acknowledgment");
    interrupt();
    interrupt();
    offer = poll({"shell", 2, 2, 2});
    Check(offer.input && offer.input->id == 3 && offer.input->idlePrompt == 2,
        "keypress at confirmed idle prompt targets that prompt");
    offer = poll({"shell", 3, 3, 3});
    Check(offer.input && offer.input->id == 4 && offer.input->idlePrompt == 2,
        "queued interrupt cannot be reassigned to newer idle prompt");
    Check(registry.Cancel("client"), "explicit cancellation");
    offer = poll({"shell", 3, 3, 3});
    Check(offer.cancelRequested && !offer.input, "cancel is separate and clears queued input");
    Check(ParseConsoleCommand("exit", true, false).kind == ConsoleCommandKind::LeaveClient,
        "idle base shell exits to RPC client selection");
    Check(ParseConsoleCommand("exit", true, true).kind == ConsoleCommandKind::RunCommand,
        "nested native exit is forwarded as task input");
    std::cout << "PASS: independent sequenced interrupts and host command routing\n";
}

void CheckRedirectedInput() {
    HANDLE input = nullptr;
    HANDLE writer = nullptr;
    Check(CreatePipe(&input, &writer, nullptr, 0) != FALSE, "redirected input pipe");
    const std::string bytes = "partial\x03" "after\nlast";
    DWORD written = 0;
    Check(WriteFile(writer, bytes.data(), static_cast<DWORD>(bytes.size()),
        &written, nullptr) != FALSE, "seed redirected input");
    CloseHandle(writer);
    {
        ConsoleInput reader(input, GetStdHandle(STD_OUTPUT_HANDLE));
        std::string line;
        Check(reader.ReadLine(line) == ConsoleInputResult::Interrupt && line.empty(),
            "redirected Ctrl+C is an interrupt, not EOF");
        Check(reader.ReadLine(line) == ConsoleInputResult::Line && line == "after",
            "redirected input resumes after interrupt");
        Check(reader.ReadLine(line) == ConsoleInputResult::Line && line == "last",
            "final unterminated line is preserved");
        Check(reader.ReadLine(line) == ConsoleInputResult::End,
            "actual pipe closure is EOF");
    }
    CloseHandle(input);
    std::cout << "PASS: redirected input interrupts, resumed lines and actual EOF\n";
}

// Real, current-user ConPTY adapter. No RPC, impersonation, resolver or missing
// repository dependencies. It executes the production session manager/dialects.
class NativeShell {
public:
    NativeShell() : sessions(root) {
        HANDLE inputRead = nullptr;
        HANDLE outputWrite = nullptr;
        Check(CreatePipe(&inputRead, &input_, nullptr, 0) != FALSE, "ConPTY input pipe");
        Check(CreatePipe(&output_, &outputWrite, nullptr, 0) != FALSE, "ConPTY output pipe");
        const HRESULT created = CreatePseudoConsole({120, 32}, inputRead, outputWrite, 0, &console_);
        CloseHandle(inputRead);
        CloseHandle(outputWrite);
        Check(SUCCEEDED(created), "CreatePseudoConsole");
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        std::vector<unsigned char> storage(size);
        auto* attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        Check(InitializeProcThreadAttributeList(attributes, 1, 0, &size) != FALSE,
            "initialize process attributes");
        Check(UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
            console_, sizeof(console_), nullptr, nullptr) != FALSE, "ConPTY process attribute");
        STARTUPINFOEXW startup{};
        startup.StartupInfo.cb = sizeof(startup);
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.lpAttributeList = attributes;
        wchar_t command[] = L"cmd.exe /D /Q";
        PROCESS_INFORMATION process{};
        const BOOL launched = CreateProcessW(nullptr, command, nullptr, nullptr, FALSE,
            EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr, &startup.StartupInfo, &process);
        DeleteProcThreadAttributeList(attributes);
        Check(launched != FALSE, "launch current-user cmd");
        process_ = process.hProcess;
        CloseHandle(process.hThread);
        Write(BuildShellPromptCommand(root) + "\r\n");
        WaitReady(0);
    }

    ~NativeShell() {
        if (process_) {
            TerminateProcess(process_, 0);
            WaitForSingleObject(process_, 2000);
            CloseHandle(process_);
        }
        // Drain concurrently with ConPTY shutdown to avoid pipe backpressure.
        std::thread drain([this] {
            char bytes[4096];
            DWORD count = 0;
            while (ReadFile(output_, bytes, sizeof(bytes), &count, nullptr) && count) {}
        });
        ClosePseudoConsole(console_);
        CloseHandle(input_);
        drain.join();
        CloseHandle(output_);
    }

    void Submit(std::string_view command) { Dispatch(sessions.Submit(command)); }
    void Interrupt() { Dispatch(::Interrupt(sessions, sessions.IdlePrompt())); }

    void WaitReady(std::size_t depth) {
        const auto deadline = GetTickCount64() + 15000;
        while (GetTickCount64() < deadline) {
            Pump();
            if (ready_ == depth) {
                ready_.reset();
                return;
            }
            if (WaitForSingleObject(process_, 0) == WAIT_OBJECT_0) break;
            Sleep(10);
        }
        std::cerr << "ConPTY output: " << visible_ << "\nPending: " << pending_ << '\n';
        throw std::runtime_error("native shell did not acknowledge expected depth " + std::to_string(depth));
    }

    void RunAndInterrupt(const char* command, std::size_t depth, bool cmd = false) {
        Submit(command);
        const auto until = GetTickCount64() + 350;
        while (GetTickCount64() < until) { Pump(); Sleep(10); }
        Interrupt();
        WaitReady(depth);
        const auto before = visible_.size();
        Submit(cmd ? "echo SESSION_%OS%" : "'SESSION_' + (1+1)");
        WaitReady(depth);
        Check(visible_.find(cmd ? "SESSION_Windows_NT" : "SESSION_2", before) != std::string::npos,
            "shell remains usable after foreground interrupt");
    }

    ShellSessionManager sessions;

private:
    void Dispatch(const ShellSessionInput& action) {
        ready_.reset();
        if (action.kind == ShellInputKind::Line) Write(action.text + "\r\n");
        if (action.kind == ShellInputKind::Interrupt) Write("\x03");
    }

    void Write(std::string_view bytes) {
        DWORD written = 0;
        Check(WriteFile(input_, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) != FALSE &&
            written == bytes.size(), "write ConPTY input");
    }

    void Pump() {
        DWORD available = 0;
        Check(PeekNamedPipe(output_, nullptr, 0, nullptr, &available, nullptr) != FALSE,
            "peek ConPTY output");
        if (available) {
            std::string bytes(available, '\0');
            DWORD read = 0;
            Check(ReadFile(output_, bytes.data(), available, &read, nullptr) != FALSE,
                "read ConPTY output");
            pending_.append(bytes, 0, read);
        }
        auto output = sessions.Consume(pending_);
        visible_ += output.text;
        if (output.readyDepth) ready_ = output.readyDepth;
    }

    HANDLE input_ = nullptr;
    HANDLE output_ = nullptr;
    HANDLE process_ = nullptr;
    HPCON console_ = nullptr;
    std::optional<std::size_t> ready_;
    std::string pending_;
    std::string visible_;
};

void CheckNativeShells() {
    NativeShell shell;
    shell.RunAndInterrupt("ping -t 127.0.0.1", 0, true);
    shell.Submit("cmd /d /k echo STARTUP_%OS%");
    shell.WaitReady(1);
    shell.Interrupt();
    shell.WaitReady(0);
    shell.Submit("powershell -NoProfile");
    shell.WaitReady(1);
    shell.RunAndInterrupt("Start-Sleep -Seconds 30", 1);
    shell.Submit("cmd /d /k");
    shell.WaitReady(2);
    shell.RunAndInterrupt("ping -t 127.0.0.1", 2, true);
    shell.Interrupt();
    shell.WaitReady(1);
    shell.Interrupt();
    shell.WaitReady(0);
    std::cout << "PASS: real ConPTY cmd -> powershell -> cmd, foreground interrupts and one-level exits\n";

    wchar_t pwsh[MAX_PATH]{};
    if (SearchPathW(nullptr, L"pwsh.exe", nullptr, MAX_PATH, pwsh, nullptr)) {
        shell.Submit("pwsh -NoProfile");
        shell.WaitReady(1);
        shell.RunAndInterrupt("Start-Sleep -Seconds 30", 1);
        shell.Submit("powershell -NoProfile");
        shell.WaitReady(2);
        shell.Interrupt();
        shell.WaitReady(1);
        shell.Interrupt();
        shell.WaitReady(0);
        std::cout << "PASS: real ConPTY pwsh -> powershell, interrupt and return\n";
    } else {
        std::cout << "SKIP: native pwsh (not installed); dialect and state coverage passed\n";
    }
}

void PutKey(HANDLE input, WORD code, wchar_t ch = 0, DWORD modifiers = 0) {
    INPUT_RECORD record{};
    record.EventType = KEY_EVENT;
    const auto scan = static_cast<WORD>(MapVirtualKeyW(code, MAPVK_VK_TO_VSC));
    record.Event.KeyEvent = {TRUE, 1, code, scan, {ch}, modifiers};
    DWORD written = 0;
    Check(WriteConsoleInputW(input, &record, 1, &written) != FALSE, "inject native key");
}

void PutEmoji(HANDLE input) {
    INPUT_RECORD records[2]{};
    records[0].EventType = records[1].EventType = KEY_EVENT;
    records[0].Event.KeyEvent = {TRUE, 1, VK_PACKET, 0, {static_cast<wchar_t>(0xd83d)}, 0};
    records[1].Event.KeyEvent = {TRUE, 1, VK_PACKET, 0, {static_cast<wchar_t>(0xde00)}, 0};
    DWORD written = 0;
    Check(WriteConsoleInputW(input, records, 2, &written) && written == 2,
        "inject UTF-16 pair");
}

int NativeInputChild() {
    HANDLE input = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    HANDLE output = CreateFileW(L"CONOUT$", GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    {
        ConsoleInput reader(input, output);
        Check(GenerateConsoleCtrlEvent(CTRL_C_EVENT, 0) != FALSE, "generate real Ctrl+C");
        std::string line;
        Check(reader.ReadLine(line) == ConsoleInputResult::Interrupt,
            "real Ctrl+C wakes input without terminating host");
        PutKey(input, 'X', L'x');
        PutKey(input, 'C', 3, LEFT_CTRL_PRESSED);
        Check(reader.ReadLine(line) == ConsoleInputResult::Interrupt && line.empty(),
            "native Ctrl+C discards partial line");
        PutKey(input, 'A', L'a');
        PutKey(input, 'C', L'c');
        PutKey(input, VK_LEFT);
        PutKey(input, 'B', L'b');
        PutKey(input, VK_RETURN, L'\r');
        Check(reader.ReadLine(line) == ConsoleInputResult::Line && line == "abc",
            "input continues after interrupts and supports cursor editing");
        PutEmoji(input);
        PutKey(input, VK_LEFT);
        PutKey(input, 'A', L'a');
        PutKey(input, VK_RIGHT);
        PutKey(input, VK_BACK, L'\b');
        PutKey(input, VK_RETURN, L'\r');
        const auto edited = reader.ReadLine(line);
        if (line != "a") {
            std::cerr << "edited bytes:";
            for (unsigned char byte : line) std::cerr << ' ' << static_cast<unsigned>(byte);
            std::cerr << '\n';
        }
        Check(edited == ConsoleInputResult::Line && line == "a",
            "cursor moves and backspace deletes a complete surrogate pair");
        PutEmoji(input);
        PutKey(input, VK_HOME);
        PutKey(input, VK_DELETE);
        PutKey(input, VK_RETURN, L'\r');
        Check(reader.ReadLine(line) == ConsoleInputResult::Line && line.empty(),
            "delete erases a complete surrogate pair");
    }
    CloseHandle(input);
    CloseHandle(output);
    return 0;
}

void CheckNativeInput() {
    wchar_t executable[32768]{};
    Check(GetModuleFileNameW(nullptr, executable, 32768) != 0, "test executable path");
    std::wstring command = L"\"" + std::wstring(executable) + L"\" --native-input";
    SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE errors = nullptr;
    HANDLE childErrors = nullptr;
    Check(CreatePipe(&errors, &childErrors, &inherit, 0) &&
        SetHandleInformation(errors, HANDLE_FLAG_INHERIT, 0), "capture child errors");
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW | STARTF_USESTDHANDLES;
    startup.wShowWindow = SW_HIDE;
    startup.hStdError = childErrors;
    startup.hStdOutput = childErrors;
    PROCESS_INFORMATION process{};
    Check(CreateProcessW(executable, command.data(), nullptr, nullptr, TRUE,
        CREATE_NEW_CONSOLE, nullptr, nullptr, &startup, &process) != FALSE,
        "isolated hidden console input test");
    CloseHandle(childErrors);
    CloseHandle(process.hThread);
    const DWORD wait = WaitForSingleObject(process.hProcess, 10000);
    if (wait != WAIT_OBJECT_0) TerminateProcess(process.hProcess, 1);
    DWORD exitCode = 1;
    GetExitCodeProcess(process.hProcess, &exitCode);
    CloseHandle(process.hProcess);
    char message[512];
    DWORD count = 0;
    while (ReadFile(errors, message, sizeof(message), &count, nullptr) && count) {
        std::cerr.write(message, count);
    }
    CloseHandle(errors);
    Check(wait == WAIT_OBJECT_0 && exitCode == 0,
        "native control handler preserves process and resumes input");
    std::cout << "PASS: real Windows Ctrl+C signal, partial-line cancellation, resumed input\n";
}

}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--native-input") return NativeInputChild();
        CheckStateMachine();
        CheckDialects();
        CheckCompletionFraming();
        CheckSequencedInput();
        CheckRedirectedInput();
        CheckNativeShells();
        CheckNativeInput();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
