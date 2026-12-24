#include "console_input.h"

#include <stdexcept>
#include <string_view>

namespace {

// Process-lifetime handle: a callback already dispatched by Windows can finish
// after unregistering. Never close/reuse the handle underneath that callback.
HANDLE InterruptEvent() {
    static HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    return event;
}

BOOL WINAPI HandleConsoleInterrupt(DWORD type) {
    if (type != CTRL_C_EVENT) return FALSE;
    SetEvent(InterruptEvent());
    return TRUE;
}

std::string Utf8(std::wstring_view text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(),
        static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string value(size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
        value.data(), size, nullptr, nullptr);
    return value;
}

bool HighSurrogate(wchar_t ch) { return ch >= 0xd800 && ch <= 0xdbff; }
bool LowSurrogate(wchar_t ch) { return ch >= 0xdc00 && ch <= 0xdfff; }

std::size_t PreviousCharacter(std::wstring_view text, std::size_t cursor) {
    return cursor >= 2 && LowSurrogate(text[cursor - 1]) &&
        HighSurrogate(text[cursor - 2]) ? cursor - 2 : cursor - 1;
}

std::size_t NextCharacter(std::wstring_view text, std::size_t cursor) {
    return cursor + 1 < text.size() && HighSurrogate(text[cursor]) &&
        LowSurrogate(text[cursor + 1]) ? cursor + 2 : cursor + 1;
}

}  // namespace

ConsoleInput::ConsoleInput(HANDLE input, HANDLE output)
    : input_(input), output_(output) {
    if (InterruptEvent() == nullptr ||
        !SetConsoleCtrlHandler(HandleConsoleInterrupt, TRUE)) {
        throw std::runtime_error("Cannot install console interrupt handler");
    }
    console_ = GetConsoleMode(input_, &originalMode_) != FALSE;
    if (console_) {
        // Native key records avoid CRT EOF/error ambiguity after Ctrl+C.
        const DWORD mode = (originalMode_ | ENABLE_EXTENDED_FLAGS |
            ENABLE_PROCESSED_INPUT | ENABLE_WINDOW_INPUT) & ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT |
                ENABLE_QUICK_EDIT_MODE | ENABLE_MOUSE_INPUT |
                ENABLE_VIRTUAL_TERMINAL_INPUT);
        if (!SetConsoleMode(input_, mode)) {
            SetConsoleCtrlHandler(HandleConsoleInterrupt, FALSE);
            throw std::runtime_error("Cannot configure console input");
        }
    }
}

ConsoleInput::~ConsoleInput() {
    SetConsoleCtrlHandler(HandleConsoleInterrupt, FALSE);
    if (console_) SetConsoleMode(input_, originalMode_);
}

void ConsoleInput::Echo(std::wstring_view text) {
    DWORD written = 0;
    WriteConsoleW(output_, text.data(), static_cast<DWORD>(text.size()),
        &written, nullptr);
}

void ConsoleInput::ReportSize(const ResizeHandler& resized) const {
    if (!resized) return;
    CONSOLE_SCREEN_BUFFER_INFO info{};
    if (GetConsoleScreenBufferInfo(output_, &info)) {
        const auto& view = info.srWindow;
        resized(TerminalSize::Fit(view.Right - view.Left + 1, view.Bottom - view.Top + 1));
    }
}

ConsoleInputResult ConsoleInput::ReadLine(std::string& line, const ResizeHandler& resized) {
    line.clear();
    return console_ ? ReadConsoleLine(line, resized) : ReadRedirectedLine(line);
}

ConsoleInputResult ConsoleInput::ReadConsoleLine(std::string& line, const ResizeHandler& resized) {
    ReportSize(resized);
    std::wstring buffer;
    std::size_t cursor = 0;
    wchar_t pendingHigh = 0;
    const HANDLE handles[] = {InterruptEvent(), input_};
    while (true) {
        const DWORD ready = WaitForMultipleObjects(2, handles, FALSE, INFINITE);
        if (ready == WAIT_OBJECT_0) {
            Echo(L"^C\r\n");
            return ConsoleInputResult::Interrupt;
        }
        if (ready != WAIT_OBJECT_0 + 1) return ConsoleInputResult::End;
        INPUT_RECORD record{};
        DWORD count = 0;
        if (!ReadConsoleInputW(input_, &record, 1, &count)) {
            return ConsoleInputResult::End;
        }
        if (record.EventType == WINDOW_BUFFER_SIZE_EVENT) {
            ReportSize(resized);
            continue;
        }
        if (record.EventType != KEY_EVENT || !record.Event.KeyEvent.bKeyDown) {
            continue;
        }
        const auto& key = record.Event.KeyEvent;
        if (key.uChar.UnicodeChar == 3 ||
            (key.wVirtualKeyCode == 'C' &&
                (key.dwControlKeyState & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)))) {
            Echo(L"^C\r\n");
            return ConsoleInputResult::Interrupt;
        }
        if (key.wVirtualKeyCode == VK_RETURN) {
            Echo(L"\r\n");
            line = Utf8(buffer);
            return ConsoleInputResult::Line;
        }
        // Move and redraw only the editable text; asynchronous command output
        // and prompt rendering continue to belong to ConsoleHost.
        const wchar_t ch = key.uChar.UnicodeChar;
        if (HighSurrogate(ch)) {
            pendingHigh = ch;
            continue;
        }
        const wchar_t high = pendingHigh;
        pendingHigh = 0;
        if (key.wVirtualKeyCode == VK_LEFT && cursor > 0) {
            const auto previous = PreviousCharacter(buffer, cursor);
            Echo(std::wstring(cursor - previous, L'\b'));
            cursor = previous;
        } else if (key.wVirtualKeyCode == VK_RIGHT && cursor < buffer.size()) {
            const auto next = NextCharacter(buffer, cursor);
            Echo(std::wstring_view(buffer).substr(cursor, next - cursor));
            cursor = next;
        } else if (key.wVirtualKeyCode == VK_HOME) {
            Echo(std::wstring(cursor, L'\b'));
            cursor = 0;
        } else if (key.wVirtualKeyCode == VK_END) {
            Echo(std::wstring_view(buffer).substr(cursor));
            cursor = buffer.size();
        } else if (key.wVirtualKeyCode == VK_BACK && cursor > 0) {
            const auto previous = PreviousCharacter(buffer, cursor);
            const auto removed = cursor - previous;
            Echo(std::wstring(removed, L'\b'));
            buffer.erase(previous, removed);
            cursor = previous;
            Echo(buffer.substr(cursor) + std::wstring(removed, L' ') +
                std::wstring(buffer.size() - cursor + removed, L'\b'));
        } else if (key.wVirtualKeyCode == VK_DELETE && cursor < buffer.size()) {
            const auto removed = NextCharacter(buffer, cursor) - cursor;
            buffer.erase(cursor, removed);
            Echo(buffer.substr(cursor) + std::wstring(removed, L' ') +
                std::wstring(buffer.size() - cursor + removed, L'\b'));
        } else if (ch >= L' ' && (!LowSurrogate(ch) || high != 0)) {
            std::wstring inserted;
            for (WORD i = 0; i < key.wRepeatCount; ++i) {
                if (LowSurrogate(ch)) inserted += high;
                inserted += ch;
            }
            buffer.insert(cursor, inserted);
            Echo(std::wstring_view(buffer).substr(cursor));
            cursor += inserted.size();
            Echo(std::wstring(buffer.size() - cursor, L'\b'));
        }
    }
}

ConsoleInputResult ConsoleInput::ReadRedirectedLine(std::string& line) {
    // Preserve stdin redirection for scripts. The interrupt event still wins
    // over pipe EOF and never masquerades as application exit.
    while (true) {
        if (WaitForSingleObject(InterruptEvent(), 0) == WAIT_OBJECT_0) {
            line.clear();
            return ConsoleInputResult::Interrupt;
        }
        if (GetFileType(input_) == FILE_TYPE_PIPE) {
            DWORD available = 0;
            if (!PeekNamedPipe(input_, nullptr, 0, nullptr, &available, nullptr)) {
                return line.empty() ? ConsoleInputResult::End : ConsoleInputResult::Line;
            }
            if (available == 0) {
                if (WaitForSingleObject(InterruptEvent(), 25) == WAIT_OBJECT_0) {
                    line.clear();
                    return ConsoleInputResult::Interrupt;
                }
                continue;
            }
        }
        char ch = 0;
        DWORD read = 0;
        if (!ReadFile(input_, &ch, 1, &read, nullptr) || read == 0) {
            return line.empty() ? ConsoleInputResult::End : ConsoleInputResult::Line;
        }
        if (ch == 3) {
            line.clear();
            return ConsoleInputResult::Interrupt;
        }
        if (ch == '\n') return ConsoleInputResult::Line;
        if (ch != '\r') line += ch;
    }
}
