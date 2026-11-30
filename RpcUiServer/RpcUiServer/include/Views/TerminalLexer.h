#pragma once

#include <winrt/WinUIEditor.h>

#include "Application/TerminalCommand.h"

namespace rpc::ui::views {

inline constexpr int kPromptSpacerStyle = 40;
inline constexpr std::int64_t kDraftStart = 1;

void InstallTerminalLexer(const winrt::WinUIEditor::Editor& editor, ShellDialect dialect);

}
