#pragma once

#include <string>
#include <string_view>

#include "async_command_executor.h"

class ShellStreamDecoder {
public:
    bool Append(
        std::string_view bytes,
        const AsyncCommandOutput& onOutput);

    bool Complete(const AsyncCommandOutput& onOutput);

private:
    std::string pending_;
};
