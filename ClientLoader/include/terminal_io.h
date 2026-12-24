#pragma once

#include <Windows.h>

#include "terminal_size.h"

namespace terminal_io {

inline COORD Dimensions(TerminalSize size) {
    return {static_cast<SHORT>(size.columns), static_cast<SHORT>(size.rows)};
}

inline bool Resize(HPCON console, TerminalSize size) {
    return SUCCEEDED(ResizePseudoConsole(console, Dimensions(size)));
}

// ConPTY can omit trailing blanks from scrolled rows. Keep its input and
// window, but send text directly to the caller's pipe, separate from redraws.
inline bool AttachOutput(STARTUPINFOEXW& startup, HANDLE& output) {
    startup.StartupInfo.dwFlags |= STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdOutput = startup.StartupInfo.hStdError = output;
    return UpdateProcThreadAttribute(startup.lpAttributeList, 0,
        PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &output, sizeof(output), nullptr, nullptr) != FALSE;
}

inline void DrainRedraws(HANDLE screen) {
    char buffer[4096];
    DWORD count = 0;
    while (ReadFile(screen, buffer, sizeof(buffer), &count, nullptr) && count) {}
}

}
