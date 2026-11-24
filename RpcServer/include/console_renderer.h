#pragma once

#include <string>

#include "async_command_types.h"
#include "server_event_sink.h"

namespace server_console {

std::string SanitizeText(std::string text);
std::string FormatShellPrompt(const ServerClientSnapshot& client);
void PrintCommandEvent(int session, const AsyncCommandEvent& event);

}  // namespace server_console
