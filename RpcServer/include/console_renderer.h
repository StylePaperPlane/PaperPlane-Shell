#pragma once

#include <string>

#include "async_command_types.h"

namespace server_console {

std::string SanitizeText(std::string text);
void PrintCommandEvent(int session, const AsyncCommandEvent& event);

}  // namespace server_console
